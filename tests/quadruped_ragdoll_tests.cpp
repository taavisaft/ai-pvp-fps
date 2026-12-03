#include "practice_wolf.h"
#include "map.h"
#include "terrain.h"
#include <chrono>
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (0)

namespace {
using J = QuadrupedGait;
constexpr float dt = 1.f / PHYS_HZ;
float flat(float, float) { return 0.f; }

struct Rig {
    QuadrupedGait gait;
    QuadrupedBody body;
    glm::vec3 root{0};
    float sit = 0, lie = 0, hurt[4] = {}, heading = 0, yawRate = 0;
    bool watch = false;
    glm::vec3 gaze{0};
    Rig() {
        gait.reset(wolfSpecies(), root, 0, flat);
        body.reset(gait, flat, nullptr);
    }
    // Returns the largest body-to-pose distance over the run.
    float run(float speed, float seconds) {
        float worst = 0;
        for (float t = 0; t < seconds; t += dt) {
            heading += yawRate * dt;
            const glm::vec3 forward(cosf(glm::radians(heading)), 0, sinf(glm::radians(heading)));
            root += forward * speed * dt;
            GaitInput in;
            in.root = root;
            in.velocity = forward * speed;
            in.heading = heading;
            in.yawRate = yawRate;
            in.hasGaze = watch;
            in.gaze = gaze;
            in.sit = sit;
            in.lie = lie;
            for (int k = 0; k < 4; ++k) in.hurt[k] = hurt[k];
            gait.update(dt, in);
            body.step(dt, gait);
            if (t < 1.f) continue;    // force-limited motors need a moment to get up to speed
            for (int i = 0; i < J::Tail; ++i)    // tail is secondary motion
                worst = fmaxf(worst, glm::length(body.p[i] - gait.joints[i]));
        }
        return worst;
    }
    // Ease toward a rest pose for `seconds`; returns the mean body-to-pose distance at the end.
    float rest(float sitGoal, float lieGoal, float seconds) {
        for (float t = 0; t < seconds; t += dt) {
            lie += glm::clamp(lieGoal - lie, -dt / 2.17f, dt / 2.17f);
            sit += glm::clamp((lie > .02f ? 1.f : sitGoal) - sit, -dt / 1.57f, dt / 1.57f);
            run(0.f, dt);
        }
        float sum = 0;
        for (int i = 0; i < J::Tail; ++i) sum += glm::length(body.p[i] - gait.joints[i]);
        return sum / J::Tail;
    }
    float boneError() const {
        float worst = 0;
        for (int k = 0; k < body.boneCount; ++k) {
            const auto& l = body.links[k];
            float d = glm::length(body.p[l.b] - body.p[l.a]);
            worst = fmaxf(worst, fmaxf(l.min - d, d - l.max));
        }
        return worst;
    }
    bool finite() const {
        for (const glm::vec3& q : body.p)
            if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z)) return false;
        return true;
    }
};

float degrees(glm::vec3 spine) {    // pitch of a vector, degrees
    return glm::degrees(atan2f(spine.y, glm::length(glm::vec2(spine.x, spine.z))));
}

void shoot(PracticeWolf& wolf, glm::vec3 target) {
    static GameState state;
    state = GameState{};
    Bullet& shot = state.bullets[0];
    shot.active = true;
    shot.pos = shot.origin = target + glm::vec3(0, .3f, -3.f);
    shot.vel = glm::normalize(target - shot.origin) * 400.f;
    shot.lifetime = 1.f;
    shot.weaponId = WEP_KAR98;
    auto t = wolf.bulletTarget();
    updateBullets(state, dt, nullptr, nullptr, nullptr, nullptr, 0, &t);
}
}

struct PracticeWolfTest {
    // Side shove on a staggered wolf: returns whether it fell and how far it stepped.
    static bool shove(float speed, float treadmill, float& stepped) {
        setMap(MAP_LOBBY);
        static PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        wolf.treadmill = treadmill;
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -40);
        auto tick = [&] {
            if (treadmill <= 0) { wolf.mode = PracticeWolf::Watch; wolf.timer = 99; }    // no idle glances mid-shove
            wolf.tick(dt, far);
        };
        for (int i = 0; i < 120; ++i) tick();
        const glm::vec3 start = wolf.root;
        const float yaw = glm::radians(wolf.heading);
        const glm::vec3 side(-sinf(yaw), 0, cosf(yaw));
        wolf.body.stagger(.35f);
        for (int i = 0; i < J::FrontLeft; ++i) wolf.body.push(i, side * speed, dt);
        bool fell = false;
        for (int i = 0; i < PHYS_HZ * 3; ++i) {
            tick();
            fell |= wolf.body.state == QuadrupedBody::Fallen;
        }
        stepped = glm::length(glm::vec2(wolf.root.x - start.x, wolf.root.z - start.z));
        return fell;
    }

    // Wolf and deer alone in the lobby: the wolf must bite and kill within 3 minutes.
    static void huntCycle() {
        setMap(MAP_LOBBY);
        static PracticeWolf wolf;
        static PracticePrey deer;
        wolf.reset(gMapSpawns[0]);
        deer.reset(gMapSpawns[0]);
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -60);
        bool bit = false, killed = false, ok = true;
        float overlap = 0;
        int holdSteps = 0;
        auto start = std::chrono::steady_clock::now();
        int ticks = 0;
        for (; ticks < PHYS_HZ * 180 && !killed; ++ticks) {
            deer.tick(dt, wolf.position(), wolf.chasing());
            const float before = wolf.stepTime;
            wolf.tick(dt, far, &deer);
            holdSteps += wolf.mode == PracticeWolf::Hold && wolf.stepTime > before;
            bit |= wolf.bite >= 0;
            killed |= !deer.alive();
            for (const glm::vec3& q : deer.body.p) ok &= std::isfinite(q.x + q.y + q.z);
            // Bodies bump instead of passing through: no wolf particle inside the deer's trunk.
            const glm::vec3 a = deer.body.p[J::Pelvis], s = deer.body.p[J::Chest] - a;
            for (int k = 0; k < QuadrupedBody::N; ++k) {
                if (wolf.body.limp[k]) continue;
                float t = glm::clamp(glm::dot(wolf.body.p[k] - a, s) / glm::dot(s, s), 0.f, 1.f);
                overlap = fmaxf(overlap, .14f * deer.body.size * .8f + wolf.body.radius[k]
                                         - glm::length(wolf.body.p[k] - a - s * t));
            }
        }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::printf("hunt: bit %d killed %d after %.0f s, overlap %.3f m, %.4f ms/tick wolf+deer\n", bit, killed,
                    float(ticks) / PHYS_HZ, overlap, ms / ticks);
        CHECK(ok);
        CHECK(bit);
        CHECK(killed);
        CHECK(overlap < .03f);
        bool ate = false;    // then it feeds: the measured meal plays on the carcass
        for (int i = 0; i < PHYS_HZ * 12; ++i) {
            deer.tick(dt, wolf.position(), wolf.chasing());
            wolf.tick(dt, far, &deer);
            ate |= wolf.action == ActionProfile::Eat;
        }
        std::printf("hunt: after the kill the wolf %s\n", ate ? "eats" : "does not eat");
        CHECK(ate);
        CHECK(holdSteps == 0);    // the leash moves the plan while holding, not recovery steps
    }

    static void recovery() {
        float stepped;
        bool fell = shove(1.2f, 0, stepped);
        std::printf("1.2 m/s shove: fell %d, stepped %.2f m\n", fell, stepped);
        CHECK(!fell);
        CHECK(stepped > .1f);
        fell = shove(6.f, 0, stepped);
        std::printf("6 m/s shove: fell %d\n", fell);
        CHECK(fell);
        CHECK(!shove(0.f, 3.f, stepped));    // stagger while trotting
        CHECK(!shove(0.f, 8.f, stepped));    // stagger while galloping
        for (float v : {1.5f, 3.f, 8.f}) {
            const int n = steadySteps(v);
            std::printf("steady %.1f m/s: %d recovery steps\n", v, n);
            CHECK(n == 0);
        }
        const int n = chaseSteps();
        std::printf("chase with sharp turns: %d recovery steps\n", n);
        CHECK(n == 0);
    }

    // Steady running on the treadmill: gait sway alone must not trigger recovery steps.
    static int steadySteps(float treadmill) {
        setMap(MAP_LOBBY);
        static PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        wolf.treadmill = treadmill;
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -40);
        int steps = 0;
        for (int i = 0; i < PHYS_HZ * 8; ++i) {
            const float before = wolf.stepTime;
            wolf.tick(dt, far);
            steps += i > PHYS_HZ * 2 && wolf.stepTime > before;
        }
        return steps;
    }

    // Chase without prey: sprint up to 12.5 m/s, then cut sharply left and right.
    // Turning and speeding up are planned, so they must not trigger recovery steps.
    static int chaseSteps() {
        setMap(MAP_LOBBY);
        static PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -60);
        int steps = 0;
        for (int i = 0; i < PHYS_HZ * 8; ++i) {
            const float yaw = glm::radians(wolf.heading + (i / (PHYS_HZ * 2) % 2 ? 80.f : -80.f) * (i > PHYS_HZ * 3));
            wolf.mode = PracticeWolf::Chase;
            wolf.timer = 1;
            wolf.target = wolf.root + glm::vec3(cosf(yaw), 0, sinf(yaw)) * 20.f;
            const float before = wolf.stepTime;
            wolf.tick(dt, far);
            steps += wolf.stepTime > before;
        }
        return steps;
    }

    // Lie down in the lobby, then the player walks up: the wolf gets up and runs.
    static void rest() {
        setMap(MAP_LOBBY);
        static PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -60);
        for (int i = 0; i < 30; ++i) wolf.tick(dt, far);
        wolf.mode = PracticeWolf::Rest;
        wolf.lieDown = true;
        wolf.timer = 60;
        for (int i = 0; i < PHYS_HZ * 6; ++i) wolf.tick(dt, far);
        const float chestLying = wolf.body.p[J::Chest].y - wolf.root.y;
        const bool lying = wolf.lie > .99f && wolf.body.state == QuadrupedBody::Standing;
        Player near;
        near.pos = wolf.root + glm::vec3(2.f, 0, 0);
        const glm::vec3 start = wolf.root;
        for (int i = 0; i < PHYS_HZ * 3; ++i) wolf.tick(dt, near);
        const float fled = glm::length(glm::vec2(wolf.root.x - start.x, wolf.root.z - start.z));
        std::printf("rest: lying chest %.2f m, then fled %.1f m in 3 s\n", chestLying, fled);
        CHECK(lying);
        CHECK(chestLying < .3f);
        CHECK(wolf.sit < .01f && fled > 3.f);
        CHECK(wolf.body.state == QuadrupedBody::Standing);
    }

    // Shot through the body while lying: the measured death from the lying pose, then it
    // lies as it fell (low, not flopped up or standing).
    static void deathAtRest() {
        setMap(MAP_LOBBY);
        static PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -60);
        for (int i = 0; i < 30; ++i) wolf.tick(dt, far);
        wolf.mode = PracticeWolf::Rest;
        wolf.lieDown = true;
        wolf.timer = 60;
        for (int i = 0; i < PHYS_HZ * 6; ++i) wolf.tick(dt, far);
        wolf.hit(0, glm::vec3(0, 0, 1));
        const bool fromRest = wolf.restHit == 1;
        for (int i = 0; i < PHYS_HZ * 4; ++i) wolf.tick(dt, far);
        const float chest = wolf.body.p[J::Chest].y - terrainHeight(wolf.root.x, wolf.root.z);
        std::printf("death at rest: from the lying pose %d, dead %d, chest %.2f m\n", fromRest,
                    wolf.body.state == QuadrupedBody::Dead, chest);
        CHECK(fromRest);
        CHECK(wolf.body.state == QuadrupedBody::Dead);
        CHECK(chest < .3f);
    }

    // Threat: angry stance facing the player; step in close and it strikes, stays up, then flees.
    static void threat() {
        setMap(MAP_LOBBY);
        static PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -60);
        for (int i = 0; i < 60; ++i) wolf.tick(dt, far);
        wolf.mode = PracticeWolf::Threat;
        wolf.timer = 30;
        const float yaw = glm::radians(wolf.heading);
        Player near;
        near.pos = wolf.root + glm::vec3(cosf(yaw), 0, sinf(yaw)) * 6.f;
        for (int i = 0; i < PHYS_HZ; ++i) wolf.tick(dt, near);
        const float stance = wolf.angry, chestLow = wolf.body.p[J::Chest].y - wolf.root.y;
        near.pos = wolf.root + glm::vec3(cosf(yaw), 0, sinf(yaw)) * 2.5f;
        bool struck = false, fell = false;
        float top = 0;
        for (int i = 0; i < PHYS_HZ * 4; ++i) {
            wolf.tick(dt, near);
            struck |= wolf.action >= 0;
            fell |= wolf.body.state != QuadrupedBody::Standing;
            top = fmaxf(top, wolf.body.p[J::Muzzle].y - terrainHeight(wolf.root.x, wolf.root.z));
        }
        std::printf("threat: angry %.2f, chest %.2f m; struck %d (muzzle up to %.2f m), fell %d, then %s\n", stance, chestLow,
                    struck, top, fell, PracticeWolf::modeName(wolf.mode));
        CHECK(stance > .9f);
        CHECK(struck);
        CHECK(!fell);
        CHECK(wolf.mode == PracticeWolf::Flee);
    }

    static void bullets() {
        setMap(MAP_LOBBY);
        PracticeWolf wolf;
        wolf.reset(gMapSpawns[0]);
        Player far;
        far.pos = gMapSpawns[0] + glm::vec3(0, 0, -40);
        for (int i = 0; i < 30; ++i) wolf.tick(dt, far);
        const auto& p = wolf.body.p;
        shoot(wolf, (p[J::HindLeft + 1] + p[J::HindLeft + 2]) * .5f);
        CHECK(wolf.wounds == 1);
        CHECK(wolf.hurt[2] + wolf.hurt[3] > .5f);    // the struck hind leg limps
        CHECK(wolf.body.state != QuadrupedBody::Dead);
        for (int i = 0; i < 60; ++i) wolf.tick(dt, far);
        shoot(wolf, (p[J::Pelvis] + p[J::Chest]) * .5f + glm::vec3(0, .05f, 0));
        const bool collapsing = wolf.action == ActionProfile::DieLeft || wolf.action == ActionProfile::DieRight;
        for (int i = 0; i < PHYS_HZ * 2; ++i) wolf.tick(dt, far);    // the measured collapse, then the ragdoll
        std::printf("bullets: torso shot %s, then %s\n", collapsing ? "collapses" : "drops", wolf.body.state == QuadrupedBody::Dead ? "dead" : "alive");
        CHECK(collapsing);
        CHECK(wolf.body.state == QuadrupedBody::Dead);
        for (int i = 0; i < PHYS_HZ * 13; ++i) wolf.tick(dt, far);
        CHECK(wolf.body.state == QuadrupedBody::Standing);   // respawned
    }
};

int main() {
    setenv("FPS_WOLF_SEED", "1", 0);    // repeatable animals (an outside seed wins)
    {
        Rig rig;
        float worst = rig.run(3.f, 4.f);
        std::printf("trot tracking %.4f m, bone error %.5f m\n", worst, rig.boneError());
        CHECK(rig.finite());
        CHECK(worst < .12f);    // the trunk rocks and surges with the stride; the force-limited body trails it a little
        CHECK(rig.boneError() < .01f);
        CHECK(rig.body.state == QuadrupedBody::Standing);

        rig.body.push(J::Chest, {0, 0, 1.f}, dt);         // small shove: shrugs it off
        rig.run(0.f, 1.f);
        CHECK(rig.body.state == QuadrupedBody::Standing);
    }
    {
        // Gallop at the run clip's speed: the hips stay level (clip 1.6 deg roll) and the
        // shoulders roll about as the clip's (9.9 deg) instead of wobbling.
        Rig rig;
        rig.run(8.18f, 3.f);
        float hipLo = 99, hipHi = -99, shLo = 99, shHi = -99;
        for (int i = 0; i < PHYS_HZ * 2; ++i) {
            rig.run(8.18f, dt);
            const glm::vec3 hips = rig.body.p[J::HindRight] - rig.body.p[J::HindLeft];
            const glm::vec3 shoulders = rig.body.p[J::FrontRight] - rig.body.p[J::FrontLeft];
            const float hip = glm::degrees(atan2f(hips.y, hips.z)), sh = glm::degrees(atan2f(shoulders.y, shoulders.z));
            hipLo = fminf(hipLo, hip); hipHi = fmaxf(hipHi, hip);
            shLo = fminf(shLo, sh); shHi = fmaxf(shHi, sh);
        }
        std::printf("gallop roll: hips %.1f deg, shoulders %.1f deg\n", hipHi - hipLo, shHi - shLo);
        CHECK(rig.finite());
        CHECK(hipHi - hipLo < 5.f);
        CHECK(shHi - shLo < 14.f);
    }
    {
        Rig rig;
        rig.run(0.f, .5f);
        rig.body.stagger(.15f);                             // big hit from the side
        for (int i = 0; i < J::FrontLeft; ++i) rig.body.push(i, {0, .3f, 5.f}, dt);
        bool fell = false;
        for (int i = 0; i < PHYS_HZ * 2; ++i) {
            rig.run(0.f, dt);
            fell |= rig.body.state == QuadrupedBody::Fallen;
        }
        CHECK(fell);
        rig.run(0.f, 5.f);
        std::printf("after get-up: state %d strength %.2f chest %.2f m\n", rig.body.state,
                    rig.body.strength, rig.body.p[J::Chest].y);
        CHECK(rig.body.state == QuadrupedBody::Standing);
        CHECK(rig.body.p[J::Chest].y > .4f);
        CHECK(rig.finite());
    }
    {
        // Sit, lie down, and stand again: the active body follows the measured poses.
        Rig rig;
        rig.run(0.f, 1.f);
        const float sat = rig.rest(1, 0, 3.f), pelvisSat = rig.body.p[J::Pelvis].y, chestSat = rig.body.p[J::Chest].y;
        const float lay = rig.rest(1, 1, 4.f), chestLay = rig.body.p[J::Chest].y;
        const QuadrupedBody::State lyingState = rig.body.state;
        const float stood = rig.rest(0, 0, 5.f), chestStood = rig.body.p[J::Chest].y;
        std::printf("rest: sit err %.3f m (pelvis %.2f chest %.2f), lie err %.3f m (chest %.2f), stand err %.3f m (chest %.2f)\n",
                    sat, pelvisSat, chestSat, lay, chestLay, stood, chestStood);
        CHECK(rig.finite());
        CHECK(sat < .05f && pelvisSat < .25f && chestSat > .5f);
        CHECK(lay < .05f && chestLay < .3f);
        CHECK(lyingState == QuadrupedBody::Standing);
        CHECK(stood < .05f && chestStood > .5f);
        CHECK(rig.body.state == QuadrupedBody::Standing);
    }
    {
        // Starts dip the nose, braking sits back (wolf start and 180-turn clips).
        Rig rig;
        rig.run(0.f, 1.f);
        const float stand = degrees(rig.body.p[J::Chest] - rig.body.p[J::Pelvis]);
        float v = 0, startLow = 99, brakeHigh = -99;
        for (int i = 0; i < PHYS_HZ * 5; ++i) {
            const bool braking = i > PHYS_HZ * 3;
            v += glm::clamp((braking ? 0.f : 8.f) - v, -10.f * dt, 6.f * dt);
            rig.run(v, dt);
            const float pitch = degrees(rig.body.p[J::Chest] - rig.body.p[J::Pelvis]);
            if (i < PHYS_HZ * 1.3f) startLow = fminf(startLow, pitch);
            if (braking && i < PHYS_HZ * 4.5f) brakeHigh = fmaxf(brakeHigh, pitch);
        }
        std::printf("pitch: stand %.1f, starting %.1f, braking %.1f deg\n", stand, startLow, brakeHigh);
        CHECK(startLow < stand - 5.f);
        CHECK(brakeHigh > stand + 10.f);
    }
    {
        // Walking a tight left curve (WalkL clip: 104 deg/s, lean 10, spine bend 28 deg).
        Rig rig;
        rig.run(1.2f, 1.f);
        rig.yawRate = -103.6f;
        rig.run(1.2f, 1.5f);
        float roll = 0, bend = 0;
        const int n = PHYS_HZ * 2;
        for (int i = 0; i < n; ++i) {
            rig.run(1.2f, dt);
            const auto& p = rig.body.p;
            const glm::vec3 hips = p[J::HindRight] - p[J::HindLeft];
            roll += glm::degrees(atan2f(hips.y, glm::length(glm::vec2(hips.x, hips.z)))) / n;
            const glm::vec3 front = p[J::Chest] - p[J::SpineB], back = p[J::SpineA] - p[J::Pelvis];
            bend += glm::degrees(remainderf(atan2f(front.z, front.x) - atan2f(back.z, back.x), 6.2831853f)) / n;
        }
        std::printf("walk curve: roll %.1f deg, spine bend %.1f deg\n", roll, bend);
        CHECK(roll > 5.f && roll < 15.f);
        CHECK(bend < -18.f && bend > -38.f);
        CHECK(rig.body.state == QuadrupedBody::Standing);
    }
    {
        // Lying down, the wolf lifts its head and watches something off to its right.
        Rig rig;
        rig.run(0.f, .5f);
        rig.rest(1, 1, 5.f);
        const glm::vec3 still = rig.gait.joints[J::Muzzle] - rig.gait.joints[J::NeckBase];
        rig.watch = true;
        rig.gaze = rig.root + glm::vec3(.5f, .8f, 3.f);
        rig.rest(1, 1, 2.f);
        const glm::vec3 watching = rig.gait.joints[J::Muzzle] - rig.gait.joints[J::NeckBase];
        const float turned = glm::degrees(atan2f(watching.z, watching.x) - atan2f(still.z, still.x));
        std::printf("lying watch: head turned %.0f deg, muzzle %.2f -> %.2f m high\n", turned,
                    rig.gait.joints[J::NeckBase].y + still.y, rig.gait.joints[J::Muzzle].y);
        CHECK(turned > 30.f);
        CHECK(watching.y > still.y);
        CHECK(rig.body.state == QuadrupedBody::Standing);
    }
    {
        // Limp: the hurt front-left paw lands briefly and the chest lifts off it.
        Rig sound, lame;
        lame.hurt[0] = .7f;
        sound.run(1.4f, 2.f);
        lame.run(1.4f, 2.f);
        int planted[2][2] = {};
        float nod[2] = {99, -99};
        for (int i = 0; i < PHYS_HZ * 4; ++i) {
            sound.run(1.4f, dt);
            lame.run(1.4f, dt);
            planted[0][0] += sound.gait.feet[0].planted;
            planted[1][0] += lame.gait.feet[0].planted;
            planted[1][1] += lame.gait.feet[1].planted;
            const float y = lame.body.p[J::Chest].y;
            nod[0] = fminf(nod[0], y);
            nod[1] = fmaxf(nod[1], y);
        }
        std::printf("limp: hurt paw planted %.2f (sound %.2f, other front %.2f), chest range %.3f m\n",
                    planted[1][0] / (PHYS_HZ * 4.f), planted[0][0] / (PHYS_HZ * 4.f), planted[1][1] / (PHYS_HZ * 4.f),
                    nod[1] - nod[0]);
        CHECK(lame.finite());
        CHECK(lame.body.state == QuadrupedBody::Standing);
        CHECK(planted[1][0] < planted[1][1] * .85f);
        lame.hurt[0] = 1.f;    // badly hurt: held up while standing
        lame.run(0.f, 3.f);
        const float held = lame.body.p[J::FrontLeft + 3].y;
        std::printf("limp: hurt paw held %.3f m up while standing\n", held);
        CHECK(held > .06f);
        CHECK(lame.body.state == QuadrupedBody::Standing);
    }
    {
        Rig rig;
        rig.body.kill();
        rig.run(0.f, 3.f);
        float lowest = 1e9f;
        for (int i = 0; i < QuadrupedBody::N; ++i)
            lowest = fminf(lowest, rig.body.p[i].y - rig.body.radius[i]);
        std::printf("corpse: chest %.2f m, lowest %.4f m\n", rig.body.p[J::Chest].y, lowest);
        CHECK(rig.finite());
        CHECK(rig.body.p[J::Chest].y < .3f);
        CHECK(lowest > -1e-3f);
    }
    {
        Rig rig;
        auto start = std::chrono::steady_clock::now();
        const int ticks = 6000;
        for (int i = 0; i < ticks; ++i) rig.body.step(dt, rig.gait);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::printf("body step %.4f ms\n", ms / ticks);
    }
    PracticeWolfTest::bullets();
    PracticeWolfTest::rest();
    PracticeWolfTest::deathAtRest();
    PracticeWolfTest::threat();
    PracticeWolfTest::recovery();
    PracticeWolfTest::huntCycle();
    if (failures) std::fprintf(stderr, "%d failures\n", failures);
    return failures ? 1 : 0;
}
