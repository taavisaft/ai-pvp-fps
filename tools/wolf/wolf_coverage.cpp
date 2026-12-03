// Coverage: how closely our procedural wolf matches every reference clip.
// Each clip drives our gait with its own measured speed and turn rate plus the
// behaviour its name asks for (sit, lie, crouch, ...); body shapes (position and
// heading removed) are compared frame by frame, looping clips at their best phase.
// Usage: ./build/wolf_coverage [models/textures/wolf/clips.bin] [name filter] [joints]
#include "quadruped_ragdoll.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
using J = QuadrupedGait;
constexpr int N = QuadrupedBody::N;
constexpr float Dt = 1.f / 120.f;
float flat(float, float) { return 0.f; }

struct Clip { std::string name; int frames = 0; std::vector<glm::vec3> p; };
using Shape = std::array<glm::vec3, N>;

std::vector<Clip> load(const char* path) {
    std::vector<Clip> clips;
    FILE* f = fopen(path, "rb");
    if (!f) return clips;
    char magic[4];
    uint32_t count = 0, joints = 0;
    if (fread(magic, 4, 1, f) != 1 || fread(&count, 4, 1, f) != 1 || fread(&joints, 4, 1, f) != 1 || joints != N) {
        fclose(f);
        return clips;
    }
    for (uint32_t c = 0; c < count; ++c) {
        char name[32];
        uint32_t frames;
        float fps, speed;
        if (fread(name, 32, 1, f) != 1 || fread(&frames, 4, 1, f) != 1 || fread(&fps, 4, 1, f) != 1 ||
            fread(&speed, 4, 1, f) != 1) break;
        Clip clip{std::string(name, strnlen(name, 32)), int(frames), std::vector<glm::vec3>(frames * N)};
        if (fread(clip.p.data(), 12, frames * N, f) != frames * N) break;
        for (uint32_t i = 0; i < frames; ++i)    // put the root drift back: the real path
            for (int k = 0; k < N; ++k) clip.p[i * N + k].x += speed * i / 30.f;
        clips.push_back(std::move(clip));
    }
    fclose(f);
    return clips;
}

float yawOf(const glm::vec3* j) { return atan2f(j[J::Chest].z - j[J::Pelvis].z, j[J::Chest].x - j[J::Pelvis].x); }

// Joints relative to the body centre, turned to face +X; heights stay absolute.
Shape local(const glm::vec3* j) {
    const glm::vec3 c = (j[J::Pelvis] + j[J::Chest]) * .5f;
    const float a = -yawOf(j), ca = cosf(a), sa = sinf(a);
    Shape s;
    for (int k = 0; k < N; ++k) {
        const glm::vec3 d = j[k] - c;
        s[k] = {d.x * ca - d.z * sa, j[k].y, d.z * ca + d.x * sa};
    }
    return s;
}

float distance(const Shape& a, const Shape& b) {
    float sum = 0;
    int n = 0;
    for (int k = 0; k < N; ++k) {
        if (k >= J::Tail && k < J::Tail + 4) continue;    // tail is secondary motion
        sum += glm::length(a[k] - b[k]);
        ++n;
    }
    return sum / n;
}

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// What our model does for a clip: inputs at clip time t (0..1 of the clip).
struct Drive { float speed = 0, yawRate = 0; GaitInput in; const char* behaviour = "stand"; };

struct Scene {
    const Clip& clip;
    std::vector<float> speed, yawRate;    // measured from the clip, per frame
    bool looping = false;
    float meanSpeed = 0, meanYaw = 0;

    explicit Scene(const Clip& c) : clip(c) {
        const int n = c.frames;
        looping = has(c.name, "Loco_") || has(c.name, "Breathing") || (has(c.name, "Idle") && !has(c.name, "Stand_Idle"));
        std::vector<float> rawSpeed(n), rawYaw(n);
        for (int i = 0; i < n; ++i) {
            const int a = i > 0 ? i - 1 : 0, b = i + 1 < n ? i + 1 : n - 1;
            const glm::vec3* ja = &c.p[a * N];
            const glm::vec3* jb = &c.p[b * N];
            const glm::vec3 ca = (ja[J::Pelvis] + ja[J::Chest]) * .5f, cb = (jb[J::Pelvis] + jb[J::Chest]) * .5f;
            const float h = yawOf(&c.p[i * N]), span = (b - a) / 30.f;
            const glm::vec3 d = cb - ca;
            rawSpeed[i] = b > a ? (d.x * cosf(h) + d.z * sinf(h)) / span : 0.f;
            rawYaw[i] = b > a ? glm::degrees(remainderf(yawOf(jb) - yawOf(ja), 6.2831853f)) / span : 0.f;
        }
        speed.resize(n);
        yawRate.resize(n);
        for (int i = 0; i < n; ++i) {    // a 7-frame window irons out the stride's own surge
            float s = 0, y = 0;
            int m = 0;
            for (int k = i - 3; k <= i + 3; ++k) {
                if (k < 0 || k >= n) continue;
                s += rawSpeed[k];
                y += rawYaw[k];
                ++m;
            }
            speed[i] = s / m;
            yawRate[i] = y / m;
            meanSpeed += rawSpeed[i] / n;
            meanYaw += rawYaw[i] / n;
        }
    }

    Drive at(float t) const {
        Drive d;
        const int i = glm::clamp(int(t * (clip.frames - 1) + .5f), 0, clip.frames - 1);
        d.speed = looping ? meanSpeed : speed[i];
        d.yawRate = looping ? meanYaw : yawRate[i];
        const std::string& s = clip.name;
        if (has(s, "Loco_") || has(s, "Trans_Stand_to_") || has(s, "Turn")) d.behaviour = "gait";
        if (has(s, "Sneak")) { d.in.crouch = has(s, "Trans_") ? t : 1.f; d.behaviour = "gait, crouched"; }    // a start eases in
        auto ramp = [&](float a, float b) { return a + (b - a) * t; };
        if (has(s, "Sitting") || has(s, "SittingSpec")) { d.in.sit = 1; d.behaviour = "sit"; }
        if (has(s, "Lying")) { d.in.sit = d.in.lie = 1; d.behaviour = "lie"; }
        if (has(s, "Trans_Stand_to_Sitting")) d.in.sit = ramp(0, 1);
        if (has(s, "Trans_Sitting_to_Stand")) d.in.sit = ramp(1, 0);
        if (has(s, "Trans_Sitting_to_Lying")) d.in.lie = ramp(0, 1);
        if (has(s, "Trans_Lying_to_Sitting")) d.in.lie = ramp(1, 0);
        if (has(s, "Trans_Stand_to_Lying")) { d.in.sit = d.in.lie = t; d.in.lieDirect = true; }
        if (has(s, "Trans_Lying_to_Stand")) { d.in.sit = d.in.lie = 1.f - t; d.in.lieDirect = true; }
        if (has(s, "Trans_") && (has(s, "Sitting") || has(s, "Lying"))) d.behaviour = "rest transition";
        if (has(s, "SittingSpec")) { d.in.sitUp = 1; d.behaviour = "sit up"; }
        if (has(s, "Stand_Idle_01")) { d.in.action = ActionProfile::Glance; d.behaviour = "idle glance"; }
        if (has(s, "Stand_Idle_02")) { d.in.action = ActionProfile::Scent; d.behaviour = "idle scent"; }
        if (has(s, "Stand_Eating")) { d.in.action = ActionProfile::Eat; d.behaviour = "eat"; }
        if (has(s, "Hit_Stand_L")) { d.in.action = ActionProfile::HitLeft; d.behaviour = "hit flinch"; }
        if (has(s, "Hit_Stand_R")) { d.in.action = ActionProfile::HitRight; d.behaviour = "hit flinch"; }
        if (has(s, "Death_Stand_L")) { d.in.action = ActionProfile::DieLeft; d.behaviour = "dying collapse"; }
        if (has(s, "Death_Stand_R")) { d.in.action = ActionProfile::DieRight; d.behaviour = "dying collapse"; }
        if (has(s, "StandAngry")) { d.in.angry = 1; d.behaviour = "angry stance"; }
        if (has(s, "Trans_Stand_to_StandAngry")) d.in.angry = t;
        if (has(s, "Trans_StandAngry_to_Stand")) d.in.angry = 1.f - t;
        if (has(s, "Attack_StandAngry")) {
            d.in.action = has(s, "High") ? ActionProfile::StrikeHigh : ActionProfile::StrikeLow;
            d.behaviour = "standing attack";
        }
        if (has(s, "Attack_Run_01_Attack")) {
            d.in.action = has(s, "AttackL") ? ActionProfile::LeapLeft : has(s, "AttackR") ? ActionProfile::LeapRight
                                                                        : ActionProfile::LeapAhead;
            d.behaviour = "running attack";
        }
        const bool take2 = has(s, "_3f");
        if (has(s, "Trans_Stand_to_Run")) { d.in.action = take2 ? ActionProfile::StartRun2 : ActionProfile::StartRun; d.behaviour = "burst start"; }
        if (has(s, "Trans_Stand_to_Sprint")) { d.in.action = take2 ? ActionProfile::StartSprint2 : ActionProfile::StartSprint; d.behaviour = "burst start"; }
        if (has(s, "Trans_Stand_to_Sneak")) { d.in.action = ActionProfile::StartSneak; d.in.crouch = 1; d.behaviour = "stalk start"; }
        if (has(s, "Run_Turn180") || has(s, "Attack_Run_01_Turn")) { d.in.action = ActionProfile::TurnAbout; d.behaviour = "turn about"; }
        d.in.actionTime = has(s, "DeathPose") && clip.frames <= 2 ? 1.f : t;    // the held final pose (one 'pose' clip holds a whole fall)
        if (has(s, "Hit_Sitting") || has(s, "Hit_Lying") || has(s, "Death_Sitting") || has(s, "Death_Lying")) {
            d.in.sit = 1;
            d.in.lie = has(s, "Lying") ? 1.f : 0.f;
            d.in.restHit = has(s, "Death") ? 1 : 0;
            d.in.restHitTime = d.in.actionTime;
            d.behaviour = has(s, "Death") ? "dying at rest" : "hit at rest";
        }
        if (has(s, "CanonBall"))
            d.behaviour = d.in.sit > 0 ? "none (sit)" : "none";
        if (fabsf(d.speed) > .05f && !strcmp(d.behaviour, "stand")) d.behaviour = "gait";
        return d;
    }
};

struct Result { float plan, body; };

bool detail = false;

// Joint limits check: each leg joint's signed bend (180 = straight; the side of the
// bend measured against the line across the hips or shoulders), against the range
// the clips use. Counts frames outside it, for the plan and the body.
struct Limit { const char* name; float lo, hi; };
const Limit limits[4] = {{"front elbow", 199, 312}, {"front wrist", 84, 225}, {"hind stifle", 30, 146}, {"hind hock", 214, 334}};    // every clip, 0.5..99.5%
long outside[2][4] = {}, frames[2] = {};
float worst[2][4][2] = {{{999, -999}, {999, -999}, {999, -999}, {999, -999}}, {{999, -999}, {999, -999}, {999, -999}, {999, -999}}};
float bend(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 side) {
    const glm::vec3 u = glm::normalize(a - b), v = glm::normalize(c - b);
    const float angle = glm::degrees(acosf(glm::clamp(glm::dot(u, v), -1.f, 1.f)));
    return glm::dot(glm::cross(u, v), side) >= 0 ? angle : 360.f - angle;
}
void checkLimits(const glm::vec3* j, int which) {
    ++frames[which];
    for (int leg = 0; leg < 4; ++leg) {
        const int b = J::FrontLeft + 4 * leg, o = J::FrontLeft + 4 * (leg ^ 1);
        const glm::vec3 side = glm::normalize(leg % 2 ? j[b] - j[o] : j[o] - j[b]);
        for (int k = 0; k < 2; ++k) {
            const int which2 = (leg >= 2) * 2 + k;
            const float a = bend(j[b + k], j[b + k + 1], j[b + k + 2], side);
            worst[which][which2][0] = fminf(worst[which][which2][0], a);
            worst[which][which2][1] = fmaxf(worst[which][which2][1], a);
            if (a < limits[which2].lo - 3 || a > limits[which2].hi + 3) ++outside[which][which2];
        }
    }
}

Result run(const Scene& scene) {
    QuadrupedGait g;
    QuadrupedBody b;
    glm::vec3 root(0);
    float heading = 0;
    g.reset(wolfSpecies(), root, heading, flat);
    b.reset(g, flat, nullptr);
    auto step = [&](const Drive& d) {
        heading += d.yawRate * Dt;
        const glm::vec3 forward(cosf(glm::radians(heading)), 0, sinf(glm::radians(heading)));
        root += forward * d.speed * Dt;
        GaitInput in = d.in;
        in.root = root;
        in.velocity = forward * d.speed;
        in.heading = heading;
        in.yawRate = d.yawRate;
        g.update(Dt, in);
        b.step(Dt, g, in.velocity);
    };
    const Drive start = scene.at(0);
    // Settle into the clip's starting state, speeding up as the game does (6 m/s^2).
    const float ramp = fabsf(start.speed) / 6.f;
    for (float t = 0; t < ramp + 3.f; t += Dt) {
        Drive d = start;
        d.speed = start.speed * fminf(1.f, t / fmaxf(ramp, 1e-3f));
        step(d);
    }
    const int frames = scene.clip.frames;
    std::vector<Shape> plan(frames), body(frames);
    float clock = 0;
    for (int i = 0; i < frames; ++i) {
        const float t = frames > 1 ? float(i) / (frames - 1) : 0.f;
        for (; clock < i / 30.f; clock += Dt) step(scene.at(t));
        plan[i] = local(g.joints.data());
        checkLimits(g.joints.data(), 0);
        checkLimits(b.p.data(), 1);
        body[i] = local(b.p.data());
    }
    std::vector<Shape> ref(frames);
    for (int i = 0; i < frames; ++i) ref[i] = local(&scene.clip.p[i * N]);
    Result best{1e9f, 1e9f};
    int bestShift = 0;
    for (int shift = 0; shift < (scene.looping ? frames : 1); ++shift) {
        float p = 0, q = 0;
        for (int i = 0; i < frames; ++i) {
            p += distance(plan[i], ref[(i + shift) % frames]) / frames;
            q += distance(body[i], ref[(i + shift) % frames]) / frames;
        }
        if (q < best.body) { best = {p, q}; bestShift = shift; }
    }
    if (detail) {    // which joints miss, and when
        static const char* names[N] = {"pelvis", "chest", "neck base", "head", "muzzle", "FL hip", "FL elbow", "FL wrist",
            "FL paw", "FR hip", "FR elbow", "FR wrist", "FR paw", "HL hip", "HL knee", "HL hock", "HL paw", "HR hip",
            "HR knee", "HR hock", "HR paw", "tail 0", "tail 1", "tail 2", "tail 3", "spine A", "spine B", "blade L",
            "blade R", "neck mid"};
        for (int k = 0; k < N; ++k) {
            float e = 0;
            glm::vec3 off(0), at(0);
            for (int i = 0; i < frames; ++i) {
                const glm::vec3 d = body[i][k] - ref[(i + bestShift) % frames][k];
                e += glm::length(d) / frames;
                off += d / float(frames);
                at += ref[(i + bestShift) % frames][k] / float(frames);
            }
            printf("    %-10s %5.1f cm   ours - clip: fwd %+5.1f up %+5.1f right %+5.1f   (clip right %+5.1f)\n", names[k], e * 100,
                   off.x * 100, off.y * 100, off.z * 100, at.z * 100);
        }
        for (int i = 0; i < frames; i += frames / 8 + 1)
            printf("    t %.2f: plan %.1f body %.1f cm\n", float(i) / (frames - 1), distance(plan[i], ref[(i + bestShift) % frames]) * 100,
                   distance(body[i], ref[(i + bestShift) % frames]) * 100);
    }
    return best;
}
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "models/textures/wolf/clips.bin";
    const char* filter = argc > 2 ? argv[2] : "";
    detail = argc > 3 && !strcmp(argv[3], "joints");
    const std::vector<Clip> clips = load(path);
    if (clips.empty()) { fprintf(stderr, "cannot read %s\n", path); return 1; }
    printf("%-30s %-18s %8s %8s  %s\n", "clip", "our behaviour", "plan cm", "body cm", "match");
    int counts[4] = {};
    for (const Clip& c : clips) {
        if (!has(c.name, filter) || c.frames < 2) continue;
        const Scene scene(c);
        long before[2][4];
        for (int w = 0; w < 2; ++w) for (int k = 0; k < 4; ++k) before[w][k] = outside[w][k];
        const long framesBefore = frames[0];
        const Result r = run(scene);
        if (getenv("LIMITS")) {    // which clips' behaviours break joint ranges
            const float n = 2.f * fmaxf(1.f, float(frames[0] - framesBefore));
            bool any = false;
            for (int w = 0; w < 2; ++w) for (int k = 0; k < 4; ++k) any |= outside[w][k] - before[w][k] > n * .05f;
            if (any) {
                printf("  LIMITS %-28s", c.name.c_str());
                for (int w = 0; w < 2; ++w) for (int k = 0; k < 4; ++k) printf(" %s%.0f", k == 0 ? (w ? "| body " : "plan ") : "/", 100.f * (outside[w][k] - before[w][k]) / n);
                printf("   (elbow/wrist/stifle/hock %%)\n");
            }
        }
        const char* behaviour = scene.at(.5f).behaviour;
        const bool missing = !strncmp(behaviour, "none", 4);
        const int grade = missing ? 3 : r.body < .05f ? 0 : r.body < .09f ? 1 : 2;
        static const char* names[] = {"good", "fair", "poor", "MISSING"};
        ++counts[grade];
        printf("%-30s %-18s %8.1f %8.1f  %s\n", c.name.c_str(), behaviour, r.plan * 100, r.body * 100, names[grade]);
    }
    printf("\ngood (<5 cm) %d, fair (<9 cm) %d, poor %d, missing behaviour %d\n", counts[0], counts[1], counts[2], counts[3]);
    for (int w = 0; w < 2; ++w)
        for (int k = 0; k < 4; ++k)
            printf("%s %-12s clips %3.0f..%-3.0f  ours %4.0f..%-4.0f  outside %.1f%% of leg-frames\n", w ? "body" : "plan", limits[k].name,
                   limits[k].lo, limits[k].hi, worst[w][k][0], worst[w][k][1], 100.f * outside[w][k] / fmaxf(1.f, 2.f * frames[w]));
    return 0;
}
