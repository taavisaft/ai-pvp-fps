#pragma once
#include "mesh.h"
#include "shader.h"
struct Renderer;
struct ImportedKar98 {
    Mesh parts[2][5];
    GLuint textures[5][3]{};
    Shader shader;
    bool init(const char* base);
    void draw(Renderer& r,const glm::mat4& mount,bool low,bool overlay);
    void destroy();
};
