#pragma once
#include <glm/glm.hpp>
#include <cmath>
#include "lobby_ground.h"

// Shared procedural terrain helpers. The same inline float math runs on the server
// (authoritative physics) and the client (mesh + prediction), so both agree on the
// ground height without any asset or network sync.
// Kept dependency-free (glm + cmath only) so map.h can include this without a cycle.

// Integer hash → [0,1). Cheap, deterministic, platform-stable (pure int ops).
inline float terrHash(int x, int z) {
    unsigned n = unsigned(x) * 374761393u + unsigned(z) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    n ^= (n >> 16);
    return (float)(n & 0x7fffffffu) / (float)0x7fffffffu;
}

inline float terrSmooth(float t) { return t * t * (3.0f - 2.0f * t); }
inline float terrClamp01(float t) { return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t); }

// Value noise: bilinear blend of cell-corner hashes, smoothstep-interpolated.
inline float terrValueNoise(float x, float z) {
    float xf = floorf(x), zf = floorf(z);
    int   xi = (int)xf,   zi = (int)zf;
    float tx = terrSmooth(x - xf), tz = terrSmooth(z - zf);
    float a = terrHash(xi,     zi);
    float b = terrHash(xi + 1, zi);
    float c = terrHash(xi,     zi + 1);
    float d = terrHash(xi + 1, zi + 1);
    float ab = a + (b - a) * tx;
    float cd = c + (d - c) * tx;
    return ab + (cd - ab) * tz;   // [0,1)
}

// Smooth terracing: subtracts a sine ripple from the height so slopes break into
// banded steps (small cliff bands like a cut river gorge), flats stay untouched.
inline float terrTerrace(float v, float period, float k) {
    return v - sinf(v * 6.2831853f / period) * (period / 6.2831853f) * k;
}

#include "training_landscape.h"
#include "wolf_landscape.h"

// Ground shape for the active map (see setMap in map.h). TERRAIN_OFF = flat y=0.
enum TerrainMode { TERRAIN_OFF = 0, TERRAIN_LOBBY, TERRAIN_WOLF };
inline TerrainMode gTerrainMode = TERRAIN_OFF;

// Gameplay ground height used by physics/spawns/shadows/mesh.
inline float terrainHeight(float x, float z) {
    if (gTerrainMode == TERRAIN_LOBBY) return trainingHeight(x,z);
    if (gTerrainMode == TERRAIN_WOLF) return wolfHeight(x, z);
    return 0.0f;
}
