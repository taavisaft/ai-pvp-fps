#include "canopy_bake.h"
#include "map.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void bakeCanopyCpu(const std::vector<Vegetation::Tree>& trees, int side, float half,
                          float texel, glm::vec2 away, float slope, std::vector<uint8_t>& pixels) {
    // RGBA8: R=canopy, G=farSun, B=conifer litter weight, A=trunk root-ring soil.
    pixels.assign((size_t)side * side * 4, 0);
    auto splat = [&](int channel, float cx, float cz, float radius, float strength) {
        float u = (cx + half) / texel, v = (cz + half) / texel, r = radius / texel + .75f;
        int x0 = std::max(0, (int)floorf(u - r)), x1 = std::min(side - 1, (int)ceilf(u + r));
        int z0 = std::max(0, (int)floorf(v - r)), z1 = std::min(side - 1, (int)ceilf(v + r));
        for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
            float dx = x + .5f - u, dz = z + .5f - v;
            float t = std::min(1.0f, std::max(0.0f, (sqrtf(dx * dx + dz * dz) / r - .35f) / .65f));
            uint8_t value = (uint8_t)(255.0f * strength * (1 - t * t * (3 - 2 * t)));
            uint8_t& pixel = pixels[((size_t)z * side + x) * 4 + channel];
            pixel = std::max(pixel, value);
        }
    };
    for (const auto& t : trees) {
        float crown = canopyCrown(t);
        splat(0, t.pos.x, t.pos.z, crown, 1.0f);
        if (trainingConifer(t.type))
            splat(2, t.pos.x, t.pos.z, crown * 1.05f, 1.0f);
        splat(3, t.pos.x, t.pos.z, canopyRoot(t), 1.0f);
        float reach = std::min(t.scale / slope, 120.0f);
        for (float s = reach * .25f; s <= reach; s += texel * 1.5f) {
            float along = s / reach;
            splat(1, t.pos.x + away.x * s, t.pos.z + away.y * s,
                  crown * (1.0f - .35f * along), .85f - .45f * along);
        }
    }
}

void Vegetation::bakeLandscape(const glm::vec3& sunDir) {
    landscapeSun = sunDir;
    const int side = (gMapId == MAP_LOBBY || gMapId == MAP_WOLF) ? 2048 : 1024;
    const float half = gArenaHalf;
    const float texel = 2.0f * half / side;
    glm::vec2 flat(sunDir.x, sunDir.z);
    float flatLength = glm::length(flat);
    glm::vec2 away = flatLength > .001f ? -flat / flatLength : glm::vec2(0);
    float slope = std::max(sunDir.y, .08f) / std::max(flatLength, .001f);
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    landscapeMetal = false;
#ifdef __APPLE__
    const char* mode = std::getenv("FPS_METAL_CANOPY");
    const bool verify = mode && std::strcmp(mode, "verify") == 0;
    if (gMapId == MAP_LOBBY && (!mode || std::strcmp(mode, "0") != 0))
        landscapeMetal = bakeMetalCanopy(trees, side, half, texel, away, slope, verify, landscapePixels);
#endif
    if (!landscapeMetal) bakeCanopyCpu(trees, side, half, texel, away, slope, landscapePixels);
    if (std::getenv("FPS_CANOPY_PROFILE")) {
        const double ms = std::chrono::duration<double, std::milli>(Clock::now()-start).count();
        std::printf("[canopy] %s %dx%d, %zu trees, %.2f ms\n",
                    landscapeMetal ? "Metal" : "CPU", side, side, trees.size(), ms);
    }
#ifdef __APPLE__
    if (verify && landscapeMetal) {
        std::vector<uint8_t> reference;
        bakeCanopyCpu(trees, side, half, texel, away, slope, reference);
        unsigned peakError=0;
        size_t differing=0;
        for (size_t i=0; i<reference.size(); ++i) {
            unsigned error=unsigned(std::abs(int(reference[i])-int(landscapePixels[i])));
            peakError=std::max(peakError,error);
            differing+=error!=0;
        }
        std::printf("[canopy] atlas verification: %zu / %zu bytes differ, max delta %u%s\n",
                    differing, reference.size(), peakError, peakError>1 ? " (CPU fallback)" : "");
        if (peakError>1) {
            landscapePixels.swap(reference);
            landscapeMetal=false;
        }
    }
#endif
    if (!landscapeTex) {
        glGenTextures(1, &landscapeTex);
        glBindTexture(GL_TEXTURE_2D, landscapeTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, landscapeTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, side, side, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, landscapePixels.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    // MAP_WOLF views forest from kilometres away: mips turn crowns into canopy density.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, gMapId == MAP_WOLF ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    if (gMapId == MAP_WOLF) glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Vegetation::destroyLandscape() {
    if (landscapeTex) glDeleteTextures(1, &landscapeTex);
    landscapeTex = 0;
    landscapeSun = glm::vec3(0);
}
