#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include "skeleton.h"
#include "weapon_visual.h"
#include "game.h"
#include "terrain.h"
#include "player_anim.h"

// Shared pose frames and coarse hit volumes: FK spine, IK arms onto weapon grips,
// weapon proxies, and IK legs. The client attaches detailed cosmetic meshes to these
// frames; the server maps the boxes to damage regions. Clothing and equipment do
// not exactly match the box outlines and do not add armor or collision protection.
// GL-free on purpose: the headless server includes this.
//
// The client may pass fractional crouch/ADS values for visual transitions; the server
// passes authoritative 0/1 values for hit regions. Walk phase/amp are also client-only,
// so those brief transitions and a running target's swinging legs are the remaining
// visual approximations around the authoritative pose.

enum PoseBoxPart : uint8_t {
    POSE_PELVIS, POSE_TORSO, POSE_NECK, POSE_HEAD, POSE_NOSE,
    POSE_ARM, POSE_HAND, POSE_GUN_METAL, POSE_GUN_DARK,
    POSE_LEG, POSE_FOOT,
};

// One oriented box: M's columns are the (unit) local axes + origin; the box spans
// ±half along them. Draw with M * scale(2*half) (unit cube mesh spans [-0.5, 0.5]);
// sweep by mapping the segment through inverse(M) and slab-testing against half.
struct PoseBox { glm::mat4 M; glm::vec3 half; uint8_t part; };
constexpr int MAX_POSE_BOXES = 24;

// 2-bone IK: given root joint S and end target T (world space) and bone lengths L1/L2,
// return the middle joint position. The joint bulges toward `bendHint` (the
// perpendicular component of it) — pass world-down for elbows, the body's forward for
// knees. The limb is then two boxes S->mid->T, correct at any yaw/pitch/lean.
inline glm::vec3 ikJoint(glm::vec3 S, glm::vec3 T, float L1, float L2, glm::vec3 bendHint) {
    glm::vec3 v = T - S;
    float d = glm::length(v);
    float dmax = L1 + L2 - 1e-3f, dmin = fabsf(L1 - L2) + 1e-3f;
    if (d > dmax)            { v *= dmax / d; d = dmax; }
    else if (d < dmin && d > 1e-5f) { v *= dmin / d; d = dmin; }
    glm::vec3 dir = (d > 1e-5f) ? v / d : glm::vec3(0, 0, 1);
    float cosA = (L1 * L1 + d * d - L2 * L2) / (2.0f * L1 * d);
    cosA = cosA < -1.0f ? -1.0f : cosA > 1.0f ? 1.0f : cosA;
    float proj = L1 * cosA, perp = L1 * sqrtf(1.0f - cosA * cosA);
    glm::vec3 bend = bendHint - dir * glm::dot(bendHint, dir);   // perpendicular to dir
    if(glm::length(bend)<1e-4f) {
        glm::vec3 axis=fabsf(dir.y)<.8f ? glm::vec3(0,1,0) : glm::vec3(1,0,0);
        bend=axis-dir*glm::dot(axis,dir);
    }
    bend=glm::normalize(bend);
    return S + dir * proj + bend * perp;
}

// Box spanning world points A..B along its local +Y, square cross-section `w` wide.
// For IK limbs whose endpoints are solved rather than swung from a fixed joint.
inline void poseSegment(glm::vec3 A, glm::vec3 B, float w, uint8_t part,
                        PoseBox out[], int& n) {
    glm::vec3 mid = (A + B) * 0.5f, dir = B - A;
    float len = glm::length(dir);
    if (len < 1e-5f) return;
    dir /= len;
    glm::vec3 up = fabsf(dir.y) > 0.99f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    glm::vec3 bx = glm::normalize(glm::cross(up, dir));
    glm::vec3 bz = glm::cross(dir, bx);
    glm::mat4 m(1.0f);
    m[0] = glm::vec4(bx, 0.0f);
    m[1] = glm::vec4(dir, 0.0f);
    m[2] = glm::vec4(bz, 0.0f);
    m[3] = glm::vec4(mid, 1.0f);
    out[n++] = {m, {w * 0.5f, len * 0.5f, w * 0.5f}, part};
}

inline int buildPlayerPose(const glm::vec3& pos, float yaw, float pitch, float lean,
                           uint8_t weaponId, float crouch, float ads,
                           float phase, float amp, PoseBox out[MAX_POSE_BOXES],
                           const PoseAnim* anim = nullptr) {
    static Skeleton skel = makeBoxMan();
    int n = 0;
    float crouchT = glm::clamp(crouch, 0.0f, 1.0f);
    AnimLayer L;
    if (anim) { L = evalAnim(*anim, crouchT); phase = anim->phase; amp = anim->amp; }
    else { L.stride = glm::mix(0.38f, 0.18f, crouchT) * amp; L.lift = glm::mix(0.16f, 0.07f, crouchT) * amp; }

    // Spine pose: lean roll on the torso, a little aim tilt on the neck. Limb-bone
    // localRots stay at rest — the limbs are IK'd below; we only read their joint
    // positions as anchors.
    const float poseYaw = (anim && anim->hasBodyYaw) ? anim->bodyYaw : yaw;
    const float aimTwist = glm::radians(-wrapAngleDeg(yaw - poseYaw));
    float la = lean * glm::radians(LEAN_ANGLE_DEG) + L.torsoRoll;
    const bool unarmed=anim && anim->unarmed;
    const bool rifle=weaponId==WEP_KAR98 && !unarmed;
    float rifleTwist=rifle ? glm::radians(-35.0f)*(.6f+.4f*ads) : 0;
    skel.bones[BONE_PELVIS].localRot = glm::angleAxis(L.pelvisRoll, glm::vec3(0, 0, 1));
    skel.bones[BONE_NECK].jointOffset=glm::vec3(0,.44f,0)+
        (rifle ? glm::vec3(-.065f,-.025f,.08f)*ads : glm::vec3(0));
    skel.bones[BONE_TORSO].localRot = glm::angleAxis(L.torsoYaw + rifleTwist + aimTwist * 0.65f, glm::vec3(0, 1, 0))
                                    * glm::angleAxis(la - L.pelvisRoll, glm::vec3(0, 0, 1))
                                    * glm::angleAxis(L.torsoPitch, glm::vec3(1, 0, 0));
    skel.bones[BONE_NECK].localRot  = glm::angleAxis(L.headYaw*(1-ads) - L.torsoYaw - rifleTwist + aimTwist * 0.35f, glm::vec3(0, 1, 0))
                                    * glm::angleAxis(glm::radians(-pitch)*glm::mix(.5f,1.0f,ads) + L.headPitch*(1-ads) - L.torsoPitch, glm::vec3(1, 0, 0))
                                    * glm::angleAxis(glm::radians(rifle ? 8.0f : -12.0f) * glm::clamp(ads, 0.0f, 1.0f), glm::vec3(0, 0, 1));

    // Keep every body part at its real size. Crouching lowers the pelvis by the
    // stance-height difference; the leg IK below keeps both feet planted and folds
    // the knees naturally instead of vertically shrinking the whole skeleton.
    float pelvisY = 0.95f - (STAND_HEIGHT - CROUCH_HEIGHT) * crouchT;
    glm::mat4 root = glm::translate(glm::mat4(1.0f), pos)
                   * glm::rotate(glm::mat4(1.0f), 1.5707963f - glm::radians(poseYaw), glm::vec3(0, 1, 0))
                   * glm::translate(glm::mat4(1.0f), glm::vec3(0, pelvisY, 0) + L.pelvis);
    skel.computeWorld(root);

    const glm::vec3 facing(cosf(glm::radians(yaw)),0,sinf(glm::radians(yaw)));
    const glm::vec3 travel=anim && glm::length(anim->move)>.01f ? glm::normalize(anim->move) : facing;
    bool airborne=pos.y>terrainHeight(pos.x,pos.z)+.05f;
    auto footTarget=[&](glm::vec3 hip,float ph,float lead) {
        if(anim && anim->planted && !airborne) return anim->feet[lead>0 ? 0 : 1];
        if(airborne) {
            float tuck=anim ? L.legTuck : 0;
            return hip+facing*(sinf(ph)*.10f+lead*tuck*.30f)
                -glm::vec3(0,.55f+.25f*(1-tuck)+lead*tuck*.10f+fmaxf(0,-lead)*tuck*.15f,0);
        }
        float cycle=ph/6.2831853f-floorf(ph/6.2831853f);
        float stance=glm::mix(.54f,.34f,anim ? anim->run : 0);
        float t=cycle<stance ? cycle/stance : (cycle-stance)/(1-stance);
        float step=cycle<stance ? 1-2*t : -1+2*t*t*(3-2*t);
        float lift=cycle<stance ? 0 : sinf(t*3.14159265f)*L.lift;
        glm::vec3 xz=hip+travel*(step*L.stride);
        return glm::vec3(xz.x,terrainHeight(xz.x,xz.z)+.025f+lift,xz.z);
    };
    if(!airborne) {
        float lower=0;
        for(int side=0;side<2;++side) {
            glm::vec3 hip(skel.world[side ? BONE_THIGH_R : BONE_THIGH_L][3]);
            glm::vec3 foot=footTarget(hip,phase+side*3.14159265f,side ? -1 : 1);
            glm::vec2 d(hip.x-foot.x,hip.z-foot.z);
            float reach=sqrtf(fmaxf(.01f,.859f*.859f-glm::dot(d,d)));
            lower=fmaxf(lower,hip.y-foot.y-reach);
        }
        root[3].y-=fminf(lower,.22f);
        skel.computeWorld(root);
    }

    // Spine + head + nose from FK (the 8 limb bones are IK'd instead).
    const struct { int bone; uint8_t part; } spine[5] = {
        {BONE_PELVIS, POSE_PELVIS}, {BONE_TORSO, POSE_TORSO}, {BONE_NECK, POSE_NECK},
        {BONE_HEAD, POSE_HEAD}, {BONE_NOSE, POSE_NOSE}};
    for (auto sp : spine)
        out[n++] = {skel.world[sp.bone]
                        * glm::translate(glm::mat4(1.0f), skel.bones[sp.bone].boxOffset),
                    skel.bones[sp.bone].halfExtents, sp.part};

    // --- Weapon at the chest (pitched by aim), hung off the torso frame so it leans
    // and crouches with the body; both hands IK'd onto its grips. The walk bob fades
    // as you aim so the raised gun reads as steady. ---
    const float upArm = 0.30f, foreArm = 0.30f;
    const WeaponVisual& wv = weaponVisual(weaponId);
    float adsT = glm::clamp(ads, 0.0f, 1.0f);
    glm::vec3 bob = anim ? L.gun : glm::vec3(0.0f, sinf(phase) * amp * 0.03f, 0.0f);
    const float yr0 = glm::radians(yaw), pr0 = glm::radians(pitch);
    glm::vec3 front(cosf(yr0) * cosf(pr0), sinf(pr0), sinf(yr0) * cosf(pr0));
    glm::vec3 rightFlat(-sinf(yr0), 0.0f, cosf(yr0));
    glm::vec3 up = glm::normalize(glm::cross(rightFlat, front));
    up = glm::vec3(glm::rotate(glm::mat4(1.0f), lean * glm::radians(LEAN_ANGLE_DEG), front) * glm::vec4(up, 0.0f));
    glm::vec3 right = glm::normalize(glm::cross(front, up));
    glm::mat4 aimFrame(glm::vec4(-right,0),glm::vec4(up,0),glm::vec4(front,0),glm::vec4(0,0,0,1));
    glm::vec3 hipOffset=rifle ? glm::vec3(-.14f,.35f,.38f) : GUN_HOLD_HIP;
    glm::vec3 hipPosition=glm::vec3(skel.world[BONE_TORSO]*glm::vec4(hipOffset+bob,1));
    glm::mat4 hipHold=glm::translate(glm::mat4(1),hipPosition)*aimFrame;
    glm::vec3 eye = playerEye(pos, yaw, lean, crouchT);
    glm::mat4 adsHold(glm::vec4(-right, 0), glm::vec4(up, 0), glm::vec4(front, 0),
                      glm::vec4(eye + right * wv.adsHold.x + up * wv.adsHold.y + front * wv.adsHold.z, 1));
    if(rifle) {
        glm::vec3 pocket=glm::vec3(skel.world[BONE_TORSO]*glm::vec4(KAR98_SHOULDER_POCKET,1));
        adsHold[3]=glm::vec4(pocket-glm::vec3(aimFrame*glm::vec4(KAR98_STOCK_CONTACT,0)),1);
    }
    glm::quat holdRot = glm::slerp(glm::quat_cast(glm::mat3(hipHold)), glm::quat_cast(glm::mat3(adsHold)), adsT);
    glm::vec3 holdPos = glm::mix(glm::vec3(hipHold[3]), glm::vec3(adsHold[3]), adsT);
    float recoil = anim ? anim->recoil : 0.0f;
    float sprintCant = (anim && !unarmed) ? anim->sprint * (1.0f - adsT) : 0.0f;
    glm::mat4 sprintMat = sprintCant > 0.001f
        ? glm::translate(glm::mat4(1.0f), glm::vec3(-0.04f, -0.05f, 0.02f) * sprintCant)
          * glm::rotate(glm::mat4(1.0f), glm::radians(-34.0f) * sprintCant, glm::vec3(0, 1, 0))
          * glm::rotate(glm::mat4(1.0f), glm::radians(14.0f) * sprintCant, glm::vec3(1, 0, 0))
        : glm::mat4(1.0f);
    float freeMotion=rifle ? 1-adsT : 1;
    glm::mat4 hold = glm::translate(glm::mat4(1.0f), holdPos) * glm::mat4_cast(holdRot) * sprintMat
                   * glm::translate(glm::mat4(1.0f), freeMotion*(bob * (0.3f * adsT) + glm::vec3(0, 0, -0.08f * recoil)));
    if(rifle && adsT>0) {
        // Put the mannequin's right eye on the actual iron-sight axis.
        glm::vec3 eyePoint=glm::vec3(out[3].M*glm::vec4(-.0384f,.0192f,.08976f,1));
        glm::vec3 sightEye=glm::vec3(hold*glm::vec4(-.005f,.035f,-.35f,1));
        glm::vec3 correction=sightEye-eyePoint;
        float reach=glm::length(correction);
        if(reach>.10f) correction*=.10f/reach;
        correction*=adsT;
        out[3].M[3]+=glm::vec4(correction,0);out[4].M[3]+=glm::vec4(correction,0);
        glm::vec3 base=glm::vec3(out[2].M*glm::vec4(0,-out[2].half.y,0,1));
        glm::vec3 headBase=glm::vec3(out[3].M*glm::vec4(0,-.12f,0,1));
        PoseBox neck[1];int neckCount=0;
        poseSegment(base,headBase,.10f,POSE_NECK,neck,neckCount);
        if(neckCount) { neck[0].M[2]=-neck[0].M[2];out[2]=neck[0]; }
    }
    auto gun = [&](glm::vec3 lp, glm::vec3 sz, uint8_t part) {
        out[n++] = {hold * glm::translate(glm::mat4(1.0f), lp), sz * 0.5f, part};
    };
    if(unarmed) {
        // Free arms counter-swing against the opposite leg, with flexed elbows.
    } else if (weaponId == WEP_GLOCK19) {
        gun({0.0f,  0.00f, 0.10f}, {0.05f, 0.07f, 0.22f}, POSE_GUN_METAL);  // slide
        gun({0.0f, -0.10f, 0.04f}, {0.05f, 0.14f, 0.06f}, POSE_GUN_DARK);   // grip
    } else if (weaponId == WEP_KAR98) {
        gun({0.0f, 0.0f, 0.24f}, {0.09f, 0.12f, 0.90f}, POSE_GUN_METAL);
        gun({0.0f, 0.15f, 0.18f}, {0.08f, 0.08f, 0.36f}, POSE_GUN_DARK);
    } else {                                                                // Uzi
        gun({0.0f,  0.02f, 0.16f}, {0.08f, 0.11f, 0.40f}, POSE_GUN_METAL);  // receiver + barrel
        gun({0.0f, -0.14f, 0.06f}, {0.05f, 0.22f, 0.05f}, POSE_GUN_DARK);   // magazine
    }
    // Hand targets from the shared anchor table (weapon_visual.h): the support hand
    // reaches further on a longer gun, so each weapon's grips live in one place.
    const glm::vec3 bodyLeft = glm::normalize(glm::vec3(skel.world[BONE_TORSO][0]));
    auto holdArm = [&](int shoulderBone, glm::vec3 gripLocal, glm::vec3 elbowHint) {
        glm::vec3 S = glm::vec3(skel.world[shoulderBone][3]);          // shoulder joint
        glm::vec3 T = glm::vec3(hold * glm::vec4(gripLocal, 1.0f));
        glm::vec3 reach=T-S;
        float distance=glm::length(reach);
        if(distance>upArm+foreArm-.001f) {
            S+=reach/distance*fminf(.045f,distance-(upArm+foreArm-.001f));
            reach=T-S; distance=glm::length(reach);
            if(distance>upArm+foreArm-.001f) T=S+reach/distance*(upArm+foreArm-.001f);
        }
        glm::vec3 E = ikJoint(S, T, upArm, foreArm, elbowHint);
        poseSegment(S, E, 0.12f, POSE_ARM, out, n);                    // upper arm
        poseSegment(E, T, 0.11f, POSE_ARM, out, n);                    // forearm
        glm::mat4 hand=hold; hand[3]=glm::vec4(T,1);
        out[n++] = {hand,
                    {0.045f, 0.055f, 0.05f}, POSE_HAND};               // fist on the grip
    };
    if(!unarmed) {
        holdArm(BONE_UPPERARM_R, wv.tpFireGrip, glm::vec3(0,-1,0)-bodyLeft*.45f);
        holdArm(BONE_UPPERARM_L, wv.tpSupportGrip, glm::vec3(0,-1,0)+bodyLeft*.2f);
    } else for(int side=0;side<2;++side) {
        glm::vec3 shoulder(skel.world[side ? BONE_UPPERARM_R : BONE_UPPERARM_L][3]);
        float swing=-cosf(phase+(side ? 3.14159265f : 0))*amp*glm::mix(.38f,.65f,anim->run);
        glm::vec3 down(0,-1,0);
        glm::vec3 upper=glm::normalize(down+travel*swing);
        glm::vec3 elbow=shoulder+upper*upArm;
        glm::vec3 fore=glm::normalize(down+travel*(swing+.22f+.45f*anim->run));
        glm::vec3 wrist=elbow+fore*foreArm;
        poseSegment(shoulder,elbow,.12f,POSE_ARM,out,n);
        poseSegment(elbow,wrist,.11f,POSE_ARM,out,n);
        glm::mat4 hand=skel.world[BONE_TORSO];hand[3]=glm::vec4(wrist,1);
        out[n++]={hand,{.045f,.055f,.05f},POSE_HAND};
    }

    // --- Legs: feet planted on the terrain, stepping over the stride and lifting in
    // an arc; knees bend toward facing. Hip anchors come from the thigh-bone joints.
    // Total 0.86 = standing thigh-joint height above the feet (pelvis at 0.95, thigh
    // joint at -0.09), so standing legs are straight. Lowering the pelvis for crouch
    // makes the fixed-length thigh and shin fold at the knee. ---
    const float thighLen = 0.43f, shinLen = 0.43f;
    const float yr  = glm::radians(poseYaw);
    const glm::vec3 fwd = {cosf(yr), 0.0f, sinf(yr)};
    const glm::vec3 pelvisLeft = {sinf(yr), 0.0f, -cosf(yr)};
    auto leg = [&](int hipBone, float ph, float lead) {
        glm::vec3 hip = glm::vec3(skel.world[hipBone][3]);
        glm::vec3 foot=footTarget(hip,ph,lead);
        glm::vec3 reach=foot-hip;
        if(glm::length(reach)>thighLen+shinLen-.001f)
            foot=hip+glm::normalize(reach)*(thighLen+shinLen-.001f);
        // Knee tracks pelvis facing with slight outward natural angle (never caves inward).
        glm::vec3 kneeHint = glm::normalize(fwd + pelvisLeft * (lead * 0.18f));
        glm::vec3 knee = ikJoint(hip, foot, thighLen, shinLen, kneeHint);
        poseSegment(hip, knee, 0.20f, POSE_LEG, out, n);               // thigh
        poseSegment(knee, foot, 0.18f, POSE_LEG, out, n);              // shin
        glm::vec3 footForward=anim && anim->planted ? anim->footForward[lead>0 ? 0 : 1] : fwd;
        glm::vec3 heel=foot-footForward*.04f, toe=foot+footForward*.20f;
        if(anim && !airborne) {
            float sole=foot.y-terrainHeight(foot.x,foot.z);
            heel.y=terrainHeight(heel.x,heel.z)+sole;
            toe.y=terrainHeight(toe.x,toe.z)+sole;
        }
        poseSegment(heel,toe,.12f,POSE_FOOT,out,n);
    };
    leg(BONE_THIGH_L, phase, 1.0f);
    leg(BONE_THIGH_R, phase + 3.14159f, -1.0f);
    return n;
}
