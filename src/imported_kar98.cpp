#include "imported_kar98.h"
#include "renderer.h"
#include "texture.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>

static bool loadParts(Mesh* parts,const char* path) {
    FILE* file=fopen(path,"rb");
    if(!file) return false;
    char magic[4]; uint32_t count=0; bool seen[5]{};
    bool ok=fread(magic,1,4,file)==4 && !memcmp(magic,"KAR1",4) &&
            fread(&count,4,1,file)==1 && count==5;
    for(uint32_t i=0;ok && i<count;++i) {
        uint32_t material=0,vertices=0,indices=0;
        ok=fread(&material,4,1,file)==1 && fread(&vertices,4,1,file)==1 &&
           fread(&indices,4,1,file)==1 && material<5 && vertices>0 && vertices<100000 &&
           indices>0 && indices<300000 && indices%3==0;
        if(!ok || seen[material]) { ok=false; break; }
        seen[material]=true;
        std::vector<float> v(size_t(vertices)*8);
        std::vector<unsigned> idx(indices);
        ok=fread(v.data(),sizeof(float),v.size(),file)==v.size() &&
           fread(idx.data(),sizeof(unsigned),idx.size(),file)==idx.size();
        for(float value:v) if(!std::isfinite(value)) ok=false;
        for(unsigned index:idx) if(index>=vertices) ok=false;
        if(ok) ok=parts[material].create(v.data(),v.size(),idx.data(),idx.size(),true,true);
    }
    fclose(file); return ok;
}

bool ImportedKar98::init(const char* base) {
    char path[1024],vert[1024],frag[1024];
    for(int lod=0;lod<2;++lod) {
        snprintf(path,sizeof(path),"%stextures/weapons/kar98/%s.bin",base,lod ? "far" : "near");
        if(!loadParts(parts[lod],path)) return false;
    }
    const char* names[]={"base","normal","surface"};
    for(int part=0;part<5;++part) for(int map=0;map<3;++map) {
        snprintf(path,sizeof(path),"%stextures/weapons/kar98/%d_%s.png",base,part,names[map]);
        textures[part][map]=loadTexture(path);
        if(!textures[part][map]) return false;
    }
    snprintf(vert,sizeof(vert),"%sshaders/basic.vert",base);
    snprintf(frag,sizeof(frag),"%sshaders/weapon.frag",base);
    if(!shader.load(vert,frag)) return false;
    shader.use(); shader.setInt(shader.locDiffuse,0); shader.setInt(shader.locRockMap,2);
    shader.setInt(shader.locDirtMap,3); shader.setInt(shader.locShadowMap,1);
    int near=0,far=0;
    for(int i=0;i<5;++i) { near+=parts[0][i].indexCount/3; far+=parts[1][i].indexCount/3; }
    printf("[kar98] imported: %d near / %d far triangles\n",near,far);
    return true;
}

void ImportedKar98::draw(Renderer& r,const glm::mat4& mount,bool low,bool overlay) {
    bool depth=r.active==&r.depthShader;
    Shader& sh=depth ? *r.active : shader;
    sh.use();
    if(!depth) {
        sh.setMat4(sh.locView,r.curView); sh.setMat4(sh.locProj,r.curProj);
        sh.setMat4(sh.locLightSpace,r.lightSpace);
        sh.setVec3(sh.locEye,glm::vec3(glm::inverse(r.curView)[3]));
        sh.setVec3(sh.locSunDir,r.sunDir); sh.setVec3(sh.locSunColor,r.sunColor);
        sh.setVec3(sh.locSkyZenith,r.skyZenith); sh.setVec3(sh.locSkyHorizon,r.skyHorizon);
        sh.setVec3(sh.locGroundAmb,r.groundAmbient); sh.setFloat(sh.locExposure,r.exposure);
        sh.setFloat(sh.locSaturation,r.saturation); sh.setFloat(sh.locFogDist,r.fogDist);
        sh.setFloat(sh.locFogHeight,r.fogHeightAmt); sh.setInt(sh.locUseShadow,overlay ? 0 : 1);
        sh.setInt(sh.locUseTex,1);
    }
    sh.setMat4(sh.locModel,mount);
    for(int part=0;part<5;++part) {
        if(!depth) {
            const GLenum units[]={GL_TEXTURE0,GL_TEXTURE2,GL_TEXTURE3};
            for(int map=0;map<3;++map) {
                glActiveTexture(units[map]); glBindTexture(GL_TEXTURE_2D,textures[part][map]);
            }
        }
        parts[low ? 1 : 0][part].draw();
    }
    glActiveTexture(GL_TEXTURE0); r.active->use();
}

void ImportedKar98::destroy() {
    for(auto& lod:parts) for(auto& part:lod) part.destroy();
    for(auto& part:textures) for(auto& tex:part) { if(tex) glDeleteTextures(1,&tex); tex=0; }
    shader.destroy();
}
