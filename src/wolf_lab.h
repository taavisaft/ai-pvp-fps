#pragma once
#include "quadruped_ragdoll.h"
#include <array>
#include <cstdint>
#include <vector>

class Renderer;
struct Frustum;
struct Camera;

// Offline movement lab (FPS_WOLF_LAB=1): one wolf on a treadmill on a flat stage,
// no behaviour. Pick a movement, slow or pause time, orbit the camera, toggle the
// mesh / physics skeleton / planned pose, read joint angles against reference
// data, edit wolf-tuning.txt live, and save numbered snapshots (Y) to wolf-lab/.
// G plays the baked reference clips (clips.bin) as a second wolf beside it.
class WolfLab {
public:
    enum Move { Stand, Walk, Trot, Gallop, Ramp, Circle, StopGo, Sniff, Stalk, Alert, Shove, Fall,
                StandWalk, WalkTrot, TrotGallop, GallopStop, TurnLeft, TurnRight, UTurn,
                Sit, Lie, LimpFront, LimpHind, LookAround, Afraid,
                Angry, StrikeLow, StrikeHigh, LeapAhead, LeapLeft, LeapRight, Glance, Scent, Eat, SitUp,
                HitLeft, HitRight, DieLeft, DieRight, HitSitting, HitLying, DieSitting, DieLying,
                StartRun, StartSprint, TurnAbout, Pounce, LieDirect, MoveCount };

    bool active = false;
    void init(glm::vec3 near);
    void update(float dt, Camera& cam);           // keys, simulation, camera
    void draw(Renderer& r, const Frustum& frustum) const;
    void drawHud(Renderer& r) const;
    void drawMenu(Renderer& r) const;
    const char* takeSnapshot();                   // frame path to dump this frame, once

private:
    struct Range { float lo = 999, hi = -999; void add(float v) { lo = v < lo ? v : lo; hi = v > hi ? v : hi; } };
    enum Angle { Scapula, Elbow, Carpus, Stifle, Hip, AngleCount };

    void keys(Camera& cam);
    void menu();                                  // mouse picking in the open menu
    void selectMove(int move);
    void selectClip(int clip);                    // -1 hides the clip
    struct Item { float x, y, w; int move, clip; };
    int menuItems(Item* out) const;               // layout shared by picking and drawing
    void tick(float dt);
    void measure();
    void restart();                               // reset gait and body where the wolf stands
    void shift(glm::vec3 by);                     // treadmill wrap: move everything
    bool loadTuning(bool force);
    void writeTuning() const;
    void saveSnapshot();
    bool loadClips();
    void stepClip(float dt);
    static void angles(const glm::vec3* joints, float heading, float* out);
    static const char* moveName(int move);

    QuadrupedSpecies species{};
    std::array<Gait, 3> gaits{};
    QuadrupedGait gait;
    QuadrupedBody body;
    glm::vec3 stage{0}, root{0};
    float heading = 0, speed = 2.5f, pace = 0, clock = 0, moveTime = 0, acc = 0, jaw = 0, ears = 0;
    float yaw = -90, pitch = -8, distance = 3.2f, timeScale = 1, tuningCheck = 0;
    int move = Trot, view = 0, frame = 0, snapshot = 0, tuningError = 0;
    long long tuningStamp = 0;
    bool paused = false, stepOnce = false, showMesh = true, showBody = false, showPose = false,
         showFeet = true, shotPending = false;
    QuadrupedBody::State lastState = QuadrupedBody::Standing;
    std::array<uint8_t, 64> watched{};            // previous key states for edge detection
    std::array<uint8_t, 72> footfall{};           // planted bits per tick, newest last
    std::array<Range, AngleCount> stride{}, shown{};
    float current[AngleCount] = {};
    float prevStride = 0;
    struct Clip { char name[32]; uint32_t frames, offset, touchdown; float fps, speed; };
    static constexpr int MaxClips = 128;
    std::array<Clip, MaxClips> clips{};
    std::vector<glm::vec3> clipFrames;            // filled once at init
    std::array<glm::vec3, QuadrupedBody::N> clipJoints{};
    float clipAngles[AngleCount] = {};
    float clipTime = 0;
    float sit = 0, lie = 0, upright = 0;          // rest pose blend for the sit / lie / sit-up moves
    float angry = 0, actionTime = 0, actionHeading = 0, actionReach = 1;
    int action = -1;                              // attack playing in the attack moves
    glm::vec3 actionStart{0};
    void stepAction(float dt, GaitInput& in);     // angry stance, strikes and leaps
    void stepRestHit(float dt, GaitInput& in);    // shot while sitting or lying
    int restHit = -1;
    bool mirror = false;
    float restHitTime = 0, jumpTime = -1.f;
    int clipCount = 0, clip = -1;                 // -1: no clip shown
    bool syncSpeed = false, menuOpen = false, mouseWas = false;
    float menuYaw = 0, menuPitch = 0;
    int hover = -1;
    char status[96] = "";
    char shotPath[64] = "";
};
