#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "canopy_bake.h"
#include <SDL.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace {
struct TreeInput {
    float x, z, crown, root, reach;
    uint32_t conifer;
};
struct BakeInput {
    uint32_t count, side;
    float half, texel, awayX, awayZ;
};
static_assert(sizeof(TreeInput) == 24 && sizeof(BakeInput) == 24);

struct CanopyCompute {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLComputePipelineState> pipeline;
    dispatch_group_t preparation = dispatch_group_create();
    std::atomic<bool> ready{false};

    void prepare(NSString* path) {
        @autoreleasepool {
            device = MTLCreateSystemDefaultDevice();
            if (!device || !device.hasUnifiedMemory) return;
            NSError* error = nil;
            NSString* source = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:&error];
            if (!source) {
                source = [NSString stringWithContentsOfFile:@"shaders/canopy_bake.metal"
                                                    encoding:NSUTF8StringEncoding error:&error];
            }
            if (!source) {
                logError(error);
                return;
            }
            auto* options = [MTLCompileOptions new];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
            if (@available(macOS 15.0, *)) options.mathMode = MTLMathModeSafe;
            else
#endif
                options.fastMathEnabled = NO;
#pragma clang diagnostic pop
            id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
            id<MTLFunction> kernel = [library newFunctionWithName:@"bakeCanopy"];
            if (kernel) pipeline = [device newComputePipelineStateWithFunction:kernel error:&error];
            if (!pipeline) logError(error);
            queue = [device newCommandQueue];
            ready.store(pipeline && queue, std::memory_order_release);
        }
    }

    static void logError(NSError* error) {
        std::fprintf(stderr, "[canopy] Metal: %s\n", error ? error.localizedDescription.UTF8String : "compute unavailable");
    }
};

const std::shared_ptr<CanopyCompute>& canopyCompute() {
    static const auto state = std::make_shared<CanopyCompute>();
    return state;
}
}

void primeMetalCanopy() {
    const char* mode = std::getenv("FPS_METAL_CANOPY");
    if (mode && std::strcmp(mode, "0") == 0) return;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        auto state = canopyCompute();
        @autoreleasepool {
            char* base = SDL_GetBasePath();
            NSString* path = base ? [NSString stringWithFormat:@"%sshaders/canopy_bake.metal", base]
                                  : @"shaders/canopy_bake.metal";
            SDL_free(base);
            dispatch_group_async(state->preparation, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
                state->prepare(path);
            });
        }
    });
}

bool bakeMetalCanopy(const std::vector<Vegetation::Tree>& trees, int side, float half,
                     float texel, glm::vec2 away, float slope, bool verify, std::vector<uint8_t>& pixels) {
    if (trees.empty()) return false;
    const auto& metal = *canopyCompute();
    if (verify) dispatch_group_wait(metal.preparation, DISPATCH_TIME_FOREVER);
    if (!metal.ready.load(std::memory_order_acquire)) return false;
    @autoreleasepool {
        const size_t bytes = size_t(side) * side * 4;
        id<MTLBuffer> inputs = [metal.device newBufferWithLength:trees.size()*sizeof(TreeInput)
                                                       options:MTLResourceStorageModeShared];
        id<MTLBuffer> output = [metal.device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        if (!inputs || !output) return false;
        auto* packed = static_cast<TreeInput*>(inputs.contents);
        for (size_t i = 0; i < trees.size(); ++i) {
            const auto& tree = trees[i];
            packed[i] = {tree.pos.x, tree.pos.z, canopyCrown(tree), canopyRoot(tree),
                         std::min(tree.scale / slope, 120.0f), uint32_t(trainingConifer(tree.type))};
        }
        id<MTLCommandBuffer> commands = [metal.queue commandBuffer];
        id<MTLBlitCommandEncoder> clear = [commands blitCommandEncoder];
        if (!clear) return false;
        [clear fillBuffer:output range:NSMakeRange(0, bytes) value:0];
        [clear endEncoding];
        id<MTLComputeCommandEncoder> bake = [commands computeCommandEncoder];
        if (!bake) return false;
        const BakeInput settings{uint32_t(trees.size()), uint32_t(side), half, texel, away.x, away.y};
        [bake setComputePipelineState:metal.pipeline];
        [bake setBuffer:inputs offset:0 atIndex:0];
        [bake setBuffer:output offset:0 atIndex:1];
        [bake setBytes:&settings length:sizeof(settings) atIndex:2];
        const NSUInteger width = metal.pipeline.threadExecutionWidth;
        const NSUInteger groups = (trees.size() + width - 1) / width;
        [bake dispatchThreadgroups:MTLSizeMake(groups, 1, 1) threadsPerThreadgroup:MTLSizeMake(width, 1, 1)];
        [bake endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        if (commands.status != MTLCommandBufferStatusCompleted) {
            CanopyCompute::logError(commands.error);
            return false;
        }
        pixels.resize(bytes);
        std::memcpy(pixels.data(), output.contents, bytes);
        return true;
    }
}
