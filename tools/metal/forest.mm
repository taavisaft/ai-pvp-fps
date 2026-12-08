#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "game.h"
#include "map.h"
#include "tree_scatter.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>

namespace {
constexpr int Width = 2560, Height = 1440, Samples = 90;
constexpr float Reach = 1500.0f;

struct alignas(16) Camera {
    glm::mat4 vp;
    Frustum frustum;
    glm::vec4 eye;
    glm::vec4 right;
    glm::uvec4 counts;
};
static_assert(sizeof(Camera) == 208);

using Clock = std::chrono::steady_clock;
struct Sample { double cpuMs = 0, gpuMs = 0; uint32_t count = 0; };

struct Forest {
    SpatialGrid grid;
    id<MTLCommandQueue> queue;
    id<MTLComputePipelineState> cull;
    id<MTLRenderPipelineState> pipeline;
    id<MTLDepthStencilState> depthState;
    id<MTLBuffer> trees, visible, arguments;
    MTLRenderPassDescriptor* pass;

    bool init(id<MTLDevice> device) {
        NSError* error = nil;
        NSString* source = [NSString stringWithContentsOfFile:@"tools/metal/forest.metal"
                                                     encoding:NSUTF8StringEncoding error:&error];
        if (!source) return fail(error);
        id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
        if (!library) return fail(error);
        cull = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"cullTrees"] error:&error];
        if (!cull) return fail(error);
        auto* render = [MTLRenderPipelineDescriptor new];
        render.vertexFunction = [library newFunctionWithName:@"treeVertex"];
        render.fragmentFunction = [library newFunctionWithName:@"treeFragment"];
        render.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        render.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        pipeline = [device newRenderPipelineStateWithDescriptor:render error:&error];
        if (!pipeline) return fail(error);
        auto* depth = [MTLDepthStencilDescriptor new];
        depth.depthCompareFunction = MTLCompareFunctionLess;
        depth.depthWriteEnabled = YES;
        depthState = [device newDepthStencilStateWithDescriptor:depth];

        queue = [device newCommandQueue];
        trees = [device newBufferWithLength:gTrees.size() * sizeof(glm::vec4) options:MTLResourceStorageModeShared];
        visible = [device newBufferWithLength:gTrees.size() * sizeof(uint32_t) options:MTLResourceStorageModeShared];
        arguments = [device newBufferWithLength:sizeof(MTLDrawPrimitivesIndirectArguments) options:MTLResourceStorageModeShared];
        pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target(device, MTLPixelFormatBGRA8Unorm);
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(.4, .55, .7, 1);
        pass.depthAttachment.texture = target(device, MTLPixelFormatDepth32Float);
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionDontCare;
        pass.depthAttachment.clearDepth = 1;
        if (!queue || !depthState || !trees || !visible || !arguments ||
            !pass.colorAttachments[0].texture || !pass.depthAttachment.texture) return fail(nil);

        auto* instances = static_cast<glm::vec4*>(trees.contents);
        grid.init(LOBBY_HALF, 64, -24, 400);
        for (size_t i = 0; i < gTrees.size(); ++i) {
            const auto& tree = gTrees[i];
            instances[i] = {tree.x, tree.y, tree.z, tree.scale};
            grid.insert(tree.x, tree.z, int(i));
        }
        return true;
    }

    bool draw(const Camera& camera, bool gpu, Sample& sample) {
        auto start = Clock::now();
        auto* indirect = static_cast<MTLDrawPrimitivesIndirectArguments*>(arguments.contents);
        *indirect = {4, 0, 0, 0};
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        if (!commands) return fail(nil);
        if (gpu) {
            id<MTLComputeCommandEncoder> compute = [commands computeCommandEncoder];
            [compute setComputePipelineState:cull];
            [compute setBuffer:trees offset:0 atIndex:0];
            [compute setBuffer:visible offset:0 atIndex:1];
            [compute setBuffer:arguments offset:0 atIndex:2];
            [compute setBytes:&camera length:sizeof(camera) atIndex:3];
            NSUInteger groupSize = std::min(cull.threadExecutionWidth * 4, cull.maxTotalThreadsPerThreadgroup);
            NSUInteger groups = (gTrees.size() + groupSize - 1) / groupSize;
            [compute dispatchThreadgroups:MTLSizeMake(groups, 1, 1)
                    threadsPerThreadgroup:MTLSizeMake(groupSize, 1, 1)];
            [compute endEncoding];
        } else {
            indirect->instanceCount = cullOnCpu(camera);
        }
        id<MTLRenderCommandEncoder> render = [commands renderCommandEncoderWithDescriptor:pass];
        [render setRenderPipelineState:pipeline];
        [render setDepthStencilState:depthState];
        [render setVertexBuffer:trees offset:0 atIndex:0];
        [render setVertexBuffer:visible offset:0 atIndex:1];
        [render setVertexBytes:&camera length:sizeof(camera) atIndex:3];
        if (gpu) {
            [render drawPrimitives:MTLPrimitiveTypeTriangleStrip indirectBuffer:arguments indirectBufferOffset:0];
        } else if (indirect->instanceCount) {
            [render drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4
                     instanceCount:indirect->instanceCount];
        }
        [render endEncoding];
        [commands commit];
        sample.cpuMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        [commands waitUntilCompleted];
        if (commands.status != MTLCommandBufferStatusCompleted) return fail(commands.error);
        sample.gpuMs = (commands.GPUEndTime - commands.GPUStartTime) * 1000;
        sample.count = indirect->instanceCount;
        return sample.gpuMs > 0;
    }

    bool hasTreePixels() const {
        const NSUInteger row = Width * sizeof(uint32_t);
        id<MTLBuffer> pixels = [queue.device newBufferWithLength:row * Height options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
        if (!pixels || !blit) return fail(nil);
        [blit copyFromTexture:pass.colorAttachments[0].texture sourceSlice:0 sourceLevel:0
                 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(Width, Height, 1)
                     toBuffer:pixels destinationOffset:0 destinationBytesPerRow:row
        destinationBytesPerImage:row * Height];
        [blit endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        if (commands.status != MTLCommandBufferStatusCompleted) return fail(commands.error);
        auto* colors = static_cast<const uint32_t*>(pixels.contents);
        return std::any_of(colors + 1, colors + Width * Height, [&](uint32_t color) { return color != colors[0]; });
    }

private:
    static bool fail(NSError* error) {
        std::fprintf(stderr, "Metal forest: %s\n", error ? error.localizedDescription.UTF8String : "resource allocation failed");
        return false;
    }

    static id<MTLTexture> target(id<MTLDevice> device, MTLPixelFormat format) {
        auto* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                      width:Width height:Height mipmapped:NO];
        desc.usage = MTLTextureUsageRenderTarget;
        desc.storageMode = MTLStorageModePrivate;
        return [device newTextureWithDescriptor:desc];
    }

    uint32_t cullOnCpu(const Camera& camera) const {
        auto* output = static_cast<uint32_t*>(visible.contents);
        auto* instances = static_cast<const glm::vec4*>(trees.contents);
        Frustum candidate = camera.frustum;
        for (auto& plane : candidate.planes) plane.w += 32;
        uint32_t count = 0;
        grid.forEachVisibleWithin(candidate, glm::vec3(camera.eye), Reach, [&](int i) {
            glm::vec4 tree = instances[i];
            glm::vec3 delta = glm::vec3(tree - camera.eye);
            if (glm::dot(delta, delta) >= camera.eye.w) return;
            glm::vec3 center = glm::vec3(tree) + glm::vec3(0, tree.w * .5f, 0);
            if (camera.frustum.sphereVisible(center, tree.w * .6f)) output[count++] = uint32_t(i);
        });
        return count;
    }
};

Camera view(float x, float z, float yaw, float pitch) {
    glm::vec3 eye(x, terrainHeight(x, z) + EYE_HEIGHT, z);
    yaw = glm::radians(yaw);
    pitch = glm::radians(pitch);
    glm::vec3 forward(cosf(yaw) * cosf(pitch), sinf(pitch), sinf(yaw) * cosf(pitch));
    glm::vec3 up(0, 1, 0);
    glm::mat4 vp = glm::perspective(glm::radians(HIP_FOV), float(Width) / Height, .15f, 6000.0f)
                 * glm::lookAt(eye, eye + forward, up);
    return {vp, Frustum::fromVP(vp), {eye, Reach * Reach}, {glm::normalize(glm::cross(forward, up)), 0},
            {uint32_t(gTrees.size()), 0, 0, 0}};
}

bool benchmark(Forest& forest, const char* name, const Camera& camera) {
    Sample sample;
    if (!forest.draw(camera, false, sample) || !sample.count) return false;
    auto* ids = static_cast<uint32_t*>(forest.visible.contents);
    std::vector<uint32_t> expected(ids, ids + sample.count);
    std::sort(expected.begin(), expected.end());
    if (!forest.draw(camera, true, sample) || sample.count != expected.size() || !forest.hasTreePixels()) return false;
    std::sort(ids, ids + sample.count);
    if (!std::equal(expected.begin(), expected.end(), ids)) return false;

    std::array<double, Samples> cpuTimes[2], gpuTimes[2];
    for (int i = -10; i < Samples; ++i) {
        for (int order = 0; order < 2; ++order) {
            @autoreleasepool {
                int mode = order ^ (i & 1);
                if (!forest.draw(camera, mode == 1, sample) || sample.count != expected.size()) return false;
                if (i < 0) continue;
                cpuTimes[mode][i] = sample.cpuMs;
                gpuTimes[mode][i] = sample.gpuMs;
            }
        }
    }
    for (int mode = 0; mode < 2; ++mode) {
        std::sort(cpuTimes[mode].begin(), cpuTimes[mode].end());
        std::sort(gpuTimes[mode].begin(), gpuTimes[mode].end());
        std::printf("%s | %s cull | %zu trees | CPU %.3f ms | GPU %.3f ms\n", name,
                    mode ? "GPU" : "CPU", expected.size(), cpuTimes[mode][Samples / 2], gpuTimes[mode][Samples / 2]);
    }
    return true;
}
}

int main() {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            std::fprintf(stderr, "Metal forest: no Metal device\n");
            return 1;
        }
        setMap(MAP_LOBBY);
        Forest forest;
        if (gTrees.empty() || !forest.init(device)) return 1;
        std::printf("%s | %dx%d | %zu source trees | %d samples per path\n",
                    device.name.UTF8String, Width, Height, gTrees.size(), Samples);
        if (!benchmark(forest, "woodland", view(-450, -450, 45, 2)) ||
            !benchmark(forest, "overlook", view(TRAINING_OVERLOOK_X, TRAINING_OVERLOOK_Z, -26, -8))) {
            std::fprintf(stderr, "Metal forest: frame failed or visible tree lists differed\n");
            return 1;
        }
    }
}
