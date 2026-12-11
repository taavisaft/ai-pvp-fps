#pragma once
#include "mesh.h"
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <vector>

struct Renderer;

// CPU-skinned animal mesh driven by bone spans from procedural joints (no clips).
// Each bone maps its rest span onto the posed span; its `side` fixes the roll.
class SkinnedAnimalModel {
public:
    static constexpr int MaxBones = 32;
    using Span = std::array<glm::vec3, 2>;

    bool init(const char* name);    // models/textures/<name>/<name>.bin + .png
    void destroy();
    bool available() const { return mesh.vao != 0; }
    int boneCount() const { return bones; }
    const Span& rest(int bone) const { return bind[bone]; }
    // pose: boneCount() spans in world space; side: per bone, toward that bone's left.
    void draw(Renderer& renderer, const Span* pose, const glm::vec3* side);

private:
    struct Vertex {
        float position[3], normal[3], uv[2], weight[4];
        uint8_t bone[4];
    };
    bool load(const char* folder, const char* name);
    void deform(const Span* pose, const glm::vec3* side);

    Mesh mesh;
    GLuint texture = 0;
    GLuint normalTex = 0;
    GLuint ormTex = 0;
    int bones = 0;
    std::array<Span, MaxBones> bind{}, lastPose{};
    std::array<glm::vec3, MaxBones> lastSide{};
    std::vector<Vertex> vertices;
    std::vector<float> deformed;
    uint32_t indexCount = 0;
    bool uploaded = false;
};
