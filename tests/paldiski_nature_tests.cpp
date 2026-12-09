#include "map.h"
#include "tree_scatter.h"
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (0)

// Paldiski is an empty flat 100 x 100 m area.
int main() {
    setMap(MAP_PALDISKI);
    CHECK(gArenaHalf == 50.0f);
    CHECK(gTerrainMode == TERRAIN_OFF);
    CHECK(gMapBoxCount == 0 && gTownBoxCount == 0);
    CHECK(gKhrushBoxCount == 0 && gNatureFenceCount == 0 && gNatureLogCount == 0);
    CHECK(gTrees.empty() && gTreeCols.empty());
    for (float x = -60; x <= 60; x += 7.5f) for (float z = -60; z <= 60; z += 7.5f)
        CHECK(terrainHeight(x, z) == 0.0f);
    CHECK(gMapSpawnCount == 16);
    for (int i = 0; i < gMapSpawnCount; ++i) {
        const auto& p = gMapSpawns[i];
        CHECK(fabsf(p.x) < gArenaHalf - 5 && fabsf(p.z) < gArenaHalf - 5);
        for (int j = 0; j < i; ++j)
            CHECK(glm::length(glm::vec2(p.x - gMapSpawns[j].x, p.z - gMapSpawns[j].z)) >= 25.0f);
    }
    // Stays empty after a lobby round trip.
    setMap(MAP_LOBBY);
    CHECK(gMapBoxCount > 0);
    setMap(MAP_PALDISKI);
    CHECK(gMapBoxCount == 0 && gTrees.empty());
    return failures ? 1 : 0;
}
