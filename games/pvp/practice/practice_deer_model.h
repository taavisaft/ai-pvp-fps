#pragma once
#include "mesh.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <cstdio>
#include <cstdint>
#include <vector>

struct Renderer;

class PracticeDeerModel {
public:
    static constexpr int BoneCount = 16;
    using Span = std::array<glm::vec3, 2>;
    using Rig = std::array<Span, BoneCount>;

    bool init();
    void destroy();
    bool available() const { return mesh.vao != 0; }
    void draw(Renderer& renderer, const Rig& pose, glm::vec3 side, float time, float graze);

private:
    struct Vertex {
        float position[3], normal[3], uv[2], weight[4];
        uint8_t bone[4];
    };
    struct Surface { GLuint texture = 0; uint32_t count = 0; };

    bool load(const char* path);
    static constexpr int FaceBones = 3;
    using FaceFrame = std::array<glm::quat, FaceBones>;
    bool loadFace(FILE* file);
    bool deform(const Rig& pose, glm::vec3 side, float time, float graze);
    Mesh mesh;
    Rig bind{}, lastPose{};
    glm::vec3 lastSide{0};
    float lastTime = 0, lastGraze = 0;
    bool uploaded = false;
    std::array<Surface, 4> surfaces{};
    std::vector<Vertex> vertices;
    std::vector<float> deformed;
    std::array<glm::vec3, FaceBones> facePivots{};
    std::array<std::vector<FaceFrame>, 2> faceClips;
};
