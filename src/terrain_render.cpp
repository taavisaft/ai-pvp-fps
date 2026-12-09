#include "terrain_render.h"
#include "perf.h"
#include "map.h"   // PALDISKI_HALF + terrainHeight
#include <new>

constexpr float TerrainChunks::LOD_STEP[];
constexpr float TerrainChunks::LOD_DIST[];

bool TerrainChunks::init() {
    chunks.reset(new(std::nothrow) Chunk[CHUNKS][CHUNKS]);
    return bool(chunks);
}

static float roadStep(float x0,float z0,float step) {
    if(gMapId!=MAP_LOBBY) return step;
    if(x0<260 && x0+TerrainChunks::CHUNK_SIZE>-72 &&
       z0<-58 && z0+TerrainChunks::CHUNK_SIZE>-106) return fminf(step,2.0f);
    for(int i=0;i<=4;++i) {
        float x=trainingRoadX(z0+i*TerrainChunks::CHUNK_SIZE*.25f);
        if(x>x0-16 && x<x0+TerrainChunks::CHUNK_SIZE+16) return fminf(step,2.0f);
    }
    return step;
}

static float lod0Step(float x0, float z0) {
    if(gMapId!=MAP_LOBBY) return TerrainChunks::LOD_STEP[0];
    const float half=TerrainChunks::CHUNK_SIZE*.5f;
    if(fabsf(x0+half)<=half && fabsf(z0+half)<=half) return .5f;
    if(fabsf(x0+half)<260 && fabsf(z0+half-128)<260) return 1.0f;
    return 4.0f;
}

// Vista height: the real terrain, dipped near the play boundary so the slab's
// coarse edge tucks underneath the fine chunks' skirts instead of poking through.
static float vistaElev(float x, float z) {
    float h = terrainHeight(x, z);
    float edge = gArenaHalf;
    float bx = fabsf(fabsf(x) - edge);
    float bz = fabsf(fabsf(z) - edge);
    float nearEdge = 1.0f - terrClamp01(fminf(bx, bz) / 96.0f);
    return h - 4.0f * nearEdge;
}

void TerrainChunks::draw(const Frustum& fr, const glm::vec3& eye, bool withVista, int finestLod) {
    const bool lobby = gMapId == MAP_LOBBY;
    const bool wolf  = gMapId == MAP_WOLF;
    const int side = lobby ? CHUNKS : int(2 * gArenaHalf / CHUNK_SIZE);
    const float half = side * CHUNK_SIZE * .5f;
    static_assert(CHUNKS * CHUNK_SIZE * .5f >= LOBBY_HALF);
    int builds = 0;   // expensive-build budget this call (hitch control)
    const int budget = (lobby || wolf) && maxBuildsPerFrame<1 ? 1 : maxBuildsPerFrame;

    for (int cz = 0; cz < side; cz++)
    for (int cx = 0; cx < side; cx++) {
        Chunk& c = chunks[cx][cz];
        float x0 = -half + cx * CHUNK_SIZE;
        float z0 = -half + cz * CHUNK_SIZE;
        glm::vec3 center(x0 + CHUNK_SIZE * 0.5f, 0.0f, z0 + CHUNK_SIZE * 0.5f);

        if (c.boundsKnown) {
            glm::vec3 bc(center.x, (c.minY + c.maxY) * 0.5f, center.z);
            glm::vec3 bh(CHUNK_SIZE * 0.5f, (c.maxY - c.minY) * 0.5f + ((lobby || wolf) ? 20.0f : 4.0f),
                         CHUNK_SIZE * 0.5f);
            if (!fr.aabbVisible(bc, bh)) continue;
        } else if (lobby) {
            // Conservative lobby elevation range, including the coarse skirts.
            center.y = 188.0f;
            if (!fr.aabbVisible(center, {CHUNK_SIZE*.5f, 212.0f, CHUNK_SIZE*.5f})) continue;
        } else if (wolf) {
            center.y = 600.0f;
            if (!fr.aabbVisible(center, {CHUNK_SIZE*.5f, 700.0f, CHUNK_SIZE*.5f})) continue;
        }

        float dx = center.x - eye.x, dz = center.z - eye.z;
        float dist = sqrtf(dx * dx + dz * dz);
        int want = LODS - 1;
        for (int l = 0; l < LODS; l++)
            if (dist < LOD_DIST[l]) { want = l; break; }
        if (want < finestLod) want = finestLod;

        // The coarse tier is cheap enough to build inline whenever it's missing —
        // it doubles as the instant fallback while finer tiers wait their turn.
        if (!c.built[LODS - 1]) {
            ScopedBuildTimer timer(BUILD_TERRAIN);
            float mn, mx;
            float step=LOD_STEP[LODS-1];
            if(!lobby || dist<LOD_DIST[LODS-2]) step=roadStep(x0,z0,step);
            gWolfCoarse = 1;
            createTerrainPatch(c.lod[LODS - 1], x0, z0, CHUNK_SIZE, CHUNK_SIZE, step,
                               1.5f + step * 0.5f, terrainHeight, &mn, &mx);
            gWolfCoarse = 0;
            c.built[LODS - 1] = true;
            if (!c.boundsKnown) { c.minY = mn; c.maxY = mx; c.boundsKnown = true; }
        }
        // Fine tiers: at most N expensive builds per frame; draw the best built
        // tier meanwhile (a one-frame-late LOD upgrade is invisible, a hitch isn't).
        if (want < LODS - 1 && !c.built[want] && builds < budget) {
            ScopedBuildTimer timer(BUILD_TERRAIN);
            float step = want == 0 ? lod0Step(x0, z0) : LOD_STEP[want];
            step=roadStep(x0,z0,step);
            createTerrainPatch(c.lod[want], x0, z0, CHUNK_SIZE, CHUNK_SIZE, step,
                               1.5f + step * 0.5f, terrainHeight);
            c.built[want] = true;
            builds++;
        }
        int use = want;
        while (use < LODS && !c.built[use]) use++;
        c.lod[use].draw();
    }

    if (withVista) {
        if (!vistaBuilt) {
            // Four slabs surrounding the play area — the vista NEVER overlaps the
            // fine chunks, so there is nothing to z-fight at long range.
            const float V = wolf ? WOLF_VISTA_HALF : VISTA_HALF;
            const float P = gArenaHalf;
            const float S = wolf ? 32.0f : VISTA_STEP;   // divides both slab spans: no seam gaps
            const float skirt = wolf ? 45.0f : 0.0f;
            gWolfCoarse = 1;
            createTerrainPatch(vistaSlab[0], -V, -V, V - P, 2 * V, S, skirt, vistaElev); // west
            createTerrainPatch(vistaSlab[1],  P, -V, V - P, 2 * V, S, skirt, vistaElev); // east
            createTerrainPatch(vistaSlab[2], -P, -V, 2 * P, V - P, S, skirt, vistaElev); // south
            createTerrainPatch(vistaSlab[3], -P,  P, 2 * P, V - P, S, skirt, vistaElev); // north
            gWolfCoarse = 0;
            vistaBuilt = true;
        }
        for (Mesh& m : vistaSlab) m.draw();
    }
}

void TerrainChunks::destroy() {
    if (!chunks) return;
    for (int cz = 0; cz < CHUNKS; cz++)
    for (int cx = 0; cx < CHUNKS; cx++)
        for (int l = 0; l < LODS; l++) {
            chunks[cx][cz].lod[l].destroy();
            chunks[cx][cz].built[l] = false;
            chunks[cx][cz].boundsKnown = false;
        }
    for (Mesh& m : vistaSlab) m.destroy();
    vistaBuilt = false;
}

void TerrainChunks::prepareTraining() {
    const float half=CHUNKS*CHUNK_SIZE*.5f;
    for(int z=0;z<CHUNKS;++z) for(int x=0;x<CHUNKS;++x) {
        auto& c=chunks[x][z];
        float x0=-half+x*CHUNK_SIZE,z0=-half+z*CHUNK_SIZE;
        float step=lod0Step(x0,z0);
        if(step>=LOD_STEP[0]) continue;
        createTerrainPatch(c.lod[0],x0,z0,CHUNK_SIZE,CHUNK_SIZE,step,
                           1.5f+step*.5f,terrainHeight,&c.minY,&c.maxY);
        c.built[0]=c.boundsKnown=true;
    }
}
