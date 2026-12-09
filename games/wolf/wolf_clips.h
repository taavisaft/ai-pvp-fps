#pragma once
#include "quadruped_gait.h"
#include <glm/glm.hpp>
#include <vector>

// Baked 30-joint wolf clips loaded once from clips.bin (QuadrupedGait joint order).
// Local frame: +X forward, +Y up, +Z right, centered around mid-body, paws at y = 0.025.
class WolfClipBank {
public:
    static constexpr int Joints = QuadrupedGait::JointCount;
    enum Id { Stand, Sneak, WalkSlow, Walk, Trot, Run, Sprint, Jump, Count };

    struct Clip {
        int offset = 0;      // first joint index in `data`
        int frames = 0;
        float fps = 30.f;
        float speed = 0.f;
        float phase0 = 0.f;  // FL touchdown phase in [0, 1) for phase-synced blending
    };

    bool load();
    bool loaded() const { return ready; }
    const Clip& get(Id id) const { return clips[id]; }
    float duration(Id id) const { const Clip& c = clips[id]; return c.frames > 0 ? c.frames / c.fps : 1.f; }

    // Samples `id` at normalized `phase` (0..1, shifted by phase0 if synced) into `out[Joints]`.
    void sample(Id id, float phase, bool loop, bool synced, glm::vec3* out) const;

private:
    Clip clips[Count]{};
    std::vector<glm::vec3> data;
    bool ready = false;
};
