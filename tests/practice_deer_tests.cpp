#include "practice_deer.h"
#include "map.h"
#include "tree_scatter.h"
#include <chrono>
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (0)

struct PracticeDeerTest {
    static constexpr float dt = 1.f / PHYS_HZ;

    static void shoot(PracticeDeer& deer, bool blocked) {
        static GameState state;
        state = GameState{};
        glm::vec3 target = glm::mix(deer.joints[deer.Pelvis], deer.joints[deer.Chest], .5f);
        glm::vec3 origin = target + glm::vec3(0, .45f, -3.f);
        Box blocker{target + glm::vec3(0, .225f, -1.5f), {.4f, .4f, .08f}};
        const Box* realBoxes = gMapBoxes;
        int realCount = gMapBoxCount;
        if (blocked) {
            gMapBoxes = &blocker;
            gMapBoxCount = 1;
        }
        Bullet& shot = state.bullets[0];
        shot = { };
        shot.active = true;
        shot.pos = shot.origin = origin;
        shot.vel = glm::normalize(target - origin) * 400.f;
        shot.lifetime = 1.f;
        shot.ownerID = 0;
        shot.weaponId = WEP_KAR98;
        Impact impact{};
        int count = 0;
        auto targetCallbacks = deer.bulletTarget();
        updateBullets(state, dt, nullptr, nullptr, &impact, &count, 1, &targetCallbacks);
        gMapBoxes = realBoxes;
        gMapBoxCount = realCount;

        CHECK(!shot.active);
        CHECK(deer.dead == !blocked);
        CHECK(count == (blocked ? 1 : 0));
        CHECK(state.players[0].hits == (blocked ? 0 : 1));
    }

    static void verify() {
        setMap(MAP_LOBBY);
        PracticeDeer deer;
        deer.reset(gMapSpawns[0]);
        CHECK(glm::distance(glm::vec2(deer.root.x, deer.root.z),
                            glm::vec2(gMapSpawns[0].x, gMapSpawns[0].z)) < 11.f);
        const auto& muzzle = deer.joints[deer.Muzzle];
        CHECK(muzzle.y - terrainHeight(muzzle.x, muzzle.z) < .13f);
        shoot(deer, true);

        Player hunter;
        hunter.pos = gMapSpawns[0];
        auto setHunter = [&](float x, float z) {
            hunter.pos = {x, terrainHeight(x, z), z};
        };
        auto spacing = [&] {
            return hypotf(hunter.pos.x - deer.root.x, hunter.pos.z - deer.root.z);
        };
        auto step = [&](int ticks) {
            for (int i = 0; i < ticks; ++i) deer.tick(dt, hunter);
        };

        const glm::vec3 escape = glm::normalize(glm::vec3(-1, 0, -1));
        step(2 * PHYS_HZ);
        CHECK(spacing() >= 5.95f && spacing() <= 8.f);
        setHunter(deer.root.x + 1.f, deer.root.z);
        step(5 * PHYS_HZ);
        CHECK(spacing() >= 4.95f && spacing() <= 5.2f);

        deer.reset(gMapSpawns[0]);
        float jumpHeight = 0;
        bool walked = false, ran = false;
        for (int i = 0; i < 8 * PHYS_HZ; ++i) {
            float travel = i * dt * 4.8f;
            setHunter(gMapSpawns[0].x + escape.x * travel, gMapSpawns[0].z + escape.z * travel);
            hunter.velY = i >= 150 && i < 163 ? 2.5f : 0.f;
            glm::vec3 before = deer.root;
            step(1);
            float speed = hypotf(deer.root.x - before.x, deer.root.z - before.z) / dt;
            walked |= speed > .8f && speed < 1.2f;
            ran |= speed > 3.5f;
            CHECK(spacing() > 5.9f);
            jumpHeight = fmaxf(jumpHeight, deer.root.y - terrainHeight(deer.root.x, deer.root.z));
        }
        CHECK(walked && ran);
        CHECK(jumpHeight > .4f && jumpHeight < .8f);
        step(4 * PHYS_HZ);
        CHECK(spacing() >= 5.95f && spacing() <= 8.05f);

        // Walk through the real fence opening east of the lobby spawn.
        deer.reset(gMapSpawns[0]);
        for (int i = 0; i < 8 * PHYS_HZ; ++i) {
            setHunter(i * dt * 3.f, 136.f);
            step(1);
            if (fabsf(deer.root.x - 4.f) < .65f)
                CHECK(deer.root.z > 132.5f && deer.root.z < 139.5f);
        }
        step(5 * PHYS_HZ);
        CHECK(deer.root.x > 14.f && spacing() <= 7.f);

        // Exercise the handoff at rest, near takeoff, and at the jump apex.
        for (int hitTick : {0, 81, 110}) {
            deer.reset(gMapSpawns[0]);
            setHunter(deer.root.x - 35.f, deer.root.z);
            for (int i = 0; i < hitTick; ++i) {
                hunter.velY = i >= 91 ? 2.5f : 0.f;
                step(1);
            }
            CHECK(hitTick != 81 || (deer.speed > 3.5f && !deer.airborne));
            CHECK(hitTick != 110 || deer.airborne);
            auto live = deer.joints;
            shoot(deer, false);
            CHECK(deer.joints == live);
            auto start = std::chrono::steady_clock::now();
            int frames = 0;
            for (; frames < PHYS_HZ * 6 && !deer.settled; ++frames) {
                step(1);
                for (const auto& point : deer.joints) {
                    CHECK(std::isfinite(point.x + point.y + point.z));
                    CHECK(point.y > terrainHeight(point.x, point.z) - .02f);
                }
            }
            float maxError = 0.f;
            for (int k = 0; k < deer.BoneCount; ++k) {
                const auto& link = deer.links[k];
                float distance = glm::distance(deer.joints[link.a], deer.joints[link.b]);
                maxError = fmaxf(maxError, fabsf(distance - link.min));
            }
            CHECK(maxError < .04f);
            CHECK(deer.settled);
            CHECK(deer.joints[deer.Chest].y - terrainHeight(deer.joints[deer.Chest].x, deer.joints[deer.Chest].z) < .42f);
            double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            printf("Collapse at tick %d: settled in %.2f s, %.3f ms/tick, %.3f m max bone error\n",
                   hitTick, frames * dt, milliseconds / frames, maxError);
            for (; frames < PHYS_HZ * 12 + 2; ++frames) step(1);
            CHECK(!deer.dead);
        }

        // Lead it uphill on the east face of the shooting range's ballistics hill.
        deer.resetAt({-5.f, 0, 0}, 180.f);
        for (int i = 0; i < 8 * PHYS_HZ; ++i) {
            setHunter(-i * dt * 3.25f, 0.f);
            step(1);
        }
        step(4 * PHYS_HZ);
        CHECK(spacing() >= 5.95f && spacing() <= 6.5f);
        const glm::vec3 hillside = deer.root;
        float grade = (terrainHeight(hillside.x - .3f, hillside.z)
                      - terrainHeight(hillside.x + .3f, hillside.z)) / .6f;
        CHECK(grade > .45f);
        for (int hip : {deer.FrontLeft, deer.FrontRight, deer.HindLeft, deer.HindRight}) {
            const auto& hoof = deer.joints[hip + 3];
            float clearance = hoof.y - terrainHeight(hoof.x, hoof.z);
            CHECK(clearance >= 0.f && clearance < .10f);
        }
        const float torsoBefore = (deer.joints[deer.Chest].x + deer.joints[deer.Pelvis].x) * .5f;
        shoot(deer, false);
        step(4 * PHYS_HZ);
        const float downhill = (deer.joints[deer.Chest].x + deer.joints[deer.Pelvis].x) * .5f - torsoBefore;
        CHECK(downhill > .10f);
        for (const auto& point : deer.joints)
            CHECK(point.y > terrainHeight(point.x, point.z) - .02f);
        step(8 * PHYS_HZ + 1);
        CHECK(!deer.dead && glm::distance(deer.root, hillside) < .1f);
        printf("Hill test: %.2f grade, %.2f m standoff, %.2f m downhill travel\n", grade, spacing(), downhill);

        deer.reset(gMapSpawns[0]);
        auto torso = glm::mix(deer.joints[deer.Pelvis], deer.joints[deer.Chest], .5f);
        const Box wall{torso + glm::vec3(0, 0, .28f), {2.f, 1.f, .08f}};
        const Box* realBoxes = gMapBoxes;
        const int realCount = gMapBoxCount;
        shoot(deer, false);
        gMapBoxes = &wall;
        gMapBoxCount = 1;
        const float nearSide = wall.center.z - wall.half.z;
        for (int i = 0; i < 3 * PHYS_HZ; ++i) {
            step(1);
            CHECK(deer.joints[deer.Chest].z + deer.radii[deer.Chest] <= nearSide + .003f);
            CHECK(deer.joints[deer.Pelvis].z + deer.radii[deer.Pelvis] <= nearSide + .003f);
        }
        gMapBoxes = realBoxes;
        gMapBoxCount = realCount;
    }
};

int main() {
    PracticeDeerTest::verify();
    return failures ? 1 : 0;
}
