#include "skinned_animal_model.h"
#include "renderer.h"
#include "texture.h"
#include <glm/gtc/matrix_inverse.hpp>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
glm::mat3 basis(glm::vec3 span, glm::vec3 side) {
    glm::vec3 axis = glm::normalize(span);
    glm::vec3 across = side - axis * glm::dot(side, axis);
    if (glm::dot(across, across) < 1e-6f) {
        glm::vec3 fallback = fabsf(axis.y) < .8f ? glm::vec3(0, 1, 0) : glm::vec3(0, 0, 1);
        across = fallback - axis * glm::dot(fallback, axis);
    }
    across = glm::normalize(across);
    return {across, axis, glm::cross(across, axis)};
}

template<class T>
bool readFile(FILE* file, T* out, size_t count) { return fread(out, sizeof(T), count, file) == count; }
}

bool SkinnedAnimalModel::init(const char* name) {
    if (load("textures", name) || load("models/textures", name)) return true;
    std::fprintf(stderr, "[%s] Model unavailable, using boxes\n", name);
    return false;
}

bool SkinnedAnimalModel::load(const char* folder, const char* name) {
    char filename[160];
    snprintf(filename, sizeof(filename), "%s/%s/%s.bin", folder, name, name);
    FILE* file = fopen(filename, "rb");
    if (!file) return false;
    static_assert(sizeof(Vertex) == 52, "Unexpected animal vertex layout");
    struct Header { char magic[4]; uint32_t bones, vertices, indices; } header{};
    bool valid = readFile(file, &header, 1) && memcmp(header.magic, "WLF1", 4) == 0 &&
                 header.bones > 0 && header.bones <= MaxBones && header.vertices > 0 &&
                 header.vertices <= 40000 && header.indices > 0 && header.indices <= 120000 &&
                 header.indices % 3 == 0;
    for (uint32_t i = 0; valid && i < header.bones; ++i) {
        float xyz[6];
        valid = readFile(file, xyz, 6);
        bind[i] = {glm::vec3(xyz[0], xyz[1], xyz[2]), glm::vec3(xyz[3], xyz[4], xyz[5])};
        valid &= std::isfinite(xyz[0] + xyz[1] + xyz[2] + xyz[3] + xyz[4] + xyz[5]) &&
                 glm::distance(bind[i][0], bind[i][1]) > .005f;
    }
    std::vector<unsigned> indices;
    if (valid) {
        vertices.resize(header.vertices);
        indices.resize(header.indices);
        valid = readFile(file, vertices.data(), vertices.size()) &&
                readFile(file, indices.data(), indices.size()) && fgetc(file) == EOF;
    }
    fclose(file);
    for (unsigned index : indices) valid &= index < vertices.size();
    for (const Vertex& v : vertices) {
        float total = 0;
        for (int i = 0; i < 4; ++i) {
            valid &= v.bone[i] < header.bones && v.weight[i] >= 0.f;
            total += v.weight[i];
        }
        valid &= fabsf(total - 1.f) < .001f &&
                 std::isfinite(v.position[0] + v.position[1] + v.position[2] + v.uv[0] + v.uv[1]);
    }
    snprintf(filename, sizeof(filename), "%s/%s/%s.png", folder, name, name);
    if (valid) texture = loadTexture(filename);
    if (valid && texture) {
        snprintf(filename, sizeof(filename), "%s/%s/%s_nrm.png", folder, name, name);
        normalTex = loadTexture(filename);
        snprintf(filename, sizeof(filename), "%s/%s/%s_orm.png", folder, name, name);
        ormTex = loadTexture(filename);
    }
    deformed.resize(vertices.size() * 8);
    if (!valid || !texture ||
        !mesh.create(deformed.data(), deformed.size(), indices.data(), indices.size(), true, true)) {
        destroy();
        return false;
    }
    bones = int(header.bones);
    indexCount = header.indices;
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, deformed.size() * sizeof(float), nullptr, GL_STREAM_DRAW);
    return true;
}

void SkinnedAnimalModel::destroy() {
    mesh.destroy();
    if (texture) glDeleteTextures(1, &texture);
    if (normalTex) glDeleteTextures(1, &normalTex);
    if (ormTex) glDeleteTextures(1, &ormTex);
    texture = normalTex = ormTex = 0;
    bones = 0;
    vertices.clear();
    deformed.clear();
    uploaded = false;
}

// Rest span -> posed span per bone (limbs stretch to match joint distance).
void SkinnedAnimalModel::deform(const Span* pose, const glm::vec3* side) {
    struct Transform { glm::mat3 linear, normal; glm::vec3 offset; };
    std::array<Transform, MaxBones> xf;
    for (int i = 0; i < bones; ++i) {
        glm::vec3 rest = bind[i][1] - bind[i][0], posed = pose[i][1] - pose[i][0];
        float length = glm::length(posed);
        if (length < .001f) posed = rest;
        glm::mat3 to = basis(posed, side[i]);
        to[1] *= glm::clamp(length / glm::length(rest), .5f, 2.f);
        glm::mat3 linear = to * glm::transpose(basis(rest, {1, 0, 0}));
        xf[i] = {linear, glm::inverseTranspose(linear), pose[i][0] - linear * bind[i][0]};
    }
    for (size_t i = 0; i < vertices.size(); ++i) {
        const Vertex& v = vertices[i];
        const glm::vec3 p(v.position[0], v.position[1], v.position[2]), n(v.normal[0], v.normal[1], v.normal[2]);
        glm::vec3 position(0), normal(0);
        for (int j = 0; j < 4 && v.weight[j] > 0; ++j) {
            const Transform& b = xf[v.bone[j]];
            position += (b.linear * p + b.offset) * v.weight[j];
            normal += b.normal * n * v.weight[j];
        }
        float* out = &deformed[i * 8];
        out[0] = position.x; out[1] = position.y; out[2] = position.z;
        out[3] = normal.x; out[4] = normal.y; out[5] = normal.z;
        out[6] = v.uv[0]; out[7] = v.uv[1];
    }
}

void SkinnedAnimalModel::draw(Renderer& renderer, const Span* pose, const glm::vec3* side) {
    bool same = uploaded;
    for (int i = 0; same && i < bones; ++i) same = pose[i] == lastPose[i] && side[i] == lastSide[i];
    if (!same) {
        deform(pose, side);
        glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
        glBufferData(GL_ARRAY_BUFFER, deformed.size() * sizeof(float), nullptr, GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, deformed.size() * sizeof(float), deformed.data());
        for (int i = 0; i < bones; ++i) { lastPose[i] = pose[i]; lastSide[i] = side[i]; }
        uploaded = true;
    }
    Shader& shader = *renderer.active;
    shader.setMat4(shader.locModel, glm::mat4(1.f));
    if (renderer.active == &renderer.depthShader) {
        mesh.draw();
        return;
    }
    shader.setInt(shader.locUseFacade, 1);
    shader.setInt(shader.locHasNormal, 1);
    shader.setVec3(shader.locTint, glm::vec3(1));
    shader.setVec3(shader.locColor, glm::vec3(1));
    shader.setFloat(shader.locSpec, .03f);
    const bool hasPbr = normalTex != 0 && ormTex != 0;
    shader.setInt(shader.locUsePBR, hasPbr ? 1 : 0);
    if (hasPbr) {
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, normalTex);
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, ormTex);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr);
    if (hasPbr) shader.setInt(shader.locUsePBR, 0);
    shader.setInt(shader.locUseFacade, 0);
    shader.setInt(shader.locHasNormal, 0);
    shader.setFloat(shader.locSpec, 0.f);
}
