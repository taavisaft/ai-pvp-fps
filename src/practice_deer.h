#pragma once
#include "physics.h"
#include <array>

class Renderer;
struct Frustum;

class PracticeDeer {
public:
    void reset(const glm::vec3& spawn);
    void tick(float dt, const Player& player);
    void draw(Renderer& renderer, const Frustum& frustum, bool hitboxes) const;
    PracticeBulletTarget bulletTarget();

private:
    friend struct PracticeDeerTest;
    enum Joint {
        Pelvis, Chest, NeckBase, Poll, Muzzle,
        FrontLeft, FrontRight = FrontLeft + 4,
        HindLeft = FrontRight + 4, HindRight = HindLeft + 4,
        JointCount = HindRight + 4
    };
    struct Bone { int a, b; glm::vec2 half; };
    static constexpr int BoneCount = 24;
    static const Bone bones[BoneCount];
    struct Foot { glm::vec3 start{0}, goal{0}; bool planted = true; };
    struct Constraint { int a, b; float min, max; };

    void resetAt(glm::vec3 position, float heading);
    void follow(float dt, const Player& player);
    void pose(float dt, float speed);
    void collapse(int bone, const glm::vec3& direction);
    void stepCorpse(float dt);
    HitRegion region(const Bone& bone) const;

    std::array<glm::vec3, JointCount> joints{}, previous{};
    std::array<float, JointCount> inverseMass{}, radii{};
    std::array<Constraint, BoneCount + 20> links{};
    int linkCount = 0;
    std::array<Foot, 4> feet{};
    static constexpr unsigned TrailSize = 64;
    std::array<glm::vec3, TrailSize> trail{};
    glm::vec3 root{0}, waypoint{0};
    unsigned trailCount = 0, trailProgress = 0, waypointIndex = 0;
    float repathIn = 0, speed = 0, heading = 0;
    float clock = 0, stride = 0, graze = 1;
    float elevation = 0, verticalSpeed = 0;
    float deadTime = 0, quietTime = 0;
    bool airborne = false, dead = false, settled = false;
    bool following = false, retreating = false, playerRising = false;
};
