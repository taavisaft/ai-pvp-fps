#include "tree_occlusion.h"
#include "renderer.h"
#include <SDL.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <algorithm>

void TreeOcclusion::init(const char* base) {
    const char* flag=getenv("FPS_TREE_OCCLUSION");
    if(!flag || strcmp(flag,"1")!=0) return;
    auto gen=(Gen)SDL_GL_GetProcAddress("glGenQueries");
    del=(Del)SDL_GL_GetProcAddress("glDeleteQueries");
    begin=(Begin)SDL_GL_GetProcAddress("glBeginQuery");
    end=(End)SDL_GL_GetProcAddress("glEndQuery");
    get=(Get)SDL_GL_GetProcAddress("glGetQueryObjectuiv");
    if(!gen || !del || !begin || !end || !get) return;
    char vert[768],frag[768];
    snprintf(vert,sizeof(vert),"%sshaders/tree_occlusion.vert",base);
    snprintf(frag,sizeof(frag),"%sshaders/tree_occlusion.frag",base);
    if(!shader.load(vert,frag) &&
       !shader.load("shaders/tree_occlusion.vert","shaders/tree_occlusion.frag")) return;
    locLo=glGetUniformLocation(shader.program,"boundsLo");
    locHi=glGetUniformLocation(shader.program,"boundsHi");
    gen(CELLS,queries);
    glGenVertexArrays(1,&vao);
    printf("[occlusion] asynchronous tree groups enabled (offline only)\n");
}

void TreeOcclusion::destroy() {
    if(issued) printf("[occlusion] queries=%llu rejected_group_frames=%llu\n",
                     (unsigned long long)issued,(unsigned long long)rejected);
    if(queries[0] && del) del(CELLS,queries);
    for(auto& query:queries) query=0;
    if(vao) glDeleteVertexArrays(1,&vao);
    vao=0;
    shader.destroy();
}

void TreeOcclusion::reset() {
    ++epoch;
    for(auto& cell:cells) {
        // Keep in-flight queries pending until their old results are available.
        bool pending=cell.pending;
        cell=Cell{};
        cell.pending=pending;
    }
    lastEye=glm::vec3(1e9f);
}

void TreeOcclusion::add(int index,const glm::vec3& lo,const glm::vec3& hi) {
    if(!enabled()) return;
    auto& cell=cells[index];
    cell.used=true;
    cell.lo=glm::min(cell.lo,lo);
    cell.hi=glm::max(cell.hi,hi);
}

void TreeOcclusion::collect(const Renderer& r,const glm::vec3& eye) {
    ++frame;
    float rotation=0,projection=0;
    for(int c=0;c<4;++c) for(int row=0;row<4;++row) {
        if(c<3 && row<3) rotation=fmaxf(rotation,fabsf(r.curView[c][row]-lastView[c][row]));
        projection=fmaxf(projection,fabsf(r.curProj[c][row]-lastProj[c][row]));
    }
    // Stale visibility never survives a camera cut, zoom, resize or accumulated motion.
    bool changed=r.wireframe || glm::distance(eye,lastEye)>.35f || rotation>.006f || projection>.0001f ||
                 width!=r.fbW || height!=r.fbH;
    if(changed) {
        ++epoch; lastView=r.curView; lastProj=r.curProj; lastEye=eye;
        width=r.fbW; height=r.fbH;
        for(auto& cell:cells) { cell.misses=0; cell.seen=frame; }
    }
    for(int i=0;i<CELLS;++i) {
        auto& cell=cells[i];
        if(!cell.pending) continue;
        GLuint ready=0;
        get(queries[i],GL_QUERY_RESULT_AVAILABLE,&ready);
        if(!ready) continue;
        GLuint samples=1;
        get(queries[i],GL_QUERY_RESULT,&samples);
        cell.pending=false;
        if(cell.epoch!=epoch || frame-cell.tested>8) continue;
        cell.answered=cell.tested;
        if(samples) { cell.misses=0; cell.seen=frame; }
        else cell.misses=std::min(2,cell.misses+1);
    }
}

bool TreeOcclusion::visible(int index) const {
    const auto& cell=cells[index];
    return cell.epoch!=epoch || cell.misses<2 || frame-cell.seen<=3 || frame-cell.answered>8;
}

void TreeOcclusion::issue(const Renderer& r,const Frustum& fr,const glm::vec3& eye) {
    GLboolean color[4],depth;
    GLint program=0,oldVao=0;
    glGetBooleanv(GL_COLOR_WRITEMASK,color);
    glGetBooleanv(GL_DEPTH_WRITEMASK,&depth);
    glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&oldVao);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
    glDepthMask(GL_FALSE);
    shader.use();
    shader.setMat4(shader.locView,r.curView);
    shader.setMat4(shader.locProj,r.curProj);
    glBindVertexArray(vao);
    int count=0;
    for(int scanned=0;scanned<CELLS && count<128;++scanned) {
        int i=cursor; cursor=(cursor+1)%CELLS;
        auto& cell=cells[i];
        if(!cell.used || cell.pending) continue;
        glm::vec3 center=(cell.lo+cell.hi)*.5f,extent=(cell.hi-cell.lo)*.5f;
        glm::vec3 distance=glm::max(glm::abs(eye-center)-extent,glm::vec3(0));
        // Avoid enclosing the eye/near plane; focus queries on nearby forest.
        if(glm::length(distance)<2 || glm::length(distance)>250 || !fr.aabbVisible(center,extent)) continue;
        if(!visible(i)) ++rejected;
        shader.setVec3(locLo,cell.lo);
        shader.setVec3(locHi,cell.hi);
        begin(GL_ANY_SAMPLES_PASSED,queries[i]);
        glDrawArrays(GL_TRIANGLES,0,36);
        end(GL_ANY_SAMPLES_PASSED);
        cell.pending=true; cell.tested=frame; cell.epoch=epoch;
        ++count; ++issued;
    }
    glBindVertexArray((GLuint)oldVao);
    glUseProgram((GLuint)program);
    glDepthMask(depth);
    glColorMask(color[0],color[1],color[2],color[3]);
}
