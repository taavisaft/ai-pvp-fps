#include "vegetation.h"
#include "texture.h"
#include "map.h"
#include "prop_scatter.h"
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

// Append a low-poly tapered bark tube along p0 -> p1 into the 12-float trunk buffer.
static void appendLogSeg(std::vector<float>& v, std::vector<unsigned>& idx,
                         glm::vec3 p0, glm::vec3 p1, float r0, float r1,
                         glm::vec3 col, int sides = 7) {
    glm::vec3 axis = p1 - p0;
    float len = glm::length(axis);
    if (len < 1e-4f) return;
    glm::vec3 dir = axis / len;
    glm::vec3 ref = fabsf(dir.y) > 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    glm::vec3 u = glm::normalize(glm::cross(dir, ref));
    glm::vec3 w = glm::cross(dir, u);
    const unsigned base = (unsigned)(v.size() / 12);
    for (int r = 0; r < 2; ++r) {
        glm::vec3 c = r == 0 ? p0 : p1;
        float rad = r == 0 ? r0 : r1;
        float tv = r == 0 ? 0.0f : len * 0.65f;
        for (int s = 0; s <= sides; ++s) {
            float a = (float)s / sides * 6.2831853f;
            glm::vec3 n = u * cosf(a) + w * sinf(a);
            glm::vec3 p = c + n * rad;
            // Subtle top-moss brightening on upward-facing bark.
            glm::vec3 vc = col * (0.86f + 0.18f * fmaxf(0.0f, n.y));
            v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, vc.x, vc.y, vc.z, 0.0f, (float)s / sides * 2.0f, tv});
        }
    }
    const int ring = sides + 1;
    for (int s = 0; s < sides; ++s) {
        unsigned a = base + s, b = a + 1, c = a + ring, d = c + 1;
        idx.insert(idx.end(), {a, b, d, a, d, c});
    }
    // End caps so cut/broken ends never look hollow.
    for (int r = 0; r < 2; ++r) {
        glm::vec3 c = r == 0 ? p0 : p1;
        glm::vec3 cn = r == 0 ? -dir : dir;
        unsigned center = (unsigned)(v.size() / 12);
        glm::vec3 cc = col * 0.72f;
        v.insert(v.end(), {c.x, c.y, c.z, cn.x, cn.y, cn.z, cc.x, cc.y, cc.z, 0.0f, 0.5f, 0.5f});
        unsigned rBase = base + (r == 0 ? 0 : ring);
        for (int s = 0; s < sides; ++s) {
            if (r == 0) idx.insert(idx.end(), {center, rBase + s + 1, rBase + s});
            else        idx.insert(idx.end(), {center, rBase + s, rBase + s + 1});
        }
    }
}

static void buildProceduralWood(int type, std::vector<float>& v, std::vector<unsigned>& idx) {
    if (type == 4) {
        // Fallen mossy forest tree: tapered horizontal trunk + root flare + broken stubs.
        glm::vec3 mossBark(0.68f, 0.72f, 0.58f);
        appendLogSeg(v, idx, {-2.5f, 0.24f,  0.00f}, {-0.6f, 0.22f,  0.06f}, 0.34f, 0.26f, mossBark);
        appendLogSeg(v, idx, {-0.6f, 0.22f,  0.06f}, { 1.4f, 0.17f, -0.05f}, 0.26f, 0.19f, mossBark);
        appendLogSeg(v, idx, { 1.4f, 0.17f, -0.05f}, { 3.1f, 0.12f,  0.04f}, 0.19f, 0.11f, mossBark);
        appendLogSeg(v, idx, {-0.2f, 0.26f,  0.05f}, { 0.4f, 0.78f,  0.52f}, 0.10f, 0.04f, mossBark, 5);
        appendLogSeg(v, idx, { 1.0f, 0.20f, -0.04f}, { 1.6f, 0.62f, -0.46f}, 0.09f, 0.03f, mossBark, 5);
        appendLogSeg(v, idx, { 2.0f, 0.16f, -0.01f}, { 2.5f, 0.48f,  0.34f}, 0.07f, 0.03f, mossBark, 5);
    } else if (type == 5) {
        // Bleached river/lake driftwood log (Ref 4): pale grey-silver weathered trunk.
        glm::vec3 drift(0.95f, 0.93f, 0.88f);
        appendLogSeg(v, idx, {-2.2f, 0.21f, -0.04f}, { 0.2f, 0.19f,  0.08f}, 0.28f, 0.21f, drift);
        appendLogSeg(v, idx, { 0.2f, 0.19f,  0.08f}, { 2.4f, 0.13f, -0.03f}, 0.21f, 0.12f, drift);
        appendLogSeg(v, idx, {-1.9f, 0.22f, -0.03f}, {-2.6f, 0.52f,  0.32f}, 0.11f, 0.04f, drift, 5);
        appendLogSeg(v, idx, { 1.1f, 0.17f,  0.03f}, { 1.7f, 0.44f, -0.35f}, 0.08f, 0.03f, drift, 5);
    } else if (type == 6) {
        // Standing weathered deadwood snag: crooked trunk + jagged broken limbs.
        glm::vec3 snag(0.76f, 0.73f, 0.68f);
        appendLogSeg(v, idx, { 0.00f, -0.2f,  0.00f}, { 0.08f, 2.4f, -0.05f}, 0.28f, 0.19f, snag);
        appendLogSeg(v, idx, { 0.08f,  2.4f, -0.05f}, {-0.10f, 4.9f,  0.08f}, 0.19f, 0.11f, snag);
        appendLogSeg(v, idx, {-0.10f,  4.9f,  0.08f}, { 0.04f, 6.6f,  0.02f}, 0.11f, 0.04f, snag, 5);
        appendLogSeg(v, idx, { 0.06f,  2.2f, -0.04f}, { 1.05f, 2.7f,  0.45f}, 0.09f, 0.03f, snag, 5);
        appendLogSeg(v, idx, { 0.01f,  3.5f,  0.02f}, {-0.95f, 4.1f, -0.52f}, 0.08f, 0.03f, snag, 5);
        appendLogSeg(v, idx, {-0.08f,  4.6f,  0.06f}, { 0.65f, 5.2f, -0.40f}, 0.07f, 0.02f, snag, 5);
    }
}

bool Vegetation::initTrunks(const char* base) {
    char path[1024];
    snprintf(path, sizeof(path), "%stextures/trunks/albedo.png", base);
    trunkTex = loadTextureRGBA(path);
    if (!trunkTex) trunkTex = loadTextureRGBA("models/textures/trunks/albedo.png");
    if (!trunkTex) return true;  // optional asset pack

    std::vector<float> v;
    std::vector<unsigned> idx;
    for (int i = 0; i < 4; ++i) {
        trunkFirst[i] = (GLsizei)idx.size();
        if (!loadTrunkBin(base, i, v, idx)) {
            destroyTrunks();
            return true;
        }
        trunkCount[i] = (GLsizei)idx.size() - trunkFirst[i];
    }
    for (int i = 4; i < TRUNK_TYPES; ++i) {
        trunkFirst[i] = (GLsizei)idx.size();
        buildProceduralWood(i, v, idx);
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
    if (!trunkTex || !lobbyAssets()) return;
    if (gProps.empty()) buildPropColliders();

    for (const PropInstance& p : gProps)
        if (p.kind == PROP_TRUNK)
            trunks.push_back({{p.x, p.y, p.z}, p.scale, p.yaw, p.tint, p.type, 0.0f});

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
    trunkGrid.init(gArenaHalf, gMapId == MAP_WOLF ? 96 : 32, minY, maxY);
    for (int i = 0; i < (int)trunks.size(); ++i)
        trunkGrid.insert(trunks[i].pos.x, trunks[i].pos.z, i);
    printf("[veg] scattered %d lobby stumps/trunks (shared collision)\n", (int)trunks.size());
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
