#include "vegetation.h"
#include "renderer.h"
#include "map.h"
#include "texture.h"
#include <cstdio>
#include <array>
#include <algorithm>
#include "meadow_density.h"
#include "lobby_growth.h"

void Vegetation::initMeadowAtlas(const char* base) {
    char path[1024];
    snprintf(path,sizeof(path),"%stextures/meadow_atlas.png",base);
    meadowAtlas=loadTextureRGBA(path);
    if(!meadowAtlas) meadowAtlas=loadTextureRGBA("textures/meadow_atlas.png");
}

void Vegetation::prepareMeadow() {
    if (getenv("FPS_MEADOW_GPU")) for(auto& timer:meadowTimer) timer.init();
    const bool lobby = lobbyAssets();
    auto upload=[lobby](GLuint& vbo,GLuint& ebo,GLsizei& count,bool far) {
        std::vector<float> verts;
        std::vector<unsigned> indices;
        vegBuildTrainingMeadow(verts,indices,far,lobby);
        count=(GLsizei)indices.size();
        if(!vbo) glGenBuffers(1,&vbo);
        if(!ebo) glGenBuffers(1,&ebo);
        glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,verts.size()*sizeof(float),verts.data(),GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER,ebo);
        glBufferData(GL_ARRAY_BUFFER,indices.size()*sizeof(unsigned),indices.data(),GL_STATIC_DRAW);
    };
    if (!meadowVbo || meadowLobbyMesh!=lobby) {
        upload(meadowVbo,meadowEbo,meadowIdx,false);
        upload(meadowFarVbo,meadowFarEbo,meadowFarIdx,true);
        meadowLobbyMesh=lobby;
    }
    if (!meadowNearInstVbo) {
        glGenBuffers(1,&meadowNearInstVbo);
        glGenBuffers(1,&meadowDecInstVbo);
        glGenBuffers(1,&meadowFarInstVbo);
        meadowNearVao=vegMakeVAO(meadowVbo,meadowEbo,meadowNearInstVbo);
        meadowDecVao=vegMakeVAO(meadowVbo,meadowEbo,meadowDecInstVbo);
        meadowFarVao=vegMakeVAO(meadowFarVbo,meadowFarEbo,meadowFarInstVbo);
    }
    meadowEnabled=getenv("FPS_NOMEADOW")==nullptr;
    meadowSide = gMapId==MAP_WOLF ? MEADOW_SIDE : (gMapId==MAP_LOBBY ? 40 : 24);
    const size_t tileCount=size_t(meadowSide*meadowSide);
    meadowRanks.resize(tileCount);
    meadowDecoratedRanks.resize(tileCount);
    meadowData.resize(tileCount);
    meadowDecoratedData.resize(tileCount);
    for(size_t i=0;i<tileCount;++i) {
        GrassTile& t=meadowTiles[i];
        t.tx=t.tz=INT_MIN; t.count=0; t.decoratedCount=0;
    }
    meadowNearBuf.reserve(262144);
    meadowDecBuf.reserve(65536);
    meadowFarBuf.reserve(262144);
    printf("[meadow] %d reserved tiles (batched 3-draw), %d m draw\n",meadowSide*meadowSide,
           gMapId==MAP_WOLF ? 115 : (gMapId==MAP_LOBBY ? 90 : 50));
}

static void drawMeadowBatch(GLuint vao, GLuint vbo, GLsizei idxCount,
                            size_t firstIdx, const std::vector<float>& buf) {
    if (buf.empty()) return;
    const GLsizeiptr bytes = (GLsizeiptr)(buf.size() * sizeof(float));
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_STREAM_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, buf.data());
    glBindVertexArray(vao);
    glDrawElementsInstanced(GL_TRIANGLES, idxCount, GL_UNSIGNED_INT,
                            reinterpret_cast<const void*>(firstIdx * sizeof(unsigned)),
                            (GLsizei)(buf.size() / 8));
}

void Vegetation::drawMeadow(const Renderer& r, const Frustum& fr, const glm::vec3& eye) {
    if(!meadowEnabled) return;
    updateWorldGrass(eye);
    meadowNearBuf.clear();
    meadowDecBuf.clear();
    meadowFarBuf.clear();
    for(int iz=0;iz<meadowSide;++iz) for(int ix=0;ix<meadowSide;++ix) {
        const int slot=iz*meadowSide+ix;
        const GrassTile& t=meadowTiles[slot];
        if(!t.count || t.tx==INT_MIN) continue;
        glm::vec3 center(t.tx*5+2.5f,(t.minY+t.maxY)*.5f,t.tz*5+2.5f);
        float dx=fmaxf(fabsf(eye.x-center.x)-2.5f,0), dz=fmaxf(fabsf(eye.z-center.z)-2.5f,0);
        const float plantHeight=1.8f;
        if(!fr.aabbVisible(center,{4.0f,(t.maxY-t.minY)*.5f+plantHeight,4.0f})) continue;
        const float* ranks=meadowRanks[slot].data();
        float distance=sqrtf(dx*dx+dz*dz);
        float density=gMapId==MAP_WOLF  ? worldMeadowDensity(distance,100.0f,.045f)
                    : gMapId==MAP_LOBBY ? worldMeadowDensity(distance,80.0f,.035f)
                                        : worldMeadowDensity(distance);
        int count=(int)(std::lower_bound(ranks,ranks+t.count,density)-ranks);
        if(!count) continue;
        const float* src=meadowData[slot].data();
        if(dx*dx+dz*dz < 32*32) {
            meadowNearBuf.insert(meadowNearBuf.end(), src, src + count * 8);
            const float* decoratedRanks=meadowDecoratedRanks[slot].data();
            int decorated=(int)(std::lower_bound(decoratedRanks,decoratedRanks+t.decoratedCount,density)-decoratedRanks);
            if(decorated) {
                const float* decSrc=meadowDecoratedData[slot].data();
                meadowDecBuf.insert(meadowDecBuf.end(), decSrc, decSrc + decorated * 8);
            }
        }
        float farX=fabsf(eye.x-center.x)+2.5f, farZ=fabsf(eye.z-center.z)+2.5f;
        if(farX*farX+farZ*farZ > 18*18)
            meadowFarBuf.insert(meadowFarBuf.end(), src, src + count * 8);
    }
    if (meadowNearBuf.empty() && meadowDecBuf.empty() && meadowFarBuf.empty()) return;

    meadowSh.use();
    meadowSh.setMat4(meadowSh.locView, r.curView);
    meadowSh.setMat4(meadowSh.locProj, r.curProj);
    meadowSh.setVec3(meadowSh.locEye, eye);
    meadowSh.setFloat(meadowSh.locTime, r.frameTime);
    meadowSh.setMat4(meadowSh.locLightSpace, r.lightSpace);
    meadowSh.setVec3(meadowSh.locSunDir, r.sunDir);
    meadowSh.setVec3(meadowSh.locSunColor, r.sunColor);
    meadowSh.setVec3(meadowSh.locSkyZenith, r.skyZenith);
    meadowSh.setVec3(meadowSh.locSkyHorizon, r.skyHorizon);
    meadowSh.setVec3(meadowSh.locGroundAmb, r.groundAmbient);
    meadowSh.setFloat(meadowSh.locFogDist, r.fogDist);
    meadowSh.setFloat(meadowSh.locFogHeight, r.fogHeightAmt);
    meadowSh.setFloat(meadowSh.locCloud, r.cloudAmount);
    meadowSh.setFloat(meadowSh.locExposure, r.exposure);
    meadowSh.setFloat(meadowSh.locSaturation, r.saturation);
    meadowSh.setFloat(meadowSh.locHazeCool, r.hazeCool);
    meadowSh.setFloat(locGrassWind,gMapId==MAP_LOBBY ? .054f : .045f);
    meadowSh.setFloat(locGrassRange,gMapId==MAP_WOLF ? 125.0f : (gMapId==MAP_LOBBY ? 105.0f : 65.0f));
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D,meadowAtlas);
    glActiveTexture(GL_TEXTURE0);

    MeadowTimer& timer=meadowTimer[0];
    timer.begin();
    drawMeadowBatch(meadowNearVao, meadowNearInstVbo, TRAINING_BLADE_INDICES, 0, meadowNearBuf);
    drawMeadowBatch(meadowDecVao, meadowDecInstVbo, meadowIdx - TRAINING_BLADE_INDICES,
                    TRAINING_BLADE_INDICES, meadowDecBuf);
    drawMeadowBatch(meadowFarVao, meadowFarInstVbo, meadowFarIdx, 0, meadowFarBuf);
    glBindVertexArray(0);
    timer.end();
}

void Vegetation::destroyMeadow() {
    if(meadowAtlas) glDeleteTextures(1,&meadowAtlas);
    meadowAtlas=0;
    meadowTimer[0].destroy("lit"); meadowTimer[1].destroy("shadow");
    for(auto& t:meadowTiles) t=GrassTile{};
    GLuint vaos[]={meadowNearVao,meadowDecVao,meadowFarVao};
    for(GLuint v:vaos) if(v) glDeleteVertexArrays(1,&v);
    GLuint bufs[]={meadowNearInstVbo,meadowDecInstVbo,meadowFarInstVbo,
                   meadowFarVbo,meadowFarEbo,meadowVbo,meadowEbo};
    for(GLuint b:bufs) if(b) glDeleteBuffers(1,&b);
    meadowNearVao=meadowDecVao=meadowFarVao=0;
    meadowNearInstVbo=meadowDecInstVbo=meadowFarInstVbo=0;
    meadowFarVbo=meadowFarEbo=meadowVbo=meadowEbo=0;
}
