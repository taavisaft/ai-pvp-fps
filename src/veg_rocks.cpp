#include "vegetation.h"
#include "texture.h"
#include "map.h"
#include "prop_scatter.h"
#include <cstdio>
#include <cmath>
#include <map>

static float rockNoise3(const glm::vec3& p) {
    float a = sinf(p.x * 2.1f + p.z * 1.7f) * cosf(p.y * 2.3f - p.x * 1.3f);
    float b = sinf(p.z * 4.7f - p.y * 3.9f) * cosf(p.x * 4.3f + p.z * 2.9f);
    return a * 0.65f + b * 0.35f;
}

static glm::vec3 sculptRockPoint(const glm::vec3& dir) {
    // 6 fracture planes flatten faces so the boulder reads as split granite, not a sphere.
    static const glm::vec4 planes[6] = {
        { 0.62f,  0.55f,  0.56f, 0.84f},
        {-0.70f,  0.48f,  0.53f, 0.86f},
        { 0.15f,  0.88f, -0.45f, 0.80f},
        {-0.45f,  0.30f, -0.84f, 0.88f},
        { 0.80f, -0.25f, -0.54f, 0.85f},
        { 0.00f, -1.00f,  0.00f, 0.58f},
    };
    float r = 1.0f;
    for (const glm::vec4& pl : planes) {
        glm::vec3 n = glm::normalize(glm::vec3(pl));
        float d = glm::dot(dir, n);
        if (d > 0.25f) r = fminf(r, pl.w / d);
    }
    r += rockNoise3(dir * 1.6f) * 0.11f;
    glm::vec3 p = dir * r;
    // Asymmetric proportions so rotating by yaw makes one mesh read as many boulders.
    p *= glm::vec3(1.26f, 0.72f, 0.94f);
    p.y += 0.24f;  // sink base slightly into ground so boulders never float on slopes
    return p;
}

static void buildRockMesh(std::vector<float>& outV, std::vector<unsigned>& outI) {
    const float t = (1.0f + sqrtf(5.0f)) * 0.5f;
    std::vector<glm::vec3> pts = {
        {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
        {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
        {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1},
    };
    for (auto& p : pts) p = glm::normalize(p);
    std::vector<unsigned> tris = {
        0,11,5, 0,5,1, 0,1,7, 0,7,10, 0,10,11,
        1,5,9, 5,11,4, 11,10,2, 10,7,6, 7,1,8,
        3,9,4, 3,4,2, 3,2,6, 3,6,8, 3,8,9,
        4,9,5, 2,4,11, 6,2,10, 8,6,7, 9,8,1,
    };
    for (int sub = 0; sub < 2; ++sub) {
        std::map<uint64_t, unsigned> midCache;
        auto mid = [&](unsigned a, unsigned b) -> unsigned {
            uint64_t k = a < b ? ((uint64_t)a << 32) | b : ((uint64_t)b << 32) | a;
            auto it = midCache.find(k);
            if (it != midCache.end()) return it->second;
            unsigned idx = (unsigned)pts.size();
            pts.push_back(glm::normalize(pts[a] + pts[b]));
            midCache[k] = idx;
            return idx;
        };
        std::vector<unsigned> next;
        next.reserve(tris.size() * 4);
        for (size_t i = 0; i < tris.size(); i += 3) {
            unsigned a = tris[i], b = tris[i + 1], c = tris[i + 2];
            unsigned ab = mid(a, b), bc = mid(b, c), ca = mid(c, a);
            next.insert(next.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }
        tris.swap(next);
    }

    std::vector<glm::vec3> pos(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) pos[i] = sculptRockPoint(pts[i]);

    // Semi-faceted normals: blend face normal with smooth vertex normal for crisp granite edges.
    std::vector<glm::vec3> smoothN(pts.size(), glm::vec3(0));
    for (size_t i = 0; i < tris.size(); i += 3) {
        glm::vec3 fn = glm::cross(pos[tris[i + 1]] - pos[tris[i]], pos[tris[i + 2]] - pos[tris[i]]);
        smoothN[tris[i]] += fn;
        smoothN[tris[i + 1]] += fn;
        smoothN[tris[i + 2]] += fn;
    }
    for (auto& n : smoothN) n = glm::normalize(n);

    outV.reserve(tris.size() * 12);
    outI.reserve(tris.size());
    for (size_t i = 0; i < tris.size(); i += 3) {
        glm::vec3 p0 = pos[tris[i]], p1 = pos[tris[i + 1]], p2 = pos[tris[i + 2]];
        glm::vec3 fn = glm::normalize(glm::cross(p1 - p0, p2 - p0));
        for (int k = 0; k < 3; ++k) {
            unsigned vi = tris[i + k];
            glm::vec3 p = pos[vi];
            glm::vec3 n = glm::normalize(glm::mix(smoothN[vi], fn, 0.55f));
            // Subtle mossy olive tint on top faces, darker AO near ground base.
            float moss = fmaxf(0.0f, fminf(1.0f, (n.y - 0.45f) / 0.45f));
            float baseAO = 0.62f + 0.38f * fmaxf(0.0f, fminf(1.0f, (p.y + 0.25f) / 0.70f));
            glm::vec3 col = glm::mix(glm::vec3(0.84f, 0.84f, 0.82f), glm::vec3(0.66f, 0.76f, 0.56f), moss * 0.45f) * baseAO;
            float u = (atan2f(pts[vi].z, pts[vi].x) / 6.2831853f + 0.5f) * 2.0f;
            float v = (pts[vi].y * 0.5f + 0.5f) * 2.0f;
            outI.push_back((unsigned)(outV.size() / 12));
            outV.insert(outV.end(), {p.x, p.y, p.z, n.x, n.y, n.z, col.x, col.y, col.z, 0.0f, u, v});
        }
    }
}

bool Vegetation::initRocks(const char* base) {
    char path[1024];
    snprintf(path, sizeof(path), "%stextures/rock.jpg", base);
    rockTex = loadTexture(path);
    if (!rockTex) rockTex = loadTexture("models/textures/rock.jpg");
    if (!rockTex) rockTex = makeRockTexture();

    std::vector<float> v;
    std::vector<unsigned> idx;
    buildRockMesh(v, idx);
    rockIdx = (GLsizei)idx.size();
    glGenBuffers(1, &rockVbo);
    glGenBuffers(1, &rockEbo);
    glBindBuffer(GL_ARRAY_BUFFER, rockVbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(float), v.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, rockEbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned), idx.data(), GL_STATIC_DRAW);
    vaoRock = vegMakeVAO(rockVbo, rockEbo, streamBush);
    vaoRockShadow = vegMakeVAO(rockVbo, rockEbo, streamBushShadow);
    return true;
}

void Vegetation::buildRocks() {
    rocks.clear();
    rockGrid.clear();
    if (!rockVbo || !lobbyAssets()) return;
    if (gProps.empty()) buildPropColliders();

    for (const PropInstance& p : gProps)
        if (p.kind == PROP_ROCK)
            rocks.push_back({{p.x, p.y, p.z}, p.scale, p.yaw, p.tint, 0, 0.0f});

    float minY = 0.0f, maxY = 4.0f;
    for (const Tree& r : rocks) {
        minY = fminf(minY, r.pos.y - 1.0f);
        maxY = fmaxf(maxY, r.pos.y + r.scale * 1.5f);
    }
    rockLit.reserve(rocks.size() * 8);
    rockShadow.reserve(rocks.size() * 8);
    rockGrid.init(gArenaHalf, gMapId == MAP_WOLF ? 96 : 32, minY, maxY);
    for (int i = 0; i < (int)rocks.size(); ++i)
        rockGrid.insert(rocks[i].pos.x, rocks[i].pos.z, i);
    printf("[veg] scattered %d rocks (shared collision, 1-draw)\n", (int)rocks.size());
}

void Vegetation::drawRocks(const Frustum& fr, const glm::vec3& eye, bool shadow) {
    if (!rockVbo || rocks.empty()) return;
    auto& buf = shadow ? rockShadow : rockLit;
    buf.clear();
    const float maxDist = shadow ? 65.0f : 165.0f;
    rockGrid.forEachVisibleWithin(fr, eye, maxDist, [&](int i) {
        const Tree& r = rocks[i];
        buf.insert(buf.end(), {r.pos.x, r.pos.y, r.pos.z, r.scale, r.yaw, 0.0f, r.tint, 0.0f});
    });
    if (buf.empty()) return;

    const GLuint stream = shadow ? streamBushShadow : streamBush;
    const GLuint vao = shadow ? vaoRockShadow : vaoRock;
    const GLsizeiptr bytes = (GLsizeiptr)(buf.size() * sizeof(float));
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, rockTex);
    glActiveTexture(GL_TEXTURE0);
    if (!shadow) {
        vegSh.setFloat(locWind, 0.0f);
        glUniform2f(locFadeIn, 0.0f, 0.0f);
        glUniform2f(locFadeOut, 140.0f, 165.0f);
    }
    glBindBuffer(GL_ARRAY_BUFFER, stream);
    glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_STREAM_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, buf.data());
    glBindVertexArray(vao);
    glDrawElementsInstanced(GL_TRIANGLES, rockIdx, GL_UNSIGNED_INT, nullptr, (GLsizei)(buf.size() / 8));
    glBindVertexArray(0);
}

void Vegetation::destroyRocks() {
    if (vaoRock) glDeleteVertexArrays(1, &vaoRock);
    if (vaoRockShadow) glDeleteVertexArrays(1, &vaoRockShadow);
    if (rockVbo) glDeleteBuffers(1, &rockVbo);
    if (rockEbo) glDeleteBuffers(1, &rockEbo);
    if (rockTex) glDeleteTextures(1, &rockTex);
    vaoRock = vaoRockShadow = rockVbo = rockEbo = rockTex = 0;
    rocks.clear();
    rockGrid.clear();
}
