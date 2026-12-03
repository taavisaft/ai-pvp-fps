#include "physics.h"
#include "map.h"
#include "tree_collision.h"
#include "training_woodland.h"
#include <cstdio>
#include <cmath>
#include <chrono>
#include <cstring>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (0)

static void setup() {
    gTerrainMode = TERRAIN_OFF;
    gMapBoxCount = 0;
    gTrees = {{0, 0, 0, 10, 0, 1}};
    gTreeTrunkMaxRadius = 0.2f;
    gTreeColGrid.init(100, 20, 0, 10);
    gTreeColGrid.insert(0, 0, 0);
}

static void protectedTarget() {
    setup();
    GameState gs{};
    gs.usedMask = 3;
    gs.players[1].pos = {2, 0, 0};
    CHECK(spawnBullet(gs, {-2, 1, 0}, {1, 0, 0}, 0));
    Impact impact{};
    int count = 0;
    updateBullets(gs, 1.0f / 60, nullptr, nullptr, &impact, &count, 1);
    CHECK(!gs.bullets[0].active);
    CHECK(gs.players[1].hp == 100);
    CHECK(count == 1);
    CHECK(impact.pos.x < 0 && impact.pos.x > -0.21f);
    CHECK(impact.normal.x < -0.8f);
}

static bool rewindTarget(const void*, int, float, glm::vec3& pos, bool&, float&,
                         float&, float&, bool&, uint8_t&, bool& alive) {
    pos = {2, 0, 0}; alive = true; return true;
}

static void geometry() {
    setup();
    float t = -1;
    glm::vec3 n;
    const TreeInstance tree = gTrees[0];
    CHECK(segmentTreeTrunk(tree, {-100, 1, 0}, {100, 1, 0}, t, n));
    CHECK(t > 0.498f && t < 0.5f);
    CHECK(!segmentTreeTrunk(tree, {-1, 1, 0.18f}, {1, 1, 0.18f}, t, n));
    CHECK(!segmentTreeTrunk(tree, {-1, 8, 0.06f}, {1, 8, 0.06f}, t, n));
    CHECK(!segmentTreeTrunk(tree, {-1, 8.61f, 0}, {1, 8.61f, 0}, t, n));
    CHECK(!segmentTreeTrunk(tree, {-1, -0.01f, 0}, {1, -0.01f, 0}, t, n));
    CHECK(segmentTreeTrunk(tree, {0, 10, 0}, {0, 8, 0}, t, n));
    CHECK(fabsf(t - 0.7f) < 1e-5f && n.y > 0.99f);
    CHECK(segmentTreeTrunk(tree, {0, -1, 0}, {0, 1, 0}, t, n));
    CHECK(fabsf(t - 0.5f) < 1e-5f && n.y < -0.99f);
    CHECK(segmentTreeTrunk(tree, {0, 1, 0}, {1, 1, 0}, t, n) && t == 0);
    CHECK(segmentTreeTrunk(tree, {0, 1, 0}, {0, 1, 0}, t, n) && t == 0);
    CHECK(!segmentTreeTrunk(tree, {1, 1, 0}, {1, 1, 0}, t, n));
    // Probe both sides of every rendered face, after translation/scale/yaw.
    for (float yaw : {0.0f, 0.37f, 1.4f}) {
        TreeInstance rotated{51, 3, -29, 4, yaw, 1};
        auto world = [&](glm::vec3 p) {
            return glm::vec3(rotated.x, rotated.y, rotated.z) + rotated.scale *
                glm::vec3(cosf(yaw)*p.x-sinf(yaw)*p.z, p.y, sinf(yaw)*p.x+cosf(yaw)*p.z);
        };
        const float radius = (TREE_TRUNK_BASE + TREE_TRUNK_TOP) * 0.5f;
        for (int face = 0; face < TREE_TRUNK_SIDES; ++face) {
            float angle = (face + 0.5f) * 6.2831853f / TREE_TRUNK_SIDES;
            glm::vec3 outward(cosf(angle), 0, sinf(angle));
            glm::vec3 tangent(-outward.z, 0, outward.x);
            glm::vec3 center(0, TREE_TRUNK_HEIGHT * 0.5f, 0);
            for (float offset : {-0.0002f, 0.0002f}) {
                glm::vec3 q = center + outward * (radius * cosf(3.14159265f/6) + offset);
                bool hit = segmentTreeTrunk(rotated, world(q-tangent*0.001f),
                                             world(q+tangent*0.001f), t, n);
                CHECK(hit == (offset < 0));
            }
        }
    }
}

static void nearestAndRewind() {
    setup();
    // Insert farther tree first; sweep spans several cells, including a boundary.
    gTrees = {{10.05f, 0, 0, 10, 0, 1}, {0, 0, 0, 10, 0, 1}};
    gTreeColGrid.init(100, 20, 0, 10);
    for (int i = 0; i < 2; ++i) gTreeColGrid.insert(gTrees[i].x, gTrees[i].z, i);
    float t;
    glm::vec3 n;
    CHECK(sweepTreeTrunks({-30, 1, 0}, {30, 1, 0}, t, n));
    CHECK(t < 0.5f && t > 0.49f);
    CHECK(sweepTreeTrunks({9.9f, 1, -1}, {9.9f, 1, 1}, t, n));
    CHECK(!sweepTreeTrunks({-30, 1, 1}, {30, 1, 1}, t, n));
    setup();
    for (int scenario = 0; scenario < 4; ++scenario) {
        GameState gs{};
        gs.usedMask = 3;
        gs.players[1].pos = scenario == 0 ? glm::vec3(20, 0, 0) :
                           scenario == 1 ? glm::vec3(-1, 0, 0) : glm::vec3(2, 0, 0);
        gMapBoxCount = scenario == 2 ? 1 : 0;
        static const Box cover{{-1, 1, 0}, {.1f, 1, 1}};
        if (gMapBoxCount) gMapBoxes = &cover;
        // A gap through foliage, outside the thin trunk, still allows player hits.
        float z = scenario == 3 ? 0.3f : 0;
        if (scenario == 3) gs.players[1].pos.z = z;
        CHECK(spawnBullet(gs, {-2, 1, z}, {1, 0, 0}, 0));
        Impact impact{};
        int count = 0;
        updateBullets(gs, 1.0f/60, scenario == 0 ? rewindTarget : nullptr,
                      nullptr, &impact, &count, 1);
        CHECK(!gs.bullets[0].active);
        if (scenario == 1 || scenario == 3) {
            CHECK(gs.players[1].hp < 100 && count == 0);
        } else {
            CHECK(gs.players[1].hp == 100 && count == 1);
            CHECK(scenario == 0 ? impact.pos.x > -0.21f : impact.pos.x < -1);
        }
    }
}

static void naturePreview() {
    setMap(MAP_LOBBY);
    int found[TRAINING_TREE_TYPES]{};
    for(const auto& tree:gTrees) {
        if(!naturePreviewArea(tree.x,tree.z)) continue;
        int type=naturePreviewTreeType(tree.x,tree.z);
        CHECK(type>=0 && type<TRAINING_TREE_TYPES);
        if(type<0) continue;
        ++found[type];
        CHECK(trainingTreeType(tree.x,tree.z)==type);
        CHECK(tree.scale==NATURE_TREE_HEIGHT);
        CHECK(fabsf(tree.y-(terrainHeight(tree.x,tree.z)-.15f))<.001f);
        float fraction; glm::vec3 normal;
        CHECK(sweepTreeTrunks({tree.x-1,tree.y+1,tree.z},
                             {tree.x+1,tree.y+1,tree.z},fraction,normal));
        Player p{}; p.pos={tree.x-1,terrainHeight(tree.x-1,tree.z),tree.z};
        InputState in{}; in.w=true; in.yaw=0;
        for(int frame=0;frame<60;++frame) movePlayer(p,in,1.0f/60);
        CHECK(p.pos.x<tree.x);
    }
    for(int type=0;type<TRAINING_TREE_TYPES;++type) CHECK(found[type]==(type>=8 ? 1 : 0));
    const auto& rail=gNatureLogs[1];
    glm::vec3 direction=glm::normalize(glm::cross(rail.axis,glm::vec3(0,1,0)));
    GameState gs{}; gs.usedMask=1;
    CHECK(spawnBullet(gs,rail.center-direction,direction,0));
    Impact impact{}; int impacts=0;
    updateBullets(gs,1.0f/60,nullptr,nullptr,&impact,&impacts,1);
    CHECK(!gs.bullets[0].active && impacts==1);
    CHECK(glm::length(impact.pos-rail.center)<.09f);
    CHECK(glm::dot(impact.normal,direction)<-.9f);
    CHECK(naturePreviewBareGround(18,100)==0);
    for(float x:{32.0f,46.0f,60.0f}) CHECK(naturePreviewBareGround(x,100)==1);
}

static void benchmark() {
    setMap(MAP_PALDISKI);
    // Use the densest occupied spatial bucket in the actual deterministic map.
    const std::vector<int>* dense = nullptr;
    for (const auto& bucket : gTreeColGrid.buckets)
        if (!dense || bucket.size() > dense->size()) dense = &bucket;
    CHECK(dense && !dense->empty());
    glm::vec3 starts[MAX_BULLETS], ends[MAX_BULLETS];
    float expected[MAX_BULLETS];
    for (int i = 0; i < MAX_BULLETS; ++i) {
        const auto& tree = gTrees[(*dense)[i % dense->size()]];
        float angle = i * 2.39996323f;
        glm::vec3 direction(cosf(angle), 0, sinf(angle));
        glm::vec3 center(tree.x, tree.y + 1, tree.z + (i % 2 ? 0.5f : 0));
        starts[i] = center - direction * 3.5f;
        ends[i] = center + direction * 3.5f;
        // Independent brute-force traversal validates broadphase completeness.
        expected[i] = 2;
        for (const auto& candidate : gTrees) {
            float t; glm::vec3 n;
            if (segmentTreeTrunk(candidate, starts[i], ends[i], t, n))
                expected[i] = fminf(expected[i], t);
        }
        float t = 2; glm::vec3 n;
        sweepTreeTrunks(starts[i], ends[i], t, n);
        CHECK(fabsf(t - expected[i]) < 1e-6f);
    }
    int hits = 0;
    constexpr int rounds = 1000;
    auto start = std::chrono::steady_clock::now();
    for (int r = 0; r < rounds; ++r)
        for (int i = 0; i < MAX_BULLETS; ++i) {
            float t; glm::vec3 n;
            hits += sweepTreeTrunks(starts[i], ends[i], t, n);
        }
    double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now()-start).count();
    std::printf("trees=%zu densest_bucket=%zu queries=%d hits=%d us/query=%.3f ms/256=%.3f\n",
                gTrees.size(), dense->size(), rounds*MAX_BULLETS, hits,
                us/(rounds*MAX_BULLETS), us/rounds/1000);
}

#include "prop_scatter.h"

static void propsAndFence() {
    setMap(MAP_LOBBY);
    // 1) Player cannot walk through showcase stump (12,136) or boulder (16,131).
    auto walkInto = [](float cx, float cz, float minClear) {
        Player p{};
        p.pos = {cx - 2.0f, terrainHeight(cx - 2.0f, cz), cz};
        InputState in{};
        in.w = true; in.yaw = 0.0f;  // +X
        for (int k = 0; k < 60; ++k) movePlayer(p, in, 1.0f / 60.0f);
        float d = hypotf(p.pos.x - cx, p.pos.z - cz);
        CHECK(d >= minClear - 0.02f);
    };
    walkInto(12.0f, 136.0f, 0.52f + 0.4f);
    walkInto(16.0f, 131.0f, 0.88f * 1.15f + 0.4f);

    // 2) Bullets hit showcase stump and boulder.
    float t; glm::vec3 n;
    float sy = terrainHeight(12.0f, 136.0f) + 0.5f;
    CHECK(sweepProps({10.0f, sy, 136.0f}, {14.0f, sy, 136.0f}, t, n));
    float ry = terrainHeight(16.0f, 131.0f) + 0.4f;
    CHECK(sweepProps({13.0f, ry, 131.0f}, {19.0f, ry, 131.0f}, t, n));

    // 3) Sliding diagonally along the south fence (z=92) never snags on seams/posts.
    Player p{};
    p.pos = {20.0f, terrainHeight(20.0f, 91.3f), 91.3f};
    InputState in{};
    in.w = true; in.yaw = 20.0f;  // +X pushed into +Z fence wall
    for (int k = 0; k < 180; ++k) movePlayer(p, in, 1.0f / 60.0f);
    CHECK(p.pos.x > 30.0f);
    CHECK(p.pos.z <= 92.0f - 0.11f - 0.4f + 0.02f);
}

int main(int argc, char** argv) {
    protectedTarget(); geometry(); nearestAndRewind(); naturePreview(); propsAndFence();
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) benchmark();
    return failures ? 1 : 0;
}

