#pragma once
#include "quadruped_ragdoll.h"
#include "practice_prey.h"
#include "physics.h"
#include <cstdint>

class Renderer;
struct Frustum;

// Offline lobby wolf: wanders, trots, gallops, sniffs, stalks and watches the
// player. Motion comes from QuadrupedGait driving an active QuadrupedBody; no clips.
class PracticeWolf {
public:
    enum Mode { Idle, Sniff, Walk, Trot, Run, Stalk, Watch, Flee,
                Hunt, Chase, Lunge, Hold, Feed, Rest, Threat, ModeCount };

    void reset(const glm::vec3& spawn);
    void tick(float dt, const Player& player, PracticePrey* prey = nullptr);
    glm::vec3 position() const { return root; }
    bool alive() const { return body.state != QuadrupedBody::Dead; }
    glm::vec3 muzzlePosition() const { return body.p[QuadrupedGait::Muzzle]; }
    bool chasing() const { return mode == Chase || mode == Lunge || mode == Hold; }
    void draw(Renderer& renderer, const Frustum& frustum, bool debug) const;
    static const char* modeName(Mode mode);
    PracticeBulletTarget bulletTarget();

private:
    friend struct PracticeWolfTest;
    void choose(const Player& player);
    bool pickTarget(float minRange, float maxRange);
    float random();
    bool physical(float dt);    // fall/rise/death handling; true skips behaviour
    void hit(int bone, glm::vec3 direction);
    void hunt(float dt, PracticePrey* prey);
    void release(const char* why);
    void express(float dt);    // jaw and ears from mode and state
    void settle(float dt, float& desired);
    void attack(float dt, const Player& player);    // threat stance, strikes, leaps
    void startAction(int kind);
    void startJump(glm::vec3 to);    // clip-free procedural pounce / jump
    void homeIn(bool start);    // steer a leap onto the prey
    glm::vec3 route(float dt);
    void planHunt();                       // pick a hunt tactic
    bool closeIn(float dt, float d);        // carry it out; true: time to chase
    glm::vec3 coverSpot(float radius);      // a hidden spot behind the prey
    void stateInput(GaitInput& in) const;    // mood, rest, wounds and the action into the gait    // sit / lie blend, hurt legs heal and slow it

    QuadrupedGait gait;
    QuadrupedBody body;
    QuadrupedBody::State lastState = QuadrupedBody::Standing;
    glm::vec3 stepTarget{0};
    float sit = 0, lie = 0, hurt[4] = {}, fear = 0;    // rest pose blend; per-leg wound (FL, FR, HL, HR)
    bool lieDown = false, perch = false;    // this rest lies down / sits up after sitting
    float upright = 0;                      // sit-up blend
    int restHit = -1;                       // shot while resting: 0 flinch, 1 dying, -1 none
    float restHitTime = 0;
    int action = -1;                         // ActionProfile::Kind running, or -1
    float actionTime = 0, actionHeading = 0, actionReach = 1, angry = 0;    // reach: travel scale
    bool actionMirror = false, crept = false;    // crept: this stalk has made its first step               // the measured right turn, played as a left one
    enum Tactic { Sneaking, Flanking, Ambushing, Rushing };
    int tactic = 0;
    float huntPace = .9f, tacticTime = 0, waypointTime = 0, flankSide = 1, leadScale = 1, pounceAt = 3, burstAt = 8, lost = 0, frozen = 0;
    glm::vec3 waypoint{0}, lastCentre{0};    // lastCentre: the body's centre a tick ago, for its real speed
    bool jumping = false, striking = false;
    float jumpTime = 0, jumpDuration = .65f, jumpHeight = .55f, strikeTime = 0;
    glm::vec3 jumpStart{0}, jumpEnd{0}, strikeAim{0};
    glm::vec3 actionStart{0}, actionVelocity{0}, detour{0};
    float detourTime = 0;                    // this rest lies down after sitting
    float stepTime = 0, strain = 0;    // strain: planned turn + speed-change load, m/s^2
    glm::vec3 spawn{0}, home{0}, root{0}, target{0}, look{0};
    float heading = 0, speed = 0, yawRate = 0, timer = 0;
    float crouch = 0, sniff = 0, alert = 0, jaw = 0, ears = 0, clock = 0;
    Mode mode = Idle;
    int lastGait = 0, wounds = 0, bite = -1;
    PracticePrey* prey = nullptr;
    float huntCooldown = 15, chaseTime = 0, holdTime = 0, biteRest = 0;
    float deadTime = 0;
    uint32_t seed = 0x2545F491u;
    float treadmill = 0;    // FPS_WOLF_SPEED: circle home at a fixed speed
    bool log = false;
};
