#include "vegetation.h"
#include "texture.h"
#include "map.h"
#include "training_landscape.h"
#include "nature_preview.h"
#include <cstdio>
#include <cmath>

static bool loadTrunkBin(const char* base, int idx, std::vector<float>& v, std::vector<unsigned>& idxOut) {
    char path[1024];
    snprintf(path, sizeof(path), "%stextures/trunks/trunk_%d.bin", base, idx);
    FILE* f = fopen(path, "rb");
    if (!f) {
        snprintf(path, sizeof(path), "models/textures/trunks/trunk_%d.bin", idx);
        f = fopen(path, "rb");
    }
    if (!f) return false;
    uint32_t counts[2];
    if (fread(counts, sizeof(uint32_t), 2, f) != 2 || counts[0] % 12 || counts[0] > 600000 || counts[1] > 200000) {
        fclose(f);
        return false;
    }
    const unsigned baseVert = (unsigned)(v.size() / 12);
    const size_t oldV = v.size(), oldI = idxOut.size();
    v.resize(oldV + counts[0]);
    idxOut.resize(oldI + counts[1]);
    bool ok = fread(v.data() + oldV, sizeof(float), counts[0], f) == counts[0]
           && fread(idxOut.data() + oldI, sizeof(unsigned), counts[1], f) == counts[1];
    fclose(f);
    if (!ok) { v.resize(oldV); idxOut.resize(oldI); return false; }
    const unsigned vertCount = counts[0] / 12;
    for (size_t i = oldI; i < idxOut.size(); ++i) {
        if (idxOut[i] >= vertCount) { v.resize(oldV); idxOut.resize(oldI); return false; }
        idxOut[i] += baseVert;
    }
    return true;
}

bool Vegetation::initTrunks(const char* base) {
    char path[1024];
    snprintf(path, sizeof(path), "%stextures/trunks/albedo.png", base);
    trunkTex = loadTextureRGBA(path);
    if (!trunkTex) trunkTex = loadTextureRGBA("models/textures/trunks/albedo.png");
    if (!trunkTex) return true;  // optional asset pack

    std::vector<float> v;
    std::vector<unsigned> idx;
    for (int i = 0; i < TRUNK_TYPES; ++i) {
        trunkFirst[i] = (GLsizei)idx.size();
        if (!loadTrunkBin(base, i, v, idx)) {
            destroyTrunks();
            return true;
        }
        trunkCount[i] = (GLsizei)idx.size() - trunkFirst[i];
    }
    glGenBuffers(1, &trunkVbo);
    glGenBuffers(1, &trunkEbo);
    glBindBuffer(GL_ARRAY_BUFFER, trunkVbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(float), v.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, trunkEbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned), idx.data(), GL_STATIC_DRAW);
    vaoTrunk = vegMakeVAO(trunkVbo, trunkEbo, streamBush);
    vaoTrunkShadow = vegMakeVAO(trunkVbo, trunkEbo, streamBushShadow);
    printf("[veg] loaded %d stump/trunk variants (%d tris)\n", TRUNK_TYPES, (int)(idx.size() / 3));
    return true;
}

void Vegetation::buildTrunks() {
    trunks.clear();
    trunkGrid.clear();
    if (!trunkTex || gMapId != MAP_LOBBY) return;

    // Showcase row east of the (0,136) spawn beside the nature catalogue.
    for (int i = 0; i < TRUNK_TYPES; ++i) {
        float x = 12.0f + i * 3.5f, z = 136.0f;
        trunks.push_back({{x, terrainHeight(x, z), z}, 1.0f, i * 1.1f, 1.0f, (uint8_t)i, 0.0f});
    }

    // Deterministic forest-floor scatter across the lobby woodland.
    const float step = 22.0f;
    const int n = (int)(2.0f * LOBBY_HALF / step);
    for (int iz = 0; iz < n; ++iz)
        for (int ix = 0; ix < n; ++ix) {
            if (mapRand(ix, iz, 71) > 0.28f) continue;
            float x = -LOBBY_HALF + (ix + 0.5f) * step + (mapRand(ix, iz, 72) - 0.5f) * 16.0f;
            float z = -LOBBY_HALF + (iz + 0.5f) * step + (mapRand(ix, iz, 73) - 0.5f) * 16.0f;
            if (naturePreviewArea(x, z) || (fabsf(x) < 42.0f && fabsf(z) < 42.0f)) continue;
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
            trunks.push_back({{x, h, z}, scale, yaw, tint, type, 0.0f});
        }

    float minY = 0.0f, maxY = 4.0f;
    size_t counts[TRUNK_TYPES]{};
    for (const Tree& t : trunks) {
        minY = fminf(minY, t.pos.y - 0.5f);
        maxY = fmaxf(maxY, t.pos.y + 3.0f);
        ++counts[t.type];
    }
    for (int i = 0; i < TRUNK_TYPES; ++i) {
        trunkLit[i].reserve(counts[i] * 8);
        trunkShadow[i].reserve(counts[i] * 8);
    }
    trunkGrid.init(LOBBY_HALF, 32, minY, maxY);
    for (int i = 0; i < (int)trunks.size(); ++i)
        trunkGrid.insert(trunks[i].pos.x, trunks[i].pos.z, i);
    printf("[veg] scattered %d lobby stumps/trunks\n", (int)trunks.size());
}

void Vegetation::drawTrunks(const Frustum& fr, const glm::vec3& eye, bool shadow) {
    if (!trunkTex || trunks.empty()) return;
    auto& staging = shadow ? trunkShadow : trunkLit;
    for (auto& buf : staging) buf.clear();
    const float maxDist = shadow ? 55.0f : 115.0f;
    trunkGrid.forEachVisibleWithin(fr, eye, maxDist, [&](int i) {
        const Tree& t = trunks[i];
        auto& b = staging[t.type];
        b.insert(b.end(), {t.pos.x, t.pos.y, t.pos.z, t.scale, t.yaw, 0.0f, t.tint, 0.0f});
    });

    const GLuint stream = shadow ? streamBushShadow : streamBush;
    const GLuint vao = shadow ? vaoTrunkShadow : vaoTrunk;
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, trunkTex);
    glActiveTexture(GL_TEXTURE0);
    if (!shadow) {
        vegSh.setFloat(locWind, 0.0f);
        glUniform2f(locFadeIn, 0.0f, 0.0f);
        glUniform2f(locFadeOut, 95.0f, 115.0f);
    }
    for (int type = 0; type < TRUNK_TYPES; ++type) {
        const auto& buf = staging[type];
        if (buf.empty()) continue;
        glBindBuffer(GL_ARRAY_BUFFER, stream);
        glBufferData(GL_ARRAY_BUFFER, buf.size() * sizeof(float), buf.data(), GL_STREAM_DRAW);
        glBindVertexArray(vao);
        glDrawElementsInstanced(GL_TRIANGLES, trunkCount[type], GL_UNSIGNED_INT,
            reinterpret_cast<const void*>(size_t(trunkFirst[type]) * sizeof(unsigned)),
            GLsizei(buf.size() / 8));
    }
    glBindVertexArray(0);
}

void Vegetation::destroyTrunks() {
    if (vaoTrunk) glDeleteVertexArrays(1, &vaoTrunk);
    if (vaoTrunkShadow) glDeleteVertexArrays(1, &vaoTrunkShadow);
    if (trunkVbo) glDeleteBuffers(1, &trunkVbo);
    if (trunkEbo) glDeleteBuffers(1, &trunkEbo);
    if (trunkTex) glDeleteTextures(1, &trunkTex);
    vaoTrunk = vaoTrunkShadow = trunkVbo = trunkEbo = trunkTex = 0;
    trunks.clear();
    trunkGrid.clear();
}
