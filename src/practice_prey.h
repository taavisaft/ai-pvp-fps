#pragma once
#include "quadruped_ragdoll.h"
#include "physics.h"
#include <cstdint>

class Renderer;
struct Frustum;

// Offline lobby prey deer on the shared gait engine and active body. Grazes,
// flees threats with zigzags and fatigue, keeps fighting while bitten.
class PracticePrey {
public:
    enum Mode { Graze, Alert, Flee, Down, ModeCount };
    enum Part { Throat, Trunk, Leg };

    void reset(const glm::vec3& spawn);
    void tick(float dt, glm::vec3 threat, bool chased);
    void draw(Renderer& renderer, const Frustum& frustum, bool debug) const;
    PracticeBulletTarget bulletTarget();

    // Bite interface for predators: nearest biteable particle within reach, or -1.
    int biteable(glm::vec3 at, float reach) const;
    glm::vec3 nearestPart(glm::vec3 at) const;    // closest bite point, to aim at
    void bitten(int particle);
    void released() { body.limp.fill(false); bite = -1; }
    bool alive() const { return body.state != QuadrupedBody::Dead; }
    bool fleeing() const { return mode == Flee; }
    glm::vec3 position() const { return root; }
    glm::vec3 velocity() const { return moved; }

    QuadrupedGait gait;
    QuadrupedBody body;
    float health = 1;

private:
    friend struct PracticeWolfTest;
    void hit(int bone, glm::vec3 direction);
    bool pickGraze();
    float random();

    glm::vec3 spawn{0}, home{0}, root{0}, target{0}, moved{0};
    float clock = 0, heading = 0, speed = 0, timer = 0, stamina = 1, calm = 0, deadTime = 0, zig = 0;
    int bite = -1;
    Part part = Trunk;
    Mode mode = Graze;
    uint32_t seed = 0x9E3779B9u;
    bool log = false;
};
