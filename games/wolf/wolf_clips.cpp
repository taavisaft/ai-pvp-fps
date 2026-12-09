#include "wolf_clips.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {
constexpr float MidBodyX = .32f;

const char* const ClipNames[WolfClipBank::Count] = {
    "Stand_Breathing_01",
    "Loco_Sneak",
    "Loco_WalkSlow",
    "Loco_Walk",
    "Loco_Trot",
    "Loco_Run",
    "Loco_Sprint",
    "Attack_Run_01_AttackF",
};

// Finds Front-Left paw touchdown frame (swing -> stance transition) so all gaits align at phase 0.
float detectPhase0(const glm::vec3* frames, int count) {
    if (count < 4) return 0.f;
    constexpr int FLPaw = QuadrupedGait::FrontLeft + 3;
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < count; ++i) {
        const float y = frames[i * WolfClipBank::Joints + FLPaw].y;
        if (y < lo) lo = y;
        if (y > hi) hi = y;
    }
    if (hi - lo < .03f) return 0.f;
    const float thresh = lo + .2f * (hi - lo);
    for (int i = 0; i < count; ++i) {
        const int prev = (i + count - 1) % count;
        if (frames[prev * WolfClipBank::Joints + FLPaw].y > thresh &&
            frames[i * WolfClipBank::Joints + FLPaw].y <= thresh)
            return float(i) / float(count);
    }
    int best = 0;
    for (int i = 1; i < count; ++i)
        if (frames[i * WolfClipBank::Joints + FLPaw].y < frames[best * WolfClipBank::Joints + FLPaw].y)
            best = i;
    return float(best) / float(count);
}
}

bool WolfClipBank::load() {
    ready = false;
    data.clear();
    for (Clip& c : clips) c = Clip{};

    FILE* f = fopen("models/textures/wolf/clips.bin", "rb");
    if (!f) f = fopen("textures/wolf/clips.bin", "rb");
    if (!f) return false;

    char magic[4]{};
    uint32_t clipCount = 0, jointCount = 0;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "WCL1", 4) != 0 ||
        fread(&clipCount, 4, 1, f) != 1 || fread(&jointCount, 4, 1, f) != 1 ||
        jointCount != Joints) {
        fclose(f);
        return false;
    }

    bool found[Count]{};
    for (uint32_t i = 0; i < clipCount; ++i) {
        char name[32]{};
        uint32_t frames = 0;
        float fps = 30.f, speed = 0.f;
        if (fread(name, 1, 32, f) != 32 || fread(&frames, 4, 1, f) != 1 ||
            fread(&fps, 4, 1, f) != 1 || fread(&speed, 4, 1, f) != 1) {
            fclose(f);
            return false;
        }
        name[31] = '\0';
        int slot = -1;
        for (int k = 0; k < Count; ++k)
            if (strcmp(name, ClipNames[k]) == 0) { slot = k; break; }

        const size_t floats = size_t(frames) * Joints * 3;
        if (slot < 0) {
            fseek(f, long(floats * sizeof(float)), SEEK_CUR);
            continue;
        }
        const int base = int(data.size());
        data.resize(base + size_t(frames) * Joints);
        if (fread(&data[base], sizeof(glm::vec3), size_t(frames) * Joints, f) != size_t(frames) * Joints) {
            fclose(f);
            return false;
        }
        for (size_t k = 0; k < size_t(frames) * Joints; ++k) data[base + k].x -= MidBodyX;
        clips[slot] = {base, int(frames), fps, speed, detectPhase0(&data[base], int(frames))};
        found[slot] = true;
    }
    fclose(f);

    for (bool ok : found) if (!ok) return false;
    ready = true;
    return true;
}

void WolfClipBank::sample(Id id, float phase, bool loop, bool synced, glm::vec3* out) const {
    const Clip& c = clips[id];
    if (c.frames <= 0) return;
    float p = synced ? phase + c.phase0 : phase;
    p = loop ? p - floorf(p) : glm::clamp(p, 0.f, 1.f);
    const float f = loop ? p * c.frames : p * (c.frames - 1);
    const int i0 = loop ? int(floorf(f)) % c.frames : glm::min(int(f), c.frames - 1);
    const int i1 = loop ? (i0 + 1) % c.frames : glm::min(i0 + 1, c.frames - 1);
    const float w = f - floorf(f);
    const glm::vec3* a = &data[c.offset + i0 * Joints];
    const glm::vec3* b = &data[c.offset + i1 * Joints];
    for (int j = 0; j < Joints; ++j) out[j] = a[j] + (b[j] - a[j]) * w;
}
