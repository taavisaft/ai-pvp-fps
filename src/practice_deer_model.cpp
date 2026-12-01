#include "practice_deer_model.h"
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
    if (glm::dot(across, across) < .0001f) {
        glm::vec3 fallback = fabsf(axis.y) < .8f ? glm::vec3(0, 1, 0) : glm::vec3(0, 0, 1);
        across = fallback - axis * glm::dot(fallback, axis);
    }
    across = glm::normalize(across);
    return {across, axis, glm::cross(across, axis)};
}

template<class T>
bool readFile(FILE* file, T* out, size_t count) {
    return fread(out, sizeof(T), count, file) == count;
}

bool readRig(FILE* file, PracticeDeerModel::Rig& rig) {
    for (auto& span : rig) {
        for (glm::vec3& p : span) {
            float xyz[3];
            if (!readFile(file, xyz, 3)) return false;
            p = {xyz[0], xyz[1], xyz[2]};
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
        }
        if (glm::distance(span[0], span[1]) < .01f) return false;
    }
    return true;
}
}

bool PracticeDeerModel::init() {
    if (load("textures/deer") || load("models/textures/deer")) return true;
    std::fprintf(stderr, "[deer] Model unavailable, using debug skeleton\n");
    return false;
}

bool PracticeDeerModel::load(const char* path) {
    char filename[128];
    snprintf(filename, sizeof(filename), "%s/deer.bin", path);
    FILE* file = fopen(filename, "rb");
    if (!file) return false;

    static_assert(sizeof(Vertex) == 52, "Unexpected deer vertex layout");
    struct Header { char magic[4]; uint32_t vertices, indices, counts[4]; } header{};
    bool valid = readFile(file, &header, 1) && memcmp(header.magic, "DER2", 4) == 0 &&
                 header.vertices > 0 && header.vertices <= 32000 &&
                 header.indices > 0 && header.indices <= 96000;
    uint64_t total = 0;
    for (uint32_t count : header.counts) {
        total += count;
        valid &= count > 0 && count % 3 == 0;
    }
    valid = valid && total == header.indices && readRig(file, bind) && loadFace(file);
    std::vector<unsigned> indices;
    if (valid) {
        vertices.resize(header.vertices);
        indices.resize(header.indices);
        valid = readFile(file, vertices.data(), vertices.size()) &&
                readFile(file, indices.data(), indices.size()) && fgetc(file) == EOF;
    }
    fclose(file);
    for (unsigned index : indices) valid &= index < vertices.size();
    for (const Vertex& vertex : vertices) {
        float weight = 0;
        for (int i = 0; i < 4; ++i) {
            valid &= vertex.bone[i] < BoneCount + FaceBones && vertex.weight[i] >= 0.f;
            weight += vertex.weight[i];
        }
        valid &= fabsf(weight - 1.f) < .001f;
        for (float value : vertex.position) valid &= std::isfinite(value);
        for (float value : vertex.normal) valid &= std::isfinite(value);
        for (float value : vertex.uv) valid &= std::isfinite(value);
    }
    if (!valid) {
        destroy();
        return false;
    }

    constexpr const char* maps[] = {"body", "head", "mouth", "antlers"};
    for (size_t i = 0; i < surfaces.size(); ++i) {
        snprintf(filename, sizeof(filename), "%s/%s.png", path, maps[i]);
        surfaces[i] = {loadTexture(filename), header.counts[i]};
        if (!surfaces[i].texture) {
            destroy();
            return false;
        }
    }

    deformed.resize(vertices.size() * 8);
    if (!mesh.create(deformed.data(), deformed.size(), indices.data(), indices.size(), true, true)) {
        destroy();
        return false;
    }
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, deformed.size() * sizeof(float), nullptr, GL_STREAM_DRAW);
    return true;
}

void PracticeDeerModel::destroy() {
    mesh.destroy();
    for (Surface& surface : surfaces) {
        if (surface.texture) glDeleteTextures(1, &surface.texture);
        surface = {};
    }
    vertices.clear();
    deformed.clear();
    for (auto& clip : faceClips) clip.clear();
    uploaded = false;
}

bool PracticeDeerModel::loadFace(FILE* file) {
    for (glm::vec3& pivot : facePivots) {
        float xyz[3];
        if (!readFile(file, xyz, 3)) return false;
        pivot = {xyz[0], xyz[1], xyz[2]};
        if (!std::isfinite(pivot.x + pivot.y + pivot.z)) return false;
    }
    for (auto& clip : faceClips) {
        uint32_t count;
        if (!readFile(file, &count, 1) || count < 2 || count > 3000) return false;
        clip.resize(count);
        for (FaceFrame& frame : clip) {
            for (glm::quat& joint : frame) {
                float wxyz[4];
                if (!readFile(file, wxyz, 4)) return false;
                joint = {wxyz[0], wxyz[1], wxyz[2], wxyz[3]};
                if (!(fabsf(glm::dot(joint, joint) - 1.f) < .01f)) return false;
            }
        }
    }
    return true;
}

bool PracticeDeerModel::deform(const Rig& pose, glm::vec3 side, float time, float graze) {
    if (uploaded && pose == lastPose && side == lastSide && time == lastTime && graze == lastGraze)
        return false;
    struct Transform { glm::mat3 linear, normal; glm::vec3 offset; };
    std::array<Transform, BoneCount + FaceBones> bones;
    for (int i = 0; i < BoneCount; ++i) {
        glm::vec3 rest = bind[i][1] - bind[i][0];
        glm::vec3 posed = pose[i][1] - pose[i][0];
        float length = glm::length(posed);
        if (length < .001f) posed = rest;
        glm::mat3 from = basis(rest, {1, 0, 0});
        glm::mat3 to = basis(posed, side);
        // Keep the head and antlers rigid while matching limb joint endpoints.
        if (i != 3) to[1] *= glm::clamp(length / glm::length(rest), .3f, 2.5f);
        glm::mat3 linear = to * glm::transpose(from);
        bones[i] = {linear, glm::inverseTranspose(linear), pose[i][0] - linear * bind[i][0]};
    }
    const Transform& head = bones[3];
    auto sample = [&](int clipIndex, int joint) {
        const auto& clip = faceClips[clipIndex];
        float frame = fmodf(time * 30.f, float(clip.size()));
        size_t index = size_t(frame);
        return glm::slerp(clip[index][joint], clip[(index + 1) % clip.size()][joint], frame - float(index));
    };
    for (int i = 0; i < FaceBones; ++i) {
        glm::quat delta = glm::slerp(sample(0, i), sample(1, i), graze);
        glm::mat3 motion = head.linear * glm::mat3_cast(delta);
        glm::vec3 pivot = facePivots[i];
        bones[BoneCount + i] = {motion, motion, head.offset + (head.linear - motion) * pivot};
    }
    for (size_t i = 0; i < vertices.size(); ++i) {
        const Vertex& v = vertices[i];
        glm::vec3 p(v.position[0], v.position[1], v.position[2]);
        glm::vec3 n(v.normal[0], v.normal[1], v.normal[2]);
        glm::vec3 position(0), normal(0);
        for (int j = 0; j < 4 && v.weight[j] > 0; ++j) {
            const Transform& b = bones[v.bone[j]];
            position += (b.linear * p + b.offset) * v.weight[j];
            normal += b.normal * n * v.weight[j];
        }
        float* out = &deformed[i * 8];
        out[0] = position.x; out[1] = position.y; out[2] = position.z;
        out[3] = normal.x; out[4] = normal.y; out[5] = normal.z;
        out[6] = v.uv[0]; out[7] = v.uv[1];
    }
    lastPose = pose;
    lastSide = side;
    lastTime = time;
    lastGraze = graze;
    return true;
}

void PracticeDeerModel::draw(Renderer& renderer, const Rig& pose, glm::vec3 side, float time, float graze) {
    if (deform(pose, side, time, graze)) {
        glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
        glBufferData(GL_ARRAY_BUFFER, deformed.size() * sizeof(float), nullptr, GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, deformed.size() * sizeof(float), deformed.data());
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
    shader.setFloat(shader.locSpec, .035f);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(mesh.vao);
    uintptr_t offset = 0;
    for (const Surface& surface : surfaces) {
        glBindTexture(GL_TEXTURE_2D, surface.texture);
        glDrawElements(GL_TRIANGLES, surface.count, GL_UNSIGNED_INT, reinterpret_cast<const void*>(offset));
        offset += surface.count * sizeof(unsigned);
    }
    shader.setInt(shader.locUseFacade, 0);
    shader.setInt(shader.locHasNormal, 0);
    shader.setFloat(shader.locSpec, 0.f);
}
