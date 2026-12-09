#pragma once
#include "quadruped_ragdoll.h"

struct Renderer;

// What the player asks of the wolf this tick.
struct WolfControl {
    glm::vec3 wish{0};      // flat world direction to travel, zero = stand
    glm::vec3 look{0};      // camera view direction, for the head
    bool sprint = false, sneak = false, jump = false;
};

// Player-driven wolf: QuadrupedGait driving an active QuadrupedBody, no clips.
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
    glm::vec3 recover(float dt, float lastSpeed);    // balance step velocity

    QuadrupedGait gait;
    QuadrupedBody body;
    QuadrupedBody::State lastState = QuadrupedBody::Standing;
    glm::vec3 root{0}, stepTarget{0}, jumpStart{0}, jumpEnd{0}, velocity{0};
    float heading = 0, speed = 0, yawRate = 0, crouch = 0, jaw = 0, ears = .4f;
    float stepTime = 0, strain = 0, jumpTime = 0, jumpDuration = .65f, jumpHeight = .55f;
    bool jumping = false, jumpHeld = false;
};
