#pragma once
#include "shader.h"
#include "frustum.h"
#include <cstdint>

struct Renderer;
class TreeOcclusion {
public:
    void init(const char* base);
    void destroy();
    void reset();
    bool enabled() const { return shader.program!=0; }
    void add(int cell,const glm::vec3& lo,const glm::vec3& hi);
    void collect(const Renderer& r,const glm::vec3& eye);
    bool visible(int cell) const;
    void issue(const Renderer& r,const Frustum& fr,const glm::vec3& eye);
private:
    using Gen=void(APIENTRY*)(GLsizei,GLuint*);
    using Del=void(APIENTRY*)(GLsizei,const GLuint*);
    using Begin=void(APIENTRY*)(GLenum,GLuint);
    using End=void(APIENTRY*)(GLenum);
    using Get=void(APIENTRY*)(GLuint,GLenum,GLuint*);
    static constexpr int CELLS=64*64;
    struct Cell {
        glm::vec3 lo{1e9f},hi{-1e9f};
        uint32_t tested=0,answered=0,seen=0,epoch=0;
        int misses=0;
        bool used=false,pending=false;
    } cells[CELLS];
    GLuint queries[CELLS]{},vao=0;
    Shader shader;
    GLint locLo=-1,locHi=-1;
    Del del=nullptr; Begin begin=nullptr; End end=nullptr; Get get=nullptr;
    glm::mat4 lastView{1},lastProj{1};
    glm::vec3 lastEye{1e9f};
    uint32_t frame=0,epoch=0;
    int cursor=0,width=0,height=0;
    uint64_t issued=0,rejected=0;
};
