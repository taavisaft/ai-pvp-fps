// Offline AAA PBR texture baker for games/wolf (macOS ImageIO/CoreGraphics, zero deps).
// Build & run from repo root:
//   clang++ -O3 -std=c++17 tools/wolf/bake_pbr.mm -framework Foundation -framework ImageIO -framework CoreGraphics -o /tmp/bake_pbr && /tmp/bake_pbr
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct Img {
    int w = 0, h = 0;
    std::vector<uint8_t> px; // RGBA8
    bool ok() const { return w > 0 && h > 0 && !px.empty(); }
};

static Img loadResized(const char* path, int tw, int th) {
    Img out;
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nil);
        if (!src) { fprintf(stderr, "missing: %s\n", path); return out; }
        CGImageRef cg = CGImageSourceCreateImageAtIndex(src, 0, nil);
        CFRelease(src);
        if (!cg) { fprintf(stderr, "decode failed: %s\n", path); return out; }
        out.w = tw; out.h = th;
        out.px.assign((size_t)tw * th * 4, 255);
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(out.px.data(), tw, th, 8, tw * 4, cs,
                                                 kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(cs);
        CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
        CGContextDrawImage(ctx, CGRectMake(0, 0, tw, th), cg);
        CGContextRelease(ctx);
        CGImageRelease(cg);
    }
    return out;
}

static bool savePNG(const char* path, const Img& img, bool hasAlpha = true) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        [[NSFileManager defaultManager] createDirectoryAtURL:[url URLByDeletingLastPathComponent]
                                 withIntermediateDirectories:YES attributes:nil error:nil];
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGBitmapInfo info = (hasAlpha ? kCGImageAlphaLast : kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrder32Big;
        CGDataProviderRef prov = CGDataProviderCreateWithData(nil, img.px.data(), img.px.size(), nil);
        CGImageRef cg = CGImageCreate(img.w, img.h, 8, 32, img.w * 4, cs, info, prov, nil, false, kCGRenderingIntentDefault);
        CGImageDestinationRef dst = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nil);
        CGImageDestinationAddImage(dst, cg, nil);
        bool ok = CGImageDestinationFinalize(dst);
        CFRelease(dst); CGImageRelease(cg); CGDataProviderRelease(prov); CGColorSpaceRelease(cs);
        if (!ok) fprintf(stderr, "write failed: %s\n", path);
        else printf("baked %s (%dx%d)\n", path, img.w, img.h);
        return ok;
    }
}

static inline uint8_t u8(float v) { return (uint8_t)std::clamp(int(v * 255.0f + 0.5f), 0, 255); }
static inline float luma(const Img& im, int i) {
    return (0.299f * im.px[i * 4] + 0.587f * im.px[i * 4 + 1] + 0.114f * im.px[i * 4 + 2]) / 255.0f;
}

// Compute seamless tangent-space normal (RG) + cavity AO (A) from a scalar heightfield.
static void normalAndAOFromHeight(const std::vector<float>& h, int S, float strength,
                                  const std::vector<float>& rough, Img& outNrm) {
    outNrm.w = S; outNrm.h = S; outNrm.px.resize((size_t)S * S * 4);
    auto at = [&](int x, int y) { return h[(size_t)((y & (S - 1)) * S + (x & (S - 1)))]; };
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            // Multi-scale Scharr (1px fine + 3px broad) for crisp macro + micro relief.
            float gx1 = (3 * at(x + 1, y - 1) + 10 * at(x + 1, y) + 3 * at(x + 1, y + 1)
                       - 3 * at(x - 1, y - 1) - 10 * at(x - 1, y) - 3 * at(x - 1, y + 1)) / 32.0f;
            float gy1 = (3 * at(x - 1, y + 1) + 10 * at(x, y + 1) + 3 * at(x + 1, y + 1)
                       - 3 * at(x - 1, y - 1) - 10 * at(x, y - 1) - 3 * at(x + 1, y - 1)) / 32.0f;
            float gx3 = (at(x + 3, y) - at(x - 3, y)) * 0.5f;
            float gy3 = (at(x, y + 3) - at(x, y - 3)) * 0.5f;
            float dx = (gx1 * 0.65f + gx3 * 0.35f) * strength;
            float dy = (gy1 * 0.65f + gy3 * 0.35f) * strength;
            float nx = -dx, ny = dy, nz = 1.0f; // OpenGL +Y up tangent normal
            float inv = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
            nx *= inv; ny *= inv; nz *= inv;
            // Local cavity AO: compare center against 8-tap neighborhood at radius 4 and 10.
            float avg = 0.0f;
            static const int ox[8] = {4, -4, 0, 0, 8, -8, 6, -6};
            static const int oy[8] = {0, 0, 4, -4, 6, -6, -8, 8};
            for (int k = 0; k < 8; ++k) avg += at(x + ox[k], y + oy[k]);
            float c = at(x, y);
            float ao = std::clamp(1.0f - std::max(0.0f, avg * 0.125f - c) * 2.8f, 0.42f, 1.0f);
            size_t idx = (size_t)(y * S + x);
            outNrm.px[idx * 4 + 0] = u8(nx * 0.5f + 0.5f);
            outNrm.px[idx * 4 + 1] = u8(ny * 0.5f + 0.5f);
            outNrm.px[idx * 4 + 2] = u8(rough[idx]);
            outNrm.px[idx * 4 + 3] = u8(ao);
        }
    }
}

static float hash2(int x, int y, int seed) {
    uint32_t h = (uint32_t)(x * 374761393 + y * 668265263 + seed * 1442695041);
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
}

static float tiledNoise(float u, float v, int px, int py, int seed) {
    float x = u * px, y = v * py;
    int ix = (int)std::floor(x), iy = (int)std::floor(y);
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    int x0 = ((ix % px) + px) % px, x1 = (x0 + 1) % px;
    int y0 = ((iy % py) + py) % py, y1 = (y0 + 1) % py;
    float a = hash2(x0, y0, seed), b = hash2(x1, y0, seed);
    float c = hash2(x0, y1, seed), d = hash2(x1, y1, seed);
    return (a + (b - a) * fx) * (1.0f - fy) + (c + (d - c) * fx) * fy;
}

static void bakeSnow(int S, const char* outDir) {
    Img alb; alb.w = S; alb.h = S; alb.px.resize((size_t)S * S * 4);
    std::vector<float> h((size_t)S * S), rough((size_t)S * S);
    for (int y = 0; y < S; ++y) {
        float v = float(y) / S;
        for (int x = 0; x < S; ++x) {
            float u = float(x) / S;
            // Anisotropic wind-carved sastrugi + fine crystal grain (100% seamless).
            float warp = tiledNoise(u, v, 8, 8, 11) * 0.08f;
            float drift1 = tiledNoise(u + warp, v, 4, 14, 1);
            float drift2 = tiledNoise(u, v + warp * 0.5f, 10, 28, 2);
            float ridge = 1.0f - std::fabs(2.0f * tiledNoise(u + warp * 0.6f, v, 6, 20, 3) - 1.0f);
            float grain = tiledNoise(u, v, 64, 64, 4) * 0.55f + tiledNoise(u, v, 192, 192, 5) * 0.45f;
            float spark = tiledNoise(u, v, 512, 512, 6);
            float hv = std::clamp(drift1 * 0.42f + drift2 * 0.25f + ridge * 0.23f + grain * 0.10f, 0.0f, 1.0f);
            size_t i = (size_t)(y * S + x);
            h[i] = hv;
            // Wind-glazed crests are smoother (0.34), powdery troughs rougher (0.76).
            rough[i] = std::clamp(0.74f - hv * 0.36f + (spark - 0.5f) * 0.10f, 0.26f, 0.86f);
            float tone = 0.87f + 0.10f * hv + (spark - 0.5f) * 0.025f;
            alb.px[i * 4 + 0] = u8(tone * 0.96f);
            alb.px[i * 4 + 1] = u8(tone * 0.985f);
            alb.px[i * 4 + 2] = u8(std::min(1.0f, tone * 1.02f));
            alb.px[i * 4 + 3] = u8(hv);
        }
    }
    Img nrm;
    normalAndAOFromHeight(h, S, 7.5f, rough, nrm);
    savePNG((std::string(outDir) + "/snow_albedo.png").c_str(), alb);
    savePNG((std::string(outDir) + "/snow_nrm.png").c_str(), nrm);
}

static void bakeLayerFromHeight(const char* name, const char* albPath, const char* heightPath,
                                const char* roughPath, bool invertRough, float roughMin, float roughMax,
                                float normalStr, int S, const char* outDir) {
    Img alb = loadResized(albPath, S, S);
    if (!alb.ok()) return;
    Img hImg = heightPath ? loadResized(heightPath, S, S) : Img{};
    Img rImg = roughPath ? loadResized(roughPath, S, S) : Img{};
    std::vector<float> h((size_t)S * S), rough((size_t)S * S);
    for (int i = 0; i < S * S; ++i) {
        float hv = hImg.ok() ? luma(hImg, i) : luma(alb, i);
        // Subtle albedo micro-relief fold-in so cracks/pebbles pop sharply at 2K.
        if (hImg.ok()) hv = std::clamp(hv * 0.82f + luma(alb, i) * 0.18f, 0.0f, 1.0f);
        h[i] = hv;
        alb.px[i * 4 + 3] = u8(hv);
        float rv = rImg.ok() ? luma(rImg, i) : (1.0f - hv * 0.45f);
        if (invertRough) rv = 1.0f - rv;
        rough[i] = roughMin + rv * (roughMax - roughMin);
    }
    Img nrm;
    normalAndAOFromHeight(h, S, normalStr, rough, nrm);
    savePNG((std::string(outDir) + "/" + name + "_albedo.png").c_str(), alb);
    savePNG((std::string(outDir) + "/" + name + "_nrm.png").c_str(), nrm);
}

int main() {
    const int S = 2048;
    const char* outDir = "models/textures/wolf_terrain";

    // Layer 0: Grass / Patchy Steppe (Poliigon 2K native PBR)
    {
        Img alb = loadResized("_RESOURCES/textures/Poliigon_GrassPatchyGround_4585/2K/Poliigon_GrassPatchyGround_4585_BaseColor.jpg", S, S);
        Img disp = loadResized("_RESOURCES/textures/Poliigon_GrassPatchyGround_4585/2K/Poliigon_GrassPatchyGround_4585_Displacement.tiff", S, S);
        Img nor = loadResized("_RESOURCES/textures/Poliigon_GrassPatchyGround_4585/2K/Poliigon_GrassPatchyGround_4585_Normal.png", S, S);
        Img rgh = loadResized("_RESOURCES/textures/Poliigon_GrassPatchyGround_4585/2K/Poliigon_GrassPatchyGround_4585_Roughness.jpg", S, S);
        Img ao  = loadResized("_RESOURCES/textures/Poliigon_GrassPatchyGround_4585/2K/Poliigon_GrassPatchyGround_4585_AmbientOcclusion.jpg", S, S);
        if (alb.ok() && nor.ok()) {
            Img nrm; nrm.w = S; nrm.h = S; nrm.px.resize((size_t)S * S * 4);
            for (int i = 0; i < S * S; ++i) {
                alb.px[i * 4 + 3] = disp.ok() ? u8(luma(disp, i)) : 128;
                nrm.px[i * 4 + 0] = nor.px[i * 4 + 0];
                nrm.px[i * 4 + 1] = nor.px[i * 4 + 1];
                nrm.px[i * 4 + 2] = rgh.ok() ? u8(0.55f + 0.42f * luma(rgh, i)) : 220;
                nrm.px[i * 4 + 3] = ao.ok() ? u8(0.45f + 0.55f * luma(ao, i)) : 255;
            }
            savePNG((std::string(outDir) + "/grass_albedo.png").c_str(), alb);
            savePNG((std::string(outDir) + "/grass_nrm.png").c_str(), nrm);
        }
    }

    // Layer 1: Forest Floor (needles, moss, twigs)
    bakeLayerFromHeight("forest",
        "_RESOURCES/textures/textures_forest_ground_1/forrest_ground_01_diff_1k.jpg",
        "_RESOURCES/textures/textures_forest_ground_1/forrest_ground_01_disp_1k.png",
        "_RESOURCES/textures/textures_forest_ground_1/forrest_ground_01_rough_1k.jpg",
        false, 0.58f, 0.96f, 11.0f, S, outDir);

    // Layer 2: Dry Steppe Dirt / Rocky Earth
    bakeLayerFromHeight("dirt",
        "_RESOURCES/textures/rocky_terrain_03_1k.blend/textures/rocky_terrain_03_diff_1k.jpg",
        "_RESOURCES/textures/rocky_terrain_03_1k.blend/textures/rocky_terrain_03_disp_1k.png",
        "_RESOURCES/textures/rocky_terrain_03_1k.blend/textures/rocky_terrain_03_spec_1k.png",
        true, 0.68f, 0.96f, 12.0f, S, outDir);

    // Layer 3: Alpine Cliff Rock / Mossy Granite (4K source!)
    bakeLayerFromHeight("rock",
        "Maapind/rock_moss_set_02_4k.blend/textures/rock_moss_set_02_diff_4k.jpg",
        nullptr,
        "Maapind/rock_moss_set_02_4k.blend/textures/rock_moss_set_02_rough_4k.jpg",
        false, 0.45f, 0.94f, 13.5f, S, outDir);

    // Layer 4: River Gravel / Pebbles (4K source!)
    bakeLayerFromHeight("gravel",
        "_RESOURCES/Maantee/gravel_floor_4k.blend/textures/gravel_floor_diff_4k.jpg",
        "_RESOURCES/Maantee/gravel_floor_4k.blend/textures/gravel_floor_disp_4k.png",
        nullptr,
        false, 0.48f, 0.92f, 14.0f, S, outDir);

    // Layer 5: Seamless Wind-Crusted Alpine Snow
    bakeSnow(S, outDir);

    // Wolf Character 2K PBR (from 4K Wolf-D / Wolf-N / Wolf-R + 2K AO)
    {
        const int W = 2048;
        Img diff = loadResized("_RESOURCES/Animals/Wolf/Textures/Wolf-D.png", W, W);
        Img norm = loadResized("_RESOURCES/Animals/Wolf/Textures/Wolf-N.png", W, W);
        Img rgh  = loadResized("_RESOURCES/Animals/Wolf/Textures/Wolf-R.png", W, W);
        Img ao   = loadResized("_RESOURCES/Animals/Wolf/Textures/Wolf_Stylized-AO.png", W, W);
        if (diff.ok()) savePNG("models/textures/wolf/wolf.png", diff, false);
        if (norm.ok()) {
            // Re-normalize after bicubic resize so tangent normals stay unit length.
            for (int i = 0; i < W * W; ++i) {
                float nx = norm.px[i * 4 + 0] / 127.5f - 1.0f;
                float ny = norm.px[i * 4 + 1] / 127.5f - 1.0f;
                float nz = std::max(0.05f, norm.px[i * 4 + 2] / 127.5f - 1.0f);
                float inv = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
                norm.px[i * 4 + 0] = u8(nx * inv * 0.5f + 0.5f);
                norm.px[i * 4 + 1] = u8(ny * inv * 0.5f + 0.5f);
                norm.px[i * 4 + 2] = u8(nz * inv * 0.5f + 0.5f);
            }
            savePNG("models/textures/wolf/wolf_nrm.png", norm, false);
        }
        if (rgh.ok() || ao.ok()) {
            Img orm; orm.w = W; orm.h = W; orm.px.resize((size_t)W * W * 4, 255);
            for (int i = 0; i < W * W; ++i) {
                orm.px[i * 4 + 0] = ao.ok() ? u8(0.35f + 0.65f * luma(ao, i)) : 255;       // R: AO
                orm.px[i * 4 + 1] = rgh.ok() ? u8(0.45f + 0.50f * luma(rgh, i)) : 204;     // G: Roughness
                orm.px[i * 4 + 2] = 0;                                                     // B: Metallic (0)
            }
            savePNG("models/textures/wolf/wolf_orm.png", orm, false);
        }
    }
    return 0;
}
