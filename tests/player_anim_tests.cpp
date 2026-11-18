#include "player_anim.h"
#include "playerpose.h"
#include "map.h"
#include "pose_study.h"
#include <initializer_list>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (0)

static bool finitePose(const PoseBox* boxes, int n) {
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r)
            if (!std::isfinite(boxes[i].M[c][r])) return false;
    return n > 0;
}

int main() {
    setMap(MAP_LOBBY);
    const float dt = 1.0f / 60.0f;
    PlayerAnimState still;
    glm::vec3 origin(0.0f, terrainHeight(0, 0), 0.0f);
    for (int i = 0; i < 180; ++i) still.update(origin, false, 0.0f, dt);
    CHECK(still.pose.amp < 0.01f && still.pose.run < 0.01f);
    CHECK(still.pose.idleT > 2.9f && still.pose.airT < 0.0f && still.pose.landT < 0.0f);

    PlayerAnimState walker;
    const float walkingSpeed=1.5f;
    glm::vec3 p = origin;
    float lastPhase = 0.0f;
    for (int i = 0; i < 120; ++i) {
        p.x += walkingSpeed * dt; p.y = terrainHeight(p.x, p.z);
        walker.update(p, false, 0.0f, dt);
        CHECK(walker.pose.phase >= lastPhase);
        lastPhase = walker.pose.phase;
    }
    CHECK(walker.pose.amp > 0.95f && walker.pose.run < 0.05f && walker.pose.idleT == 0.0f);
    CHECK(fabsf(walker.speed - walkingSpeed) < 0.2f);
    CHECK(walker.pose.move.x>.99f && fabsf(walker.pose.move.z)<.001f);
    float walkRate = walker.pose.phase;
    p.x += walkingSpeed * dt; p.y = terrainHeight(p.x, p.z);
    walker.update(p, false, 0.0f, dt);
    walkRate = walker.pose.phase - walkRate;
    CHECK(fabsf(walkRate - walkingSpeed * 6.2831853f / WALK_CYCLE_M * dt) < 1e-3f);

    PlayerAnimState runner;
    p = origin;
    for (int i = 0; i < 240; ++i) {
        p.x += SPRINT_SPEED * dt; p.y = terrainHeight(p.x, p.z);
        runner.update(p, false, 0.0f, dt);
    }
    CHECK(runner.pose.run > 0.95f);

    PlayerAnimState jumper;
    for (int i = 0; i < 30; ++i) jumper.update(origin, false, 0.0f, dt);
    for (int i = 0; i < 20; ++i) jumper.update(origin + glm::vec3(0, 0.3f, 0), true, 1.0f, dt);
    CHECK(jumper.pose.airT > 0.3f && jumper.pose.landT < 0.0f);
    jumper.update(origin, false, 0.0f, dt);
    CHECK(jumper.pose.airT < 0.0f && jumper.pose.landT >= 0.0f);
    for (int i = 0; i < 30; ++i) jumper.update(origin, false, 0.0f, dt);
    CHECK(jumper.pose.landT < 0.0f);

    PoseBox rest[MAX_POSE_BOXES], animated[MAX_POSE_BOXES];
    int restCount = buildPlayerPose(origin, 90.0f, 0.0f, 0.0f, WEP_UZI, 0.0f, 0.0f, 0.0f, 0.0f, rest);
    for (float crouch : {0.0f, 1.0f}) for (float phase = 0.0f; phase < 6.3f; phase += 0.7f) {
        PoseAnim a; a.phase = phase; a.amp = 1.0f; a.run = crouch > 0.5f ? 0.0f : 1.0f; a.idleT = 0.0f;
        int n = buildPlayerPose(origin, 90.0f, 0.0f, 0.0f, WEP_UZI, crouch, 0.0f, phase, 1.0f, animated, &a);
        CHECK(n == restCount && finitePose(animated, n));
        for (int i = 0; i < n; ++i) {
            if (animated[i].part != POSE_FOOT) continue;
            float footY = animated[i].M[3][1];
            CHECK(footY > origin.y - 0.05f && footY < origin.y + 0.45f);
        }
    }
    PoseAnim air; air.airT = 0.4f; air.velY = 2.0f;
    int n = buildPlayerPose(origin + glm::vec3(0, 0.5f, 0), 90.0f, 0.0f, 0.0f, WEP_UZI, 0.0f, 0.0f, 0.0f, 0.0f, animated, &air);
    CHECK(finitePose(animated, n));
    for (float pitch : {-40.0f, 0.0f, 35.0f}) for (float lean : {-1.0f, 0.0f, 1.0f}) {
        PoseAnim aim;
        int count = buildPlayerPose(origin, 123.0f, pitch, lean, WEP_UZI, 0.0f, 1.0f, 0.0f, 0.0f, animated, &aim);
        glm::vec3 eye = playerEye(origin, 123.0f, lean, 0.0f);
        float yr = glm::radians(123.0f), pr = glm::radians(pitch);
        glm::vec3 front(cosf(yr) * cosf(pr), sinf(pr), sinf(yr) * cosf(pr));
        bool found = false;
        for (int i = 0; i < count; ++i) {
            if (animated[i].part != POSE_GUN_METAL) continue;
            glm::mat4 hold = glm::translate(animated[i].M, glm::vec3(0, -.02f, -.16f));
            glm::vec3 sight = glm::vec3(hold * glm::vec4(0, 0.11f, 0.06f, 1));
            CHECK(glm::length(sight - (eye + front * 0.32f)) < 0.01f);
            found = true;
        }
        CHECK(found);
    }
    for(int scenario=0;scenario<7;++scenario) {
        float speed=scenario==1 ? 3.0f : scenario==2 ? 5.0f : 1.5f;
        PlayerAnimState gait;
        glm::vec3 base=scenario==3 ? glm::vec3(-480,0,400) : origin;
        glm::vec3 position=base;
        float contactError=0,slip=0,rotationSlip=0;
        glm::vec3 old[2]{},oldForward[2]{};bool planted[2]{};
        for(int frame=0;frame<300;++frame) {
            float yaw=scenario==5 ? 90 : scenario==6 ? 180 : 0;
            if(scenario==4) {
                float angle=(frame+1)*speed*dt/3;
                position=base+glm::vec3(3*cosf(angle),0,3*sinf(angle));
                yaw=glm::degrees(angle)+90;
            } else position.x+=speed*dt;
            position.y=terrainHeight(position.x,position.z);
            gait.update(position,false,0,dt,0,yaw);gait.pose.unarmed=true;
            PoseBox body[MAX_POSE_BOXES];
            int count=buildPlayerPose(position,yaw,0,0,WEP_KAR98,0,0,gait.pose.phase,gait.pose.amp,body,&gait.pose);
            int leg=0;
            for(int i=0;i<count;++i) if(body[i].part==POSE_LEG) {
                if(leg%2 && frame>60 && !gait.plants.feet[leg/2].moving) {
                    glm::vec3 ankle=glm::vec3(body[i].M[3])+glm::vec3(body[i].M[1])*body[i].half.y;
                    contactError=fmaxf(contactError,glm::length(ankle-gait.pose.feet[leg/2]));
                }
                ++leg;
            }
            for(int side=0;side<2;++side) {
                bool down=!gait.plants.feet[side].moving;
                if(frame>60 && down && planted[side]) {
                    slip=fmaxf(slip,glm::length(gait.pose.feet[side]-old[side]));
                    rotationSlip=fmaxf(rotationSlip,glm::length(gait.pose.footForward[side]-oldForward[side]));
                }
                old[side]=gait.pose.feet[side];oldForward[side]=gait.pose.footForward[side];planted[side]=down;
            }
        }
        printf("gait %d %.1fm/s: planted slip %.4fm, ankle error %.4fm\n",scenario,speed,slip,contactError);
        CHECK(slip<.001f);CHECK(rotationSlip<.001f);CHECK(contactError<.01f);
    }
    PoseBox plain[MAX_POSE_BOXES];
    for(float yaw:{0.0f,90.0f,231.0f}) for(float pitch:{-40.0f,0.0f,35.0f})
        for(float ads:{0.0f,.5f,1.0f}) {
            PoseAnim pose;
            int count=buildPlayerPose(origin,yaw,pitch,0,WEP_KAR98,0,ads,0,0,animated,&pose);
            glm::vec3 expected(cosf(glm::radians(yaw))*cosf(glm::radians(pitch)),
                               sinf(glm::radians(pitch)),sinf(glm::radians(yaw))*cosf(glm::radians(pitch)));
            glm::mat4 held(1),head(1); int hand=0;
            for(int i=0;i<count;++i) {
                if(animated[i].part==POSE_GUN_METAL) {
                    glm::mat4 hold=weaponHoldFromProxy(animated[i].M,WEP_KAR98);
                    held=hold;
                    CHECK(glm::dot(glm::normalize(glm::vec3(hold[2])),expected)>.9999f);
                    CHECK(glm::length(glm::vec3((hold*glm::vec4(0,0,.24f,1))-animated[i].M[3]))<.0001f);
                }
                if(animated[i].part==POSE_HEAD) head=animated[i].M;
                if(animated[i].part==POSE_HEAD && ads==1)
                    CHECK(glm::dot(glm::normalize(glm::vec3(animated[i].M[2])),expected)>.9999f);
                if(animated[i].part==POSE_HAND) {
                    glm::vec3 grip=hand++==0 ? KAR98_VIS.tpFireGrip : KAR98_VIS.tpSupportGrip;
                    if(pitch==0) CHECK(glm::length(glm::vec3(held*glm::vec4(grip,1))-glm::vec3(animated[i].M[3]))<.001f);
                }
                if(animated[i].part==POSE_ARM) CHECK(fabsf(animated[i].half.y*2-.30f)<.0002f);
                if(animated[i].part==POSE_LEG) CHECK(fabsf(animated[i].half.y*2-.43f)<.0002f);
            }
            if(ads==1) {
                glm::vec3 eye=glm::vec3(head*glm::vec4(-.0384f,.0192f,.08976f,1));
                glm::vec3 sight=glm::vec3(held*glm::vec4(-.005f,.035f,.13f,1));
                glm::vec3 offset=eye-sight;
                CHECK(glm::length(offset-expected*glm::dot(offset,expected))<.001f);
            }
        }
    // Aiming stock contact survives movement, crouch, lean, pitch and recoil.
    for(float crouch:{0.0f,1.0f}) for(float pitch:{-50.0f,0.0f,50.0f})
        for(float lean:{-1.0f,0.0f,1.0f}) for(float phase:{0.0f,1.4f,4.2f}) {
            PoseAnim pose;pose.amp=.8f;pose.phase=phase;pose.recoil=1;pose.idleT=2;
            int count=buildPlayerPose(origin,123,pitch,lean,WEP_KAR98,crouch,1,phase,.8f,animated,&pose);
            glm::vec3 shoulder(0),stock(0); bool torsoFound=false,gunFound=false;
            for(int i=0;i<count;++i) {
                if(animated[i].part==POSE_TORSO) {
                    shoulder=glm::vec3(animated[i].M*glm::vec4(-.17f,.23f,.09f,1));
                    torsoFound=true;
                }
                if(animated[i].part==POSE_GUN_METAL) {
                    glm::mat4 hold=weaponHoldFromProxy(animated[i].M,WEP_KAR98);
                    stock=glm::vec3(hold*glm::vec4(-.002f,-.145f,-.490f,1));
                    gunFound=true;
                }
            }
            CHECK(torsoFound && gunFound && glm::length(stock-shoulder)<.0001f);
        }
    // During a sideways stance, the supporting foot remains near its world point.
    glm::vec3 planted(0);
    for(int frame=0;frame<4;++frame) {
        PoseAnim pose;pose.amp=1;pose.move={1,0,0};
        pose.phase=.4f+frame*MOVE_SPEED*dt*6.2831853f/WALK_CYCLE_M;
        glm::vec3 position=origin+glm::vec3(frame*MOVE_SPEED*dt,0,0);
        int count=buildPlayerPose(position,90,0,0,WEP_KAR98,0,0,pose.phase,1,animated,&pose);
        for(int i=0;i<count;++i) if(animated[i].part==POSE_FOOT) {
            glm::vec3 foot(animated[i].M[3]);
            if(frame==0) planted=foot;
            else CHECK(glm::length(foot-planted)<.02f);
            break;
        }
    }
    PoseStudy review;review.next();Player actor{};
    glm::vec3 reviewOrigin(20,terrainHeight(20,7),7);
    for(int frame=0;frame<600;++frame) {
        review.update(actor,reviewOrigin,dt);
        for(int i=0;i<gMapBoxCount;++i) {
            const Box& box=gMapBoxes[i];
            bool horizontal=fabsf(actor.pos.x-box.center.x)<box.half.x+.3f &&
                            fabsf(actor.pos.z-box.center.z)<box.half.z+.3f;
            if(horizontal) CHECK(box.center.y+box.half.y<actor.pos.y+.15f ||
                                 box.center.y-box.half.y>actor.pos.y+STAND_HEIGHT);
        }
    }
    int plainCount = buildPlayerPose(origin, 90.0f, 0.0f, 0.0f, WEP_UZI, 0.0f, 0.0f, 0.0f, 0.0f, plain);
    CHECK(plainCount == restCount);
    for (int i = 0; i < plainCount; ++i) CHECK(plain[i].M == rest[i].M && plain[i].half == rest[i].half);
    return failures ? 1 : 0;
}
