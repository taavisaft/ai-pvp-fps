#pragma once
#include <glm/glm.hpp>
#include <array>

// Clip-free quadruped locomotion: gait table, Froude stride scaling, Raibert-style
// foot placement, leg IK, sprung body, stabilized head and tail. Species are data.
// Measured motion shapes for one gait, per leg (FL, FR, HL, HR): metapodial tilt from vertical
// over the leg's cycle from touchdown (16 samples, degrees, + = ankle ahead of paw),
// and the swing path's rise (0..1 of peak lift) and advance (0..1 of the step) over
// the swing (8 samples). duty is the source's planted fraction, for phase mapping.
// trunk: whole-body motion over the stride from the front-left touchdown, as offsets
// from the mean (bob, sway, surge, head bob in metres; pitch, rolls, yaw in degrees).
struct GaitProfile {
    enum Trunk { Bob, Pitch, HipRoll, ShoulderRoll, Sway, Surge, Yaw, HeadBob, TrunkCount };
    float duty[4];
    float meta[4][16];
    float rise[4][8];
    float advance[4][8];
    float trunk[TrunkCount][16];
    float side[4][16];      // pastern side tilt over the cycle, degrees, + = toward the right
    float twist[4][16];     // knee bend twisted off the fore-aft plane, degrees, + = toward the right
};

// How each joint travels in a rest transition (measured from a clip, never played
// back): progress along its start-to-end line and the path's bow off that line
// (forward, up, right), 9 samples over the move.
struct RestMove {
    float progress[30][9];
    float path[30][9][3];
};

// A stance, attack, idle or meal measured from a clip (never played back): samples over the
// move of root travel and turn from the start heading, chest and pelvis joint
// heights, the muzzle from the body centre, each paw's reach, lift and side, and body roll.
struct ActionProfile {
    enum Kind { Angry, StrikeLow, StrikeHigh, LeapAhead, LeapLeft, LeapRight, Glance, Scent, Eat,
                HitLeft, HitRight, DieLeft, DieRight, StartRun, StartSprint, TurnAbout,
                StartRun2, StartSprint2, StartSneak, KindCount };    // 2: the clips' other take
    enum Channel { Forward, Side, Turn, ChestY, PelvisY, MuzzleF, MuzzleU, MuzzleS, PawF, PawU,
                   Roll = 16, PawS, Leg = 21, ChannelCount = 45 };    // PawS + leg: sideways, + = right;
                   // Leg + 6 * leg: elbow / knee (forward, up, right), then wrist / hock
    static constexpr int Samples = 33;
    float duration;
    float channel[ChannelCount][Samples];    // paws: PawF + 2 * leg, PawU + 2 * leg
};

struct Gait {
    const char* name;
    float phase[4];      // FL, FR, HL, HR cycle offsets
    float duty;          // planted fraction of the cycle
    float froudeUp;      // switch to the next gait above this Froude number
    float froudeDown;    // switch back to the previous gait below this
    float dutyHind;      // hind legs' planted fraction (duty is the front legs')
    float lift, liftHind;// paw lift at mid-swing, metres, front / hind
    float drop;          // body carried this fraction lower than standing
    const GaitProfile* profile = nullptr;   // measured shapes; none = formula swing
};

struct QuadrupedSpecies {
    float frontLeg[3], hindLeg[3];   // upper, lower, metapodial lengths
    float frontHeight, hindHeight;   // standing shoulder/hip joint height
    float bodyHalf, hipHalfWidth;
    float neckBase[2];               // forward, up from chest joint
    float neck, head, muzzle;
    float tailSegment;
    float frontPastern, hindPastern; // metapodial tilt from vertical, degrees
    const Gait* gaits;
    int gaitCount;
    float neckPitch[3];              // degrees above horizontal: stand, trot, gallop
    float neckBaseLow[2];            // neck root when the head is down (graze/sniff)
    float mass;                      // kg; scales the active body
    float tailBase[2];               // tail root behind and above the hip joint
    float spineAt[2];                // spine joints as fractions from hip to shoulder joint
    float spineArch;                 // resting rise of the back above the hip-shoulder line
    float scapula[3];                // blade top from the shoulder joint: back, up, inward
    float scapulaSwing;              // blade rotation at full leg reach, degrees
    float swingCurl[2];              // extra carpus / hock fold at mid-swing, degrees
    float pasternReach[2];           // extra metapodial lean with the paw a leg-half ahead, degrees
    float maxExtend[2];              // straightest elbow / stifle angle, degrees
    float swingLift[2];              // front / hind paw lift as a share of the shared swing height
    float pasternLoad[2];            // metapodial give under full stance load, degrees
    float strideScale;               // stride length relative to the Froude rule
    float trackWidth[2];             // paw placement from the midline, front / hind (single-tracking < hip width)
    float headPitch;                 // skull pitch offset from the neck, degrees
    float tailAngle;                 // relaxed tail carriage below horizontal at a walk, degrees
    float tailRun;                   // tail carriage at full speed, degrees
    float kneeOut[2];                // elbow / stifle pushed outward when paws track inside the hips
    const float (*rest)[30][3] = nullptr;    // sit, lie, sit up poses: forward, up, right per joint
    const RestMove* restMoves = nullptr;     // stand->sit, sit->stand, sit->lie, lie->sit, hit sitting / lying, die sitting / lying
    const ActionProfile* actions = nullptr;  // ActionProfile::KindCount of them
};

struct GaitInput {
    glm::vec3 root{0};       // ground point under body centre
    glm::vec3 velocity{0};   // world XZ velocity
    float heading = 0;       // degrees, 0 = +X
    float yawRate = 0;       // degrees per second
    float crouch = 0;        // 0 stand, 1 stalking low
    float sniff = 0;         // 0..1 head to ground
    float alert = 0;         // 0..1 head and tail raised
    float fear = 0;          // 0..1 tail tucked under, head low (overrides alert's tail)
    float urgency = 0;       // 0..1 balance recovery: quick, low steps
    glm::vec3 shift{0};      // recovery-step velocity: moves foot placement only
    glm::vec3 gaze{0};
    bool hasGaze = false;
    float sit = 0, lie = 0;  // 0..1 toward the species' rest poses (lie goes by way of sit)
    float sitUp = 0;         // 0..1 a sit rises onto the haunches, forepaws up
    bool lieDirect = false;  // lie down from standing (and up again) in one move, sit and lie together
    int restHit = -1;        // while sitting or lying: 0 flinch, 1 die (the measured move), or -1
    float restHitTime = 0;   // 0..1 through it
    float hurt[4] = {};      // 0..1 per leg (FL, FR, HL, HR): the animal limps off it
    float angry = 0;         // 0..1 toward the angry stance
    int action = -1;         // ActionProfile::Kind playing on top (an attack), or -1
    float actionTime = 0;    // 0..1 through it
    bool actionMirror = false;    // left for right (the measured turn is to the right)
    bool hasAim = false;     // attacks bend the neck toward this (a bite point)
    glm::vec3 aim{0};
    float jump = 0;          // 0 = none, 0..1 = procedural jump/pounce (gather -> launch -> flight -> land)
    float jumpHeight = 0;    // peak arc height above ground, metres
    float strike = 0;        // 0 = none, 0..1 = procedural 3D bite-strike toward `aim`
};

using GroundFn = float (*)(float x, float z);
using BlockedFn = bool (*)(float x, float z);

class QuadrupedGait {
public:
    enum Joint {
        Pelvis, Chest, NeckBase, Head, Muzzle,
        FrontLeft, FrontRight = FrontLeft + 4,
        HindLeft = FrontRight + 4, HindRight = HindLeft + 4,
        Tail = HindRight + 4,
        SpineA = Tail + 4, SpineB, ScapulaLeft, ScapulaRight, NeckMid,
        JointCount
    };
    struct Foot { glm::vec3 pos{0}, start{0}, goal{0}; bool planted = true; };

    void reset(const QuadrupedSpecies& species, glm::vec3 root, float heading,
               GroundFn ground, BlockedFn blocked = nullptr);
    void update(float dt, const GaitInput& in);

    static float froude(float speed, float legLength);
    static float strideLength(float speed, float legLength);
    static float legPhase(float stride, float offset);

    const QuadrupedSpecies* species = nullptr;
    std::array<glm::vec3, JointCount> joints{};
    std::array<Foot, 4> feet{};
    float stride = 0, frequency = 0, duty = .65f, dutyHind = .65f, liftFront = .1f, liftHind = .1f, drop = 0, fr = 0;
    float actionChannel(int kind, int channel, float t, bool mirror = false) const;    // measured value at t (0..1)
    float legDuty(int leg) const { return dutyLeg[leg] * (1.f - .3f * hurt[leg]); }    // a hurt leg lands briefly
    float dutyLeg[4] = {.65f, .65f, .65f, .65f};    // each leg's planted fraction (measured where profiled)
    float hurt[4] = {};
    float burst = 0;                 // 0..1 an attack's explosive effort (the body drives harder)
    float weight[3] = {1, 0, 0};     // smoothed share of each gait, for blending profiles
    float offsets[4] = {};
    int gait = 0;

private:
    glm::vec3 neutral(int leg, glm::vec3 root, glm::vec3 forward, glm::vec3 right) const;
    glm::vec3 place(int leg, glm::vec3 base, glm::vec3 reach) const;
    void stepGait(float dt, float speed);
    void stepFeet(float dt, const GaitInput& in, glm::vec3 forward, glm::vec3 right, float speed);
    void stepBody(float dt, const GaitInput& in, glm::vec3 forward, glm::vec3 right, float speed);
    void stepHead(float dt, const GaitInput& in, glm::vec3 forward, float speed);
    void stepTail(float dt, const GaitInput& in, float speed);
    void solveLeg(int leg, glm::vec3 forward, float swing, float load);
    void applyRest(float dt, const GaitInput& in, glm::vec3 forward, glm::vec3 right);
    float actionWeight(const GaitInput& in) const;
    void actionTrunk(const GaitInput& in, glm::vec3 forward);
    void actionFeet(const GaitInput& in, glm::vec3 forward, glm::vec3 right);
    void actionHead(const GaitInput& in, glm::vec3 forward, glm::vec3 right);
    void applyJump(float dt, const GaitInput& in, glm::vec3 forward, glm::vec3 right);
    void applyStrike(const GaitInput& in, glm::vec3 forward, glm::vec3 right);

    GroundFn ground = nullptr;
    BlockedFn blocked = nullptr;
    float legLength = .5f;
    float chestY = 0, pelvisY = 0, chestVel = 0, pelvisVel = 0;
    float lastSpeed = 0, lean = 0, bend = 0;
    glm::vec3 headRel{0};
    float lookYaw = 0, lookPitch = 0, looking = 0;    // smoothed gaze: radians, share
    std::array<glm::vec3, 4> tailVel{}, tailOff{};    // tail segments relative to their parent
    std::array<float, 4> swingAmount{}, loadAmount{}, phaseNow{}, tuck{};    // tuck: hurt paw held up
    glm::vec3 legBend[4]{}, legAnkle[4]{};    // an action's measured knee and ankle targets
    float legShape = 0;                       // how much the legs follow them
    float breathClock = 0, restClock = 0, lastSit = 0, lastLie = 0, angryNow = 0, still = 1, crouchNow = 0, slowNow = 0;    // slow: share of the slow walk
    float gaitSpeed = 0, speedChange = 0;    // smoothed acceleration: the slow walk is for steady pace only    // still: standing, not walking
    bool sitting = true, lying = true;    // direction of the last sit / lie change
    // Profile-weighted value: f(profile, row, phase) per gait, blended by weight; returns
    // the profiled share in `share` (the rest falls back to the formula).
    template<class F> float profiled(F f, float& share) const;
    float profileTilt(int leg, float& share) const;
    void profileLeg(int leg, float& side, float& twist, float& share) const;    // measured pastern side tilt, knee twist
    float trunkMotion(int channel) const;    // measured body motion now, faded in with speed
    float profileShare() const;              // how much of the current gait is measured
};

extern const GaitProfile wolfProfiles[3];    // walk, trot, gallop (generated)
extern const float wolfRest[5][QuadrupedGait::JointCount][3];    // sit, lie, sit up, dead from sit / lie (generated)
extern const RestMove wolfRestMoves[10];
extern const ActionProfile wolfActions[ActionProfile::KindCount];
const QuadrupedSpecies& wolfSpecies();
const QuadrupedSpecies& deerSpecies();
