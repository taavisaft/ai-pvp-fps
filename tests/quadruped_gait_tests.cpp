#include "practice_wolf.h"
#include "map.h"
#include <chrono>
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (0)

namespace {
constexpr float dt = 1.f / PHYS_HZ;
float flat(float, float) { return 0.f; }
float slope(float x, float) { return .25f * x; }

bool finite(const QuadrupedGait& g) {
    for (const glm::vec3& p : g.joints)
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    return true;
}

glm::vec3 root(0);    // shared so consecutive drives continue the path

struct Run { float duty[4]; float slip; float diagonal; float bone; bool ok; int gait; };

// Drive the gait engine straight along +X at a fixed speed.
Run drive(QuadrupedGait& g, float speed, float seconds, GroundFn ground) {
    Run run{};
    run.ok = true;
    const QuadrupedSpecies& s = wolfSpecies();
    int planted[4] = {}, steps = 0, agree = 0;
    glm::vec3 last[4];
    bool wasPlanted[4];
    for (int i = 0; i < 4; ++i) { last[i] = g.feet[i].pos; wasPlanted[i] = g.feet[i].planted; }
    for (float t = 0; t < seconds; t += dt) {
        root.x += speed * dt;
        root.y = ground(root.x, root.z);
        GaitInput in;
        in.root = root;
        in.velocity = {speed, 0, 0};
        g.update(dt, in);
        run.ok &= finite(g);
        const bool measure = t >= seconds * .5f;    // let gait blend settle
        for (int i = 0; i < 4; ++i) {
            if (measure && g.feet[i].planted && wasPlanted[i])
                run.slip = fmaxf(run.slip, glm::length(g.feet[i].pos - last[i]));
            last[i] = g.feet[i].pos;
            wasPlanted[i] = g.feet[i].planted;
        }
        if (!measure) continue;
        ++steps;
        for (int i = 0; i < 4; ++i) {
            planted[i] += g.feet[i].planted;
            const float* len = i < 2 ? s.frontLeg : s.hindLeg;
            const glm::vec3* j = g.joints.data() + QuadrupedGait::FrontLeft + 4 * i;
            for (int k = 0; k < 3; ++k)
                run.bone = fmaxf(run.bone, fabsf(glm::length(j[k + 1] - j[k]) - len[k]));
        }
        agree += g.feet[0].planted == g.feet[3].planted && g.feet[1].planted == g.feet[2].planted;
    }
    for (int i = 0; i < 4; ++i) run.duty[i] = float(planted[i]) / steps;
    run.diagonal = float(agree) / steps;
    run.gait = g.gait;
    return run;
}
}

// Calibration against the rigged wolf's locomotion clips (tools/wolf/clip_reference.py):
// walk 1.42 m/s strides 1.28 m with duty 0.50 front / 0.63 hind and each hind paw
// landing ~0.78 stride after the front paw on its side (lateral sequence); trot
// 3.02 m/s strides 1.91 m; the walk elbow folds deeply in swing (clip minimum 71) and
// the hock extends at push-off (clip maximum 148).
// Standing wolf watching a target that crosses behind it: the head turns far round
// smoothly and never whips across the back to the other side.
void lookBack() {
    QuadrupedGait g;
    g.reset(wolfSpecies(), glm::vec3(0), 0, flat);
    auto headYaw = [&] {
        const glm::vec3 d = g.joints[QuadrupedGait::Muzzle] - g.joints[QuadrupedGait::Head];
        return glm::degrees(atan2f(d.z, d.x));
    };
    float last = headYaw(), worst = 0, most = 0;
    for (int i = 0; i < PHYS_HZ * 6; ++i) {
        const float a = glm::radians(90.f + 180.f * fminf(1.f, i / (PHYS_HZ * 2.f)));    // right side, round to behind
        GaitInput in;
        in.hasGaze = true;
        in.gaze = glm::vec3(5.f * cosf(a), .6f, 5.f * sinf(a) + .02f * sinf(i * 1.7f));    // jitter across the back line
        g.update(dt, in);
        const float yaw = headYaw();
        worst = fmaxf(worst, fabsf(remainderf(yaw - last, 360.f)));
        most = fmaxf(most, fabsf(yaw));
        last = yaw;
    }
    std::printf("look back: head turned %.0f deg, largest step %.1f deg/frame\n", most, worst);
    CHECK(finite(g));
    CHECK(most > 85.f);
    CHECK(worst < 6.f);
}

void referenceClips() {
    using J = QuadrupedGait;
    auto angle = [](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        glm::vec3 u = glm::normalize(a - b), v = glm::normalize(c - b);
        return glm::degrees(acosf(glm::clamp(glm::dot(u, v), -1.f, 1.f)));
    };
    for (float speed : {1.42f, 3.02f}) {
        QuadrupedGait g;
        root = glm::vec3(0);
        g.reset(wolfSpecies(), root, 0, flat);
        float elbowMin = 999, hockMax = 0, planted[4] = {}, downAt[4] = {-1, -1, -1, -1};
        float rollLo = 99, rollHi = -99, swayLo = 99, swayHi = -99, surgeLo = 99, surgeHi = -99;
        bool was[4] = {true, true, true, true};
        int n = 0;
        for (int t = 0; t < 720; ++t) {
            root.x += speed * dt;
            GaitInput in;
            in.root = root;
            in.velocity = {speed, 0, 0};
            g.update(dt, in);
            if (t < 300) { for (int l = 0; l < 4; ++l) was[l] = g.feet[l].planted; continue; }
            elbowMin = fminf(elbowMin, angle(g.joints[J::FrontLeft], g.joints[J::FrontLeft + 1], g.joints[J::FrontLeft + 2]));
            hockMax = fmaxf(hockMax, angle(g.joints[J::HindLeft + 1], g.joints[J::HindLeft + 2], g.joints[J::HindLeft + 3]));
            const glm::vec3 hips = g.joints[J::HindRight] - g.joints[J::HindLeft];
            const glm::vec3 centre = (g.joints[J::Pelvis] + g.joints[J::Chest]) * .5f;
            const float roll = glm::degrees(atan2f(hips.y, hips.z));
            rollLo = fminf(rollLo, roll); rollHi = fmaxf(rollHi, roll);
            swayLo = fminf(swayLo, centre.z); swayHi = fmaxf(swayHi, centre.z);
            surgeLo = fminf(surgeLo, centre.x - root.x); surgeHi = fmaxf(surgeHi, centre.x - root.x);
            for (int l = 0; l < 4; ++l) {
                planted[l] += g.feet[l].planted;
                if (g.feet[l].planted && !was[l] && downAt[l] < 0 && (l == 0 || downAt[0] >= 0)) downAt[l] = float(n);
                was[l] = g.feet[l].planted;
            }
            ++n;
        }
        const float period = 60.f / g.frequency, stride = speed / g.frequency;
        const float hindLag = fmodf((downAt[2] - downAt[0]) / period + 1.f, 1.f);
        std::printf("clip check %.2f m/s: stride %.2f m, duty %.2f/%.2f, hind-left lands %.2f after front-left, elbow min %.0f\n",
                    speed, stride, planted[0] / n, planted[2] / n, hindLag, elbowMin);
        if (speed < 2.f) {
            CHECK(stride > 1.15f && stride < 1.38f);
            CHECK(fabsf(planted[0] / n - .50f) < .05f && fabsf(planted[2] / n - .63f) < .05f);
            CHECK(fabsf(hindLag - .78f) < .06f);
            CHECK(elbowMin < 85.f);
            CHECK(hockMax > 138.f);    // the measured profile extends the hock at push-off (clip 148)
            // Whole-body motion of the walk clip: hip roll 14 deg, sway 3.2 cm, surge 7.1 cm.
            std::printf("  body motion: hip roll %.1f deg, sway %.1f cm, surge %.1f cm\n",
                        rollHi - rollLo, 100 * (swayHi - swayLo), 100 * (surgeHi - surgeLo));
            CHECK(rollHi - rollLo > 9.f && swayHi - swayLo > .02f && surgeHi - surgeLo > .04f);
        } else {
            CHECK(stride > 1.78f && stride < 2.05f);
        }
    }
}

struct PracticeWolfTest {
    static void verify() {
        setMap(MAP_LOBBY);
        PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        Player player;
        player.pos = gMapSpawns[0];
        bool seen[PracticeWolf::ModeCount] = {};
        bool ok = true;
        float farthest = 0;
        auto start = std::chrono::steady_clock::now();
        const int ticks = PHYS_HZ * 240;
        for (int i = 0; i < ticks; ++i) {
            wolf.tick(dt, player);
            seen[wolf.mode] = true;
            ok &= finite(wolf.gait);
            farthest = fmaxf(farthest, glm::length(glm::vec2(wolf.root.x - wolf.home.x,
                                                             wolf.root.z - wolf.home.z)));
        }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        int modes = 0;
        for (bool b : seen) modes += b;
        std::printf("wolf: %d modes, %.1f m from home, %.4f ms/tick\n", modes, farthest, ms / ticks);
        CHECK(ok);
        CHECK(modes >= 5);
        CHECK(farthest < 30.f);
        const glm::vec3& paw = wolf.gait.joints[QuadrupedGait::FrontLeft + 3];
        CHECK(fabsf(paw.y - terrainHeight(paw.x, paw.z)) < .4f);
    }
};

int main() {
    setenv("FPS_WOLF_SEED", "1", 0);    // repeatable animals (an outside seed wins)
    lookBack();
    const QuadrupedSpecies& s = wolfSpecies();
    CHECK(fabsf(QuadrupedGait::legPhase(.8f, .5f) - .3f) < 1e-5f);
    CHECK(QuadrupedGait::strideLength(3.f, .5f) > QuadrupedGait::strideLength(1.f, .5f));
    // Froude scaling: a twice-as-tall animal at sqrt(2)x speed takes 2x strides.
    CHECK(fabsf(QuadrupedGait::strideLength(2.f * sqrtf(2.f), 1.f)
                - 2.f * QuadrupedGait::strideLength(2.f, .5f)) < 1e-4f);

    const float speeds[] = {1.f, 3.f, 9.f};
    for (int k = 0; k < 3; ++k) {
        QuadrupedGait g;
        root = glm::vec3(0);
    g.reset(s, root, 0, flat);
        Run run = drive(g, speeds[k], 6.f, flat);
        float duty = .25f * (run.duty[0] + run.duty[1] + run.duty[2] + run.duty[3]);
        std::printf("%.0f m/s: %s duty %.2f slip %.5f bone %.5f diagonal %.2f\n", speeds[k],
                    s.gaits[run.gait].name, duty, run.slip, run.bone, run.diagonal);
        CHECK(run.ok);
        CHECK(run.gait == k);
        CHECK(fabsf(duty - s.gaits[k].duty) < .07f);
        CHECK(run.slip < 1e-4f);
        CHECK(run.bone < 2e-3f);
        if (k == 1) CHECK(run.diagonal > .4f);    // hind paws land 0.11 stride after their diagonal fore
        const float body = g.joints[QuadrupedGait::Chest].y;
        CHECK(body > .3f && body < .7f);
    }

    // Hysteresis: 4.3 m/s stays trot when accelerating, gallop when slowing.
    QuadrupedGait g;
    root = glm::vec3(0);
    g.reset(s, root, 0, flat);
    drive(g, 4.3f, 3.f, flat);
    CHECK(g.gait == 1);
    drive(g, 9.f, 3.f, flat);
    drive(g, 4.3f, 3.f, flat);
    CHECK(g.gait == 2);

    // Stopping settles the feet and freezes the cycle.
    drive(g, 0.f, 3.f, flat);
    CHECK(g.frequency == 0.f);
    for (const auto& f : g.feet) CHECK(f.planted);

    // Slope: paws stay on the ground plane when planted.
    root = glm::vec3(0);
    g.reset(s, root, 0, slope);
    Run up = drive(g, 1.5f, 4.f, slope);
    CHECK(up.ok);
    for (const auto& f : g.feet)
        if (f.planted) CHECK(fabsf(f.pos.y - slope(f.pos.x, f.pos.z) - .025f) < 1e-3f);

    referenceClips();
    // Clip-free procedural pounce and direct stand-to-lie.
    {
        QuadrupedGait jg;
        jg.reset(s, glm::vec3(0), 0, flat);
        float peakChest = 0, minPawAir = 999, boneErr = 0;
        for (int f = 1; f <= 60; ++f) {
            const float t = f / 60.f;
            GaitInput in;
            in.root = {t * 3.f, 0, 0};
            in.velocity = {3.f, 0, 0};
            in.jump = t;
            in.jumpHeight = .65f;
            jg.update(dt, in);
            CHECK(finite(jg));
            peakChest = fmaxf(peakChest, jg.joints[QuadrupedGait::Chest].y);
            if (f == 32) {
                for (int l = 0; l < 4; ++l) {
                    CHECK(!jg.feet[l].planted);
                    minPawAir = fminf(minPawAir, jg.feet[l].pos.y);
                }
            }
            for (int l = 0; l < 4; ++l) {
                const float* len = l < 2 ? s.frontLeg : s.hindLeg;
                const glm::vec3* p = jg.joints.data() + QuadrupedGait::FrontLeft + 4 * l;
                for (int k = 0; k < 3; ++k) boneErr = fmaxf(boneErr, fabsf(glm::length(p[k + 1] - p[k]) - len[k]));
            }
        }
        std::printf("dynamic pounce: peak chest %.2f m, apex min paw %.2f m, bone err %.5f m\n", peakChest, minPawAir, boneErr);
        CHECK(peakChest > .95f);
        CHECK(minPawAir > .35f);
        CHECK(boneErr < 2e-3f);

        QuadrupedGait lg;
        lg.reset(s, glm::vec3(0), 0, flat);
        float midChest = 0, midPelvis = 0;
        for (int f = 1; f <= 40; ++f) {
            GaitInput in;
            in.sit = in.lie = f / 40.f;
            lg.update(dt, in);
            if (f == 20) {
                midChest = lg.joints[QuadrupedGait::Chest].y;
                midPelvis = lg.joints[QuadrupedGait::Pelvis].y;
            }
        }
        std::printf("direct stand->lie mid: chest %.2f m, pelvis %.2f m\n", midChest, midPelvis);
        CHECK(midChest < midPelvis);    // sphinx fold: forequarters drop first

        // Clip-free 3D bite-strike reaches both low and high targets with exact bones.
        for (float aimY : {.35f, 1.05f}) {
            QuadrupedGait sg;
            sg.reset(s, glm::vec3(0), 0, flat);
            float bestDist = 999, sBoneErr = 0;
            const glm::vec3 aim(1.1f, aimY, 0.f);
            for (int f = 1; f <= 45; ++f) {
                GaitInput in;
                in.strike = f / 45.f;
                in.hasAim = true;
                in.aim = aim;
                sg.update(dt, in);
                CHECK(finite(sg));
                bestDist = fminf(bestDist, glm::length(sg.joints[QuadrupedGait::Muzzle] - aim));
                for (int l = 0; l < 4; ++l) {
                    const float* len = l < 2 ? s.frontLeg : s.hindLeg;
                    const glm::vec3* p = sg.joints.data() + QuadrupedGait::FrontLeft + 4 * l;
                    for (int k = 0; k < 3; ++k) sBoneErr = fmaxf(sBoneErr, fabsf(glm::length(p[k + 1] - p[k]) - len[k]));
                }
            }
            std::printf("dynamic strike (y=%.2f): closest muzzle %.2f m, bone err %.5f m\n", aimY, bestDist, sBoneErr);
            CHECK(bestDist < .25f);
            CHECK(sBoneErr < 2e-3f);
        }
    }
    PracticeWolfTest::verify();
    if (failures) std::fprintf(stderr, "%d failures\n", failures);
    return failures ? 1 : 0;
}
