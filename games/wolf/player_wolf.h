#pragma once
#include "quadruped_gait.h"
#include "wolf_clips.h"
#include "wolf_ik.h"
#include <array>

struct Renderer;

// What the player asks of the wolf this tick.
struct WolfControl {
    glm::vec3 wish{0};      // flat world direction to travel, zero = stand
    glm::vec3 look{0};      // camera view direction, for the head
    bool sprint = false, sneak = false, jump = false;
};

// Player-driven wolf: phase-synced clip blending + inertialization + terrain IK.
class PlayerWolf {
public:
    void reset(glm::vec3 at, float headingDegrees);
    void tick(float dt, const WolfControl& control);
    void draw(Renderer& r) const;
    glm::vec3 position() const { return root; }
    glm::vec3 focus() const;    // camera target: mid-body
    float pace() const { return speed; }
    const char* gaitName() const;

private:
    void travel(float dt, const WolfControl& control);
    void leap(float dt);
    void samplePose(float dt, const WolfControl& control, glm::vec3* localOut);
    void triggerInertialize(const glm::vec3* fromPose, const glm::vec3* toPose);

    WolfClipBank clips;
    WolfIKState ik;
    QuadrupedGait fallback;     // used only if clips.bin is missing
    std::array<glm::vec3, WolfClipBank::Joints> worldPose{};
    std::array<glm::vec3, WolfClipBank::Joints> lastLocal{};
    std::array<glm::vec3, WolfClipBank::Joints> inertOff{};
    std::array<glm::vec3, WolfClipBank::Joints> inertVel{};

    glm::vec3 root{0}, velocity{0};
    float heading = 0, speed = 0, yawRate = 0, crouch = 0, jaw = 0, ears = .4f;
    float phase = 0, standPhase = 0, jumpTime = 0, jumpDuration = .95f;
    float airY = 0, jumpStartY = 0;
    float bend = 0, lean = 0, lookYaw = 0, lookPitch = 0;
    int lastMode = 0;           // 0 = normal, 1 = sneak, 2 = jump
    bool jumping = false, jumpHeld = false;
    const char* currentGait = "stand";
};
