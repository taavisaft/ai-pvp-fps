#pragma once
#include "game.h"
#include "terrain.h"

struct PoseStudy {
    int mode=0;
    float time=0;
    void next() { mode=(mode+1)%5;time=0; }
    bool unarmed() const { return mode==1; }
    const char* name() const {
        static const char* names[]={nullptr,"UNARMED WALK","RIFLE WALK","RIFLE AIM","CROUCH WALK"};
        return names[mode];
    }
    void update(Player& p,glm::vec3 origin,float dt) {
        if(!mode) return;
        time+=dt;
        float speed=mode==4 ? .8f : 1.5f;
        float angle=mode==3 ? 0 : time*speed/3;
        p.pos=origin+glm::vec3(3*sinf(angle),0,3-3*cosf(angle));
        p.pos.y=terrainHeight(p.pos.x,p.pos.z);
        p.yaw=glm::degrees(angle);p.pitch=0;p.lean=0;
        p.weaponId=WEP_KAR98;p.ads=mode==2 || mode==3;
        p.crouched=mode==4;p.velY=0;
    }
};
