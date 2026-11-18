#include "anatomy_mesh.h"
#include "renderer.h"
#include <vector>
#include <cmath>

namespace {
struct Builder {
    std::vector<float> v;
    std::vector<unsigned> idx;
    int sides,rings;
    void quad(glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 outward,glm::vec3 color) {
        glm::vec3 n=glm::normalize(glm::cross(b-a,c-a));
        if(glm::dot(n,outward)<0) { auto swap=b;b=d;d=swap;n=-n; }
        unsigned first=unsigned(v.size()/10);
        for(auto p:{a,b,c,d}) v.insert(v.end(),{p.x,p.y,p.z,n.x,n.y,n.z,color.r,color.g,color.b,.025f});
        idx.insert(idx.end(),{first,first+1,first+2,first,first+2,first+3});
    }
    void tapered(glm::vec2 base,glm::vec2 top,glm::vec3 color,float height=1) {
        const glm::vec2 corners[]={{1,-.65f},{.65f,-1},{-.65f,-1},{-1,-.65f},
                                  {-1,.65f},{-.65f,1},{.65f,1},{1,.65f}};
        glm::vec3 low[8],high[8];
        for(int i=0;i<8;++i) {
            low[i]={corners[i].x*base.x,-height*.5f,corners[i].y*base.y};
            high[i]={corners[i].x*top.x,height*.5f,corners[i].y*top.y};
        }
        for(int i=0;i<8;++i) {
            int j=(i+1)%8;
            quad(low[i],low[j],high[j],high[i],glm::vec3(corners[i].x,0,corners[i].y),color);
            quad({0,-height*.5f,0},low[i],low[j],{0,-height*.5f,0},{0,-1,0},color);
            quad({0,height*.5f,0},high[i],high[j],{0,height*.5f,0},{0,1,0},color);
        }
    }
    void ellipsoid(glm::vec3 center,glm::vec3 radius,glm::vec3 color) {
        unsigned first=unsigned(v.size()/10);
        for(int y=0;y<=rings;++y) {
            float latitude=-1.5707963f+3.14159265f*y/rings;
            for(int x=0;x<=sides;++x) {
                float a=6.2831853f*x/sides;
                glm::vec3 unit(cosf(latitude)*cosf(a),sinf(latitude),cosf(latitude)*sinf(a));
                glm::vec3 p=center+unit*radius,n=glm::normalize(unit/radius);
                v.insert(v.end(),{p.x,p.y,p.z,n.x,n.y,n.z,color.r,color.g,color.b,.025f});
            }
        }
        for(int y=0;y<rings;++y) for(int x=0;x<sides;++x) {
            unsigned a=first+y*(sides+1)+x,b=a+sides+1;
            idx.insert(idx.end(),{a,b,a+1,a+1,b,b+1});
        }
    }
};
}

bool buildAnatomyMesh(Mesh& mesh,int part,bool low) {
    Builder b{{},{},low ? 10 : 20,low ? 8 : 14};
    const glm::vec3 muscle(.32f,.34f,.36f),bone(.39f,.40f,.40f),dark(.085f,.09f,.095f);
    auto form=[&](glm::vec3 p,glm::vec3 r,glm::vec3 c) { b.ellipsoid(p,r,c); };
    switch(part) {
    case Renderer::PART_TORSO:
        b.tapered({.43f,.38f},{.60f,.47f},muscle);
        break;
    case Renderer::PART_PELVIS:
        b.tapered({.48f,.43f},{.43f,.38f},muscle*.92f,1.2f);
        break;
    case Renderer::PART_HEAD:
        b.tapered({.32f,.32f},{.39f,.38f},muscle);
        form({0,-.03f,.38f},{.045f,.10f,.075f},bone);
        for(float side:{-1.0f,1.0f}) {
            form({side*.41f,-.02f,0},{.075f,.16f,.10f},bone);
            form({side*.16f,.08f,.374f},{.085f,.035f,.042f},dark);
        }
        break;
    case Renderer::PART_NECK:
        form({0,0,0},{.42f,.60f,.40f},muscle);
        break;
    case Renderer::PART_ARM:
        b.tapered({.47f,.43f},{.33f,.33f},muscle);
        form({0,-.43f,0},{.40f,.12f,.40f},bone);
        form({0,.40f,0},{.32f,.13f,.32f},bone);
        break;
    case Renderer::PART_FOREARM:
        b.tapered({.40f,.38f},{.25f,.26f},muscle);
        form({0,.43f,0},{.25f,.10f,.25f},bone);
        break;
    case Renderer::PART_LEG:
        b.tapered({.48f,.46f},{.32f,.33f},muscle);
        form({0,.42f,.12f},{.31f,.12f,.30f},bone);
        break;
    case Renderer::PART_SHIN:
        b.tapered({.35f,.38f},{.23f,.24f},muscle);
        form({0,.43f,0},{.23f,.10f,.23f},bone);
        break;
    case Renderer::PART_FOOT:
        b.tapered({.42f,.20f},{.38f,.20f},muscle*.9f);
        break;
    case Renderer::PART_HAND:
        form({0,0,-.08f},{.34f,.43f,.28f},muscle);
        for(int finger=0;finger<4;++finger)
            form({-.27f+finger*.18f,-.10f,.19f},{.105f,.29f,.20f},bone);
        form({-.36f,.16f,.06f},{.14f,.21f,.16f},bone);
        break;
    default:return false;
    }
    return mesh.create(b.v.data(),b.v.size(),b.idx.data(),b.idx.size(),true,false,true);
}
