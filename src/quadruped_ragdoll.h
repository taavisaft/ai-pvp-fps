#pragma once
#include "quadruped_gait.h"

// Active ragdoll: Verlet/PBD particles on the gait joints, driven toward the gait
// pose by force-limited spring-damper motors. Limits scale with `strength`, so
// outside forces (bites, shoves, other bodies) can win. Zero is a corpse.
class QuadrupedBody {
public:
    static constexpr int N = QuadrupedGait::JointCount;
    using CollideFn = void (*)(glm::vec3& p, float radius);
    enum State { Standing, Fallen, Rising, Dead };

    void reset(const QuadrupedGait& pose, GroundFn ground, CollideFn collide);
    // planned: the locomotion velocity the gait intends (excludes recovery steps).
    void step(float dt, const QuadrupedGait& pose, glm::vec3 planned = glm::vec3(0));
    void push(int particle, glm::vec3 velocity, float dt);
    void stagger(float keep);   // multiply strength, e.g. .2 after a hit
    // Dead: limp, or (rigor > 0) still holding the last pose weakly, as a body that
    // fell into it does instead of flopping.
    void kill(float hold = 0) { state = Dead; strength = rigor = hold; }
    float rigor = 0;
    // Joins two bodies' particles (a bite): mass-weighted PBD distance, both react.
    static float couple(QuadrupedBody& a, int ia, QuadrupedBody& b, int ib, float rest);
    // Two animals bump: particles pushed out of the other's bone capsules.
    static void bump(QuadrupedBody& a, QuadrupedBody& b);
    // Bullet segment vs bone capsules: bone index or -1; lowers `best` (fraction) on a hit.
    int sweep(const glm::vec3& a, const glm::vec3& b, float& best) const;
    static bool vital(int bone);   // trunk, neck or head: a hit there is lethal
    glm::vec3 centre() const;
    // Keeps a plan root within `slack` metres (XZ) of where the body really is.
    void leash(glm::vec3& root, const QuadrupedGait& pose, float slack) const;
    float heading() const;      // degrees from pelvis to chest
    // Body capture point minus the gait pose capture point (XZ): momentum the
    // gait did not plan for. Small: step toward it. Large or lasting: fall.
    glm::vec2 captureOffset() const { return offset; }

    struct Link { int a, b; float min, max; };
    std::array<glm::vec3, N> p{}, prev{};
    std::array<float, N> inverseMass{}, radius{};
    std::array<bool, N> limp{};    // motors skip these (a gripping jaw, a held leg)
    std::array<float, N> force{};  // motor acceleration limit at full strength, m/s^2
    std::array<float, N> stiff{};  // posture spring, 1/s^2
    std::array<float, 4> legLength{};
    std::array<Link, 80> links{};
    int linkCount = 0, boneCount = 0;   // the first boneCount links are bones
    float strength = 1, stateTime = 0;
    float vigor = 1, size = 1;    // strength ceiling: wounds and exhaustion lower it
    State state = Standing;

private:
    void addLink(const QuadrupedGait& pose, int a, int b, float slackMin = 1, float slackMax = 1);
    void solve();
    void solveHinges();
    void solveSelf();    // legs stay out of the body's own trunk
    std::array<glm::vec3, N> lastPose{};
    glm::vec3 capture(const std::array<glm::vec3, N>& at, glm::vec3 velocity) const;
    glm::vec3 lastPlanned{0};
    bool hasPlanned = false;
    glm::vec2 offset{0};
    float unsteady = 0;
    GroundFn ground = nullptr;
    CollideFn collide = nullptr;
};
