#pragma once
#include "terrain.h"

struct FootStep {
    glm::vec3 point{0},start{0},goal{0};
    glm::vec3 forward{0,0,1},startForward{0,0,1},goalForward{0,0,1};
    float age=0,duration=.25f;
    bool moving=false,wasSwing=false;
};
struct FootPlants {
    FootStep feet[2];
    bool valid=false;
    glm::vec3 previousBody{0};

    void update(glm::vec3 body,glm::vec3 velocity,float yaw,float phase,float cycle,
                float run,float crouch,float dt,bool airborne) {
        float speed=glm::length(velocity);
        float angle=glm::radians(yaw);
        glm::vec3 left(sinf(angle),0,-cosf(angle));
        glm::vec3 forward(cosf(angle),0,sinf(angle));
        glm::vec3 direction=speed>.05f ? velocity/speed : forward;
        if(!valid || glm::length(body-previousBody)>2 || airborne) {
            for(int side=0;side<2;++side) {
                auto& f=feet[side];f=FootStep{};
                f.point=body+left*(side ? -.10f : .10f);
                f.point.y=terrainHeight(f.point.x,f.point.z)+.025f;
                f.forward=forward;
            }
            valid=!airborne;
        }
        previousBody=body;
        if(!valid) return;
        float stance=glm::mix(.54f,.34f,run);
        float lat = speed > .05f ? fabsf(glm::dot(direction, left)) : 0.0f;
        float stride = cycle * .5f * stance * glm::mix(1.0f, 0.22f, lat);
        float hipHalf = glm::mix(0.11f, 0.14f, lat);
        for(int side=0;side<2;++side) {
            FootStep& f=feet[side];
            float c=phase/6.2831853f+side*.5f;c-=floorf(c);
            bool swing=c>=stance;
            glm::vec3 home=body+left*(side ? -hipHalf : hipHalf);
            home.y=terrainHeight(home.x,home.z)+.025f;
            float latLag = fabsf(glm::dot(home - f.point, left));
            bool overSplit = speed > .15f && lat > .5f && latLag > .34f && !feet[1 - side].moving;
            bool settle=speed<.15f && glm::length(glm::vec2(home.x-f.point.x,home.z-f.point.z))>.08f;
            if(!f.moving && ((speed>.15f && ((swing && !f.wasSwing) || overSplit)) ||
               (settle && !feet[1-side].moving))) {
                f.start=f.point;
                f.startForward=f.forward;f.goalForward=forward;
                f.duration=speed>.15f ? glm::clamp((1-c)*cycle/speed,.09f,.45f) : .22f;
                f.goal=speed>.15f ? home + velocity * f.duration + direction * stride : home;
                f.goal.y=terrainHeight(f.goal.x,f.goal.z)+.025f;
                f.age=0;f.moving=true;
            }
            f.wasSwing=swing;
            if(f.moving) {
                f.age+=dt;
                float t=glm::clamp(f.age/f.duration,0.0f,1.0f);
                float smooth=t*t*t*(10+t*(-15+6*t));
                f.point=glm::mix(f.start,f.goal,smooth);
                glm::vec3 facing=glm::mix(f.startForward,f.goalForward,smooth);
                f.forward=glm::length(facing)>.001f ? glm::normalize(facing) : f.goalForward;
                float lift=glm::mix(.085f,.16f,run)*glm::mix(1.0f,.65f,crouch);
                f.point.y=fmaxf(f.point.y,terrainHeight(f.point.x,f.point.z)+.025f)+sinf(t*3.14159265f)*lift;
                if(t>=1) { f.point=f.goal;f.moving=false; }
            }
        }
    }
};
