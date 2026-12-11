#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <cmath>
#include "spatial.h"
#include "map.h"
#include "training_landscape.h"
#include "nature_preview.h"

// Deterministic, GL-free placement and collision for lobby stumps/trunks and rocks.
// Shared by physics, projectiles, and Vegetation so rendered props match colliders.
enum PropKind : uint8_t { PROP_TRUNK = 0, PROP_ROCK = 1 };

struct PropInstance {
    float x, y, z, scale, yaw, tint;
    uint8_t kind, type;
    float radius, height;
};

inline std::vector<PropInstance> gProps;
inline SpatialGrid               gPropColGrid;
inline float                     gPropMaxRadius = 0.0f;

inline void indexProps(float half) {
    float minY = 0.0f, maxY = 4.0f;
    for (const PropInstance& p : gProps) {
        gPropMaxRadius = fmaxf(gPropMaxRadius, p.radius);
        minY = fminf(minY, p.y - 1.0f);
        maxY = fmaxf(maxY, p.y + p.height + 1.0f);
    }
    gPropColGrid.init(half, 128, minY, maxY);
    for (int i = 0; i < (int)gProps.size(); ++i)
        gPropColGrid.insert(gProps[i].x, gProps[i].z, i);
}

// MAP_WOLF: stumps, fallen mossy trees, dead snags, shoreline driftwood, and granite boulders.
inline void buildWolfProps() {
    static constexpr float TRUNK_H[7] = {1.13f, 1.77f, 0.86f, 1.65f, 0.55f, 0.45f, 6.2f};
    const float step = 18.0f;
    const int n = (int)(2.0f * WOLF_HALF / step);
    for (int iz = 0; iz < n; ++iz)
        for (int ix = 0; ix < n; ++ix) {
            float x = -WOLF_HALF + (ix + 0.5f) * step + (mapRand(ix, iz, 81) - 0.5f) * 14.5f;
            float z = -WOLF_HALF + (iz + 0.5f) * step + (mapRand(ix, iz, 82) - 0.5f) * 14.5f;
            WolfSite s = wolfSite(x, z);
            if (s.h < 0.30f) continue;
            float gx = (terrainHeight(x + 1.5f, z) - terrainHeight(x - 1.5f, z)) / 3.0f;
            float gz = (terrainHeight(x, z + 1.5f) - terrainHeight(x, z - 1.5f)) / 3.0f;
            float slope = sqrtf(gx * gx + gz * gz);
            float forest = wolfForest(x, z);
            float yaw = mapRand(ix, iz, 85) * 6.2831853f;
            bool shoreBar = s.h < 2.6f && (s.river < 85.0f || s.lake < 32.0f);
            // Bleached driftwood logs on river gravel bars and lake beach.
            if (shoreBar && slope < 0.35f && mapRand(ix, iz, 70) < 0.14f) {
                float scale = 0.85f + mapRand(ix, iz, 75) * 0.70f;
                gProps.push_back({x, s.h - 0.04f, z, scale, yaw, 0.88f + mapRand(ix, iz, 77) * 0.22f,
                                  PROP_TRUNK, 5, 0.45f * scale, TRUNK_H[5] * scale});
                continue;
            }
            // Forest wood: stumps (0-3), fallen mossy windfall logs (4), standing dead snags (6).
            if (forest > 0.25f && slope < 0.48f && mapRand(ix, iz, 71) < 0.26f) {
                float kindR = mapRand(ix, iz, 73);
                uint8_t type = kindR < 0.46f ? (uint8_t)(int(mapRand(ix, iz, 74) * 3.99f))
                             : kindR < 0.84f ? 4 : 6;
                float scale = type == 4 ? (0.85f + mapRand(ix, iz, 75) * 0.65f)
                            : type == 6 ? (0.85f + mapRand(ix, iz, 75) * 0.55f)
                                        : (0.75f + mapRand(ix, iz, 75) * 0.50f);
                float colR = type == 4 ? 0.55f * scale : (type == 6 ? 0.30f * scale : 0.52f * scale);
                gProps.push_back({x, s.h, z, scale, yaw, 0.82f + mapRand(ix, iz, 77) * 0.28f,
                                  PROP_TRUNK, type, colR, TRUNK_H[type] * scale});
                continue;
            }
            float bar = shoreBar ? 0.28f : 0.0f;
            float alpine = wolfSmooth(WOLF_TREELINE - 40.0f, WOLF_TREELINE + 120.0f, s.h);
            float chance = 0.018f + forest * 0.055f + fminf(slope * 0.55f, 0.30f) + bar + alpine * 0.18f;
            if (mapRand(ix, iz, 83) > chance) continue;
            float u = mapRand(ix, iz, 84);
            float scale = 0.45f + u * u * (2.25f + 1.6f * alpine);
            gProps.push_back({x, s.h - 0.06f * scale, z, scale, yaw, 0.78f + mapRand(ix, iz, 86) * 0.32f,
                              PROP_ROCK, 0, 0.88f * scale, 0.82f * scale});
        }
    indexProps(WOLF_HALF);
}

inline void buildPropColliders() {
    gProps.clear();
    gPropColGrid.clear();
    gPropMaxRadius = 0.0f;
    if (gMapId == MAP_WOLF) { buildWolfProps(); return; }
    if (gMapId != MAP_LOBBY) return;

    // 1) Stumps / tree trunks (4 variants, heights at scale 1 match export_trunks.py).
    static constexpr float TRUNK_H[4] = {1.13f, 1.77f, 0.86f, 1.65f};
    for (int i = 0; i < 4; ++i) {
        float x = 12.0f + i * 3.5f, z = 136.0f;
        gProps.push_back({x, terrainHeight(x, z), z, 1.0f, i * 1.1f, 1.0f,
                          PROP_TRUNK, (uint8_t)i, 0.52f, TRUNK_H[i]});
    }
    // Keep the original lattice origin so props near the range keep their positions.
    constexpr float origin = -1024.0f;
    const float trunkStep = 22.0f;
    const int trunkFirst = (int)floorf((-LOBBY_HALF - origin) / trunkStep);
    const int trunkEnd = (int)ceilf((LOBBY_HALF - origin) / trunkStep);
    for (int iz = trunkFirst; iz < trunkEnd; ++iz)
        for (int ix = trunkFirst; ix < trunkEnd; ++ix) {
            if (mapRand(ix, iz, 71) > 0.28f) continue;
            float x = origin + (ix + 0.5f) * trunkStep + (mapRand(ix, iz, 72) - 0.5f) * 16.0f;
            float z = origin + (iz + 0.5f) * trunkStep + (mapRand(ix, iz, 73) - 0.5f) * 16.0f;
            if (fabsf(x) >= LOBBY_HALF || fabsf(z) >= LOBBY_HALF) continue;
            if (fabsf(z) > -origin && fabsf(trainingRoadOffset(x,z)) < TRAINING_ROAD_BANK) continue;
            if (naturePreviewArea(x, z) || (fabsf(x) < 42.0f && fabsf(z) < 42.0f)) continue;
            if (natureFenceClearance(x, z, 2.0f)) continue;
            if (trainingForest(x, z) < 0.35f) continue;
            float h = terrainHeight(x, z);
            if (h < TRAINING_POND_Y + 0.6f) continue;
            float gx = (terrainHeight(x + 1.5f, z) - terrainHeight(x - 1.5f, z)) / 3.0f;
            float gz = (terrainHeight(x, z + 1.5f) - terrainHeight(x, z - 1.5f)) / 3.0f;
            if (gx * gx + gz * gz > 0.25f) continue;
            uint8_t type = (uint8_t)(int(mapRand(ix, iz, 74) * 3.99f));
            float scale = 0.75f + mapRand(ix, iz, 75) * 0.50f;
            float yaw = mapRand(ix, iz, 76) * 6.2831853f;
            float tint = 0.85f + mapRand(ix, iz, 77) * 0.25f;
            gProps.push_back({x, h, z, scale, yaw, tint, PROP_TRUNK, type,
                              0.52f * scale, TRUNK_H[type] * scale});
        }

    // 2) Granite rocks (single sculpted mesh, rotated and resized).
    const float show[3][4] = {
        {12.5f, 131.0f, 0.65f, 0.3f},
        {16.0f, 131.0f, 1.15f, 2.2f},
        {20.5f, 131.0f, 1.85f, 4.4f},
    };
    for (const auto& s : show)
        gProps.push_back({s[0], terrainHeight(s[0], s[1]), s[1], s[2], s[3], 0.95f,
                          PROP_ROCK, 0, 0.88f * s[2], 0.82f * s[2]});

    const float rockStep = 20.0f;
    const int rockFirst = (int)floorf((-LOBBY_HALF - origin) / rockStep);
    const int rockEnd = (int)ceilf((LOBBY_HALF - origin) / rockStep);
    for (int iz = rockFirst; iz < rockEnd; ++iz)
        for (int ix = rockFirst; ix < rockEnd; ++ix) {
            float x = origin + (ix + 0.5f) * rockStep + (mapRand(ix, iz, 81) - 0.5f) * 16.0f;
            float z = origin + (iz + 0.5f) * rockStep + (mapRand(ix, iz, 82) - 0.5f) * 16.0f;
            if (fabsf(x) >= LOBBY_HALF || fabsf(z) >= LOBBY_HALF) continue;
            if (naturePreviewArea(x, z) || (fabsf(x) < 42.0f && fabsf(z) < 42.0f)) continue;
            if (natureFenceClearance(x, z, 2.2f)) continue;
            if (trainingPavementEdge(x, z) < 2.2f || khrushchevkaClearance(x, z, 2.5f)) continue;
            float h = terrainHeight(x, z);
            if (trainingPondRadius(x, z) < 1.15f && h < TRAINING_POND_Y + 0.1f) continue;
            float gx = (terrainHeight(x + 1.5f, z) - terrainHeight(x - 1.5f, z)) / 3.0f;
            float gz = (terrainHeight(x, z + 1.5f) - terrainHeight(x, z - 1.5f)) / 3.0f;
            float slope = sqrtf(gx * gx + gz * gz);
            float forest = trainingForest(x, z);
            float pondBank = (trainingPondRadius(x, z) < 1.55f && h < TRAINING_POND_Y + 2.5f) ? 0.45f : 0.0f;
            float chance = 0.05f + forest * 0.16f + fminf(slope * 0.7f, 0.45f) + pondBank;
            if (mapRand(ix, iz, 83) > chance) continue;
            float u = mapRand(ix, iz, 84);
            float scale = 0.45f + u * u * 2.15f;
            float yaw = mapRand(ix, iz, 85) * 6.2831853f;
            float tint = 0.78f + mapRand(ix, iz, 86) * 0.32f;
            gProps.push_back({x, h - 0.06f * scale, z, scale, yaw, tint,
                              PROP_ROCK, 0, 0.88f * scale, 0.82f * scale});
        }

    indexProps(LOBBY_HALF);
}

inline bool segmentProp(const PropInstance& pr, const glm::vec3& start,
                        const glm::vec3& end, float& fraction, glm::vec3& normal) {
    float r = pr.radius, yMin = pr.y - 0.25f, yMax = pr.y + pr.height;
    if (fminf(start.x, end.x) > pr.x + r || fmaxf(start.x, end.x) < pr.x - r ||
        fminf(start.z, end.z) > pr.z + r || fmaxf(start.z, end.z) < pr.z - r ||
        fminf(start.y, end.y) > yMax     || fmaxf(start.y, end.y) < yMin) return false;
    glm::vec3 d = end - start;
    float t0 = 0.0f, t1 = 1.0f;
    glm::vec3 n(0, 1, 0);
    // Clip against vertical [yMin, yMax] slab first.
    if (fabsf(d.y) < 1e-8f) {
        if (start.y < yMin || start.y > yMax) return false;
    } else {
        float ty0 = (yMin - start.y) / d.y, ty1 = (yMax - start.y) / d.y;
        glm::vec3 ny = d.y > 0.0f ? glm::vec3(0, -1, 0) : glm::vec3(0, 1, 0);
        if (ty0 > ty1) { float tmp = ty0; ty0 = ty1; ty1 = tmp; }
        if (ty0 > t0) { t0 = ty0; n = ny; }
        t1 = fminf(t1, ty1);
        if (t0 > t1) return false;
    }
    // Intersect XZ segment with circle of radius r around (pr.x, pr.z).
    float ox = start.x - pr.x, oz = start.z - pr.z;
    float a = d.x * d.x + d.z * d.z;
    float b = 2.0f * (ox * d.x + oz * d.z);
    float c = ox * ox + oz * oz - r * r;
    if (a < 1e-10f) {
        if (c > 0.0f) return false;
    } else {
        float disc = b * b - 4.0f * a * c;
        if (disc < 0.0f) return false;
        float sq = sqrtf(disc);
        float tc0 = (-b - sq) / (2.0f * a), tc1 = (-b + sq) / (2.0f * a);
        if (tc0 > t0) {
            t0 = tc0;
            glm::vec2 hit(ox + d.x * t0, oz + d.z * t0);
            float len = fmaxf(glm::length(hit), 1e-5f);
            n = glm::vec3(hit.x / len, 0.0f, hit.y / len);
        }
        t1 = fminf(t1, tc1);
        if (t0 > t1) return false;
    }
    fraction = t0;
    normal = n;
    return true;
}

inline bool sweepProps(const glm::vec3& start, const glm::vec3& end,
                       float& fraction, glm::vec3& normal) {
    if (gProps.empty()) return false;
    glm::vec3 mid = (start + end) * 0.5f;
    float extent = fmaxf(fabsf(end.x - start.x), fabsf(end.z - start.z)) * 0.5f;
    float best = 2.0f;
    gPropColGrid.forEachNear(mid.x, mid.z, extent + gPropMaxRadius, [&](int i) {
        float t;
        glm::vec3 n;
        if (segmentProp(gProps[i], start, end, t, n) && t < best) {
            best = t; normal = n;
        }
    });
    if (best > 1.0f) return false;
    fraction = best;
    return true;
}
