#pragma once
#include <glm/glm.hpp>
#include "weapon.h"   // WeaponId / WEP_COUNT

// Client-only (uses glm): one canonical per-weapon row of hand/muzzle anchors, so the
// first-person viewmodel and the third-person skeleton both place hands from data
// instead of values scattered through the renderers. Adding a weapon = add a row; a
// longer gun pushes the off hand and muzzle out via the larger +Z anchors. The two
// views draw the gun at genuinely different placements, so each carries its own grip
// (tp* / fp*) — but every weapon's grips live in a single place.
//
// Frames (both: +X right, +Y up, +Z barrel-forward, meters):
//   tp* — third-person "hold" frame, mounted at the chest.
//   fp* — first-person viewmodel "anchor" frame at the camera.
struct WeaponVisual {
    glm::vec3 tpFireGrip;     // 3rd-person trigger-hand grip
    glm::vec3 tpSupportGrip;  // 3rd-person off-hand fore-grip; +Z grows with length
    glm::vec3 fpFireGrip;     // 1st-person fist center on the grip
    glm::vec3 fpMuzzle;       // 1st-person muzzle (flash / future tracer); +Z = length
    glm::vec3 adsHold;        // aimed hold origin from the eye: (right, up, forward) metres
};

// Uzi — boxy SMG, long barrel: off hand reaches well forward, muzzle far out.
inline constexpr WeaponVisual UZI_VIS = {
    /*tpFireGrip*/    {0.0f, -0.06f, 0.04f},
    /*tpSupportGrip*/ {0.0f,  0.00f, 0.26f},
    /*fpFireGrip*/    {0.012f, -0.09f, -0.02f},
    /*fpMuzzle*/      {0.0f,  0.02f, 0.36f},
    /*adsHold*/       {0.0f, -0.110f, 0.26f},
};

// Glock 19 — compact pistol: off hand close in, short muzzle.
inline constexpr WeaponVisual GLOCK19_VIS = {
    /*tpFireGrip*/    {0.0f, -0.06f, 0.04f},
    /*tpSupportGrip*/ {0.0f,  0.00f, 0.13f},
    /*fpFireGrip*/    {0.012f, -0.10f, -0.05f},
    /*fpMuzzle*/      {0.0f,  0.02f, 0.26f},
    /*adsHold*/       {0.0f, -0.030f, 0.26f},
};

inline constexpr WeaponVisual KAR98_VIS = {
    {0.0f, -0.055f, -0.12f}, {0.035f, -0.04f, 0.075f},
    {0.012f, -0.10f, -0.12f}, {0.0f, 0.025f, 0.605f},
    {0.14f, -0.055f, 0.45f},
};
// Imported stock heel and right shoulder pocket, in rifle/torso metres.
inline const glm::vec3 KAR98_STOCK_CONTACT(-.002f,-.145f,-.490f);
inline const glm::vec3 KAR98_SHOULDER_POCKET(-.17f,.45f,.09f);

inline glm::mat4 weaponHoldFromProxy(const glm::mat4& proxy,uint8_t id) {
    glm::mat4 hold=proxy;
    glm::vec3 offset=id==WEP_KAR98 ? glm::vec3(0,0,-.24f) : glm::vec3(0,-.02f,-.16f);
    hold[3]=proxy*glm::vec4(offset,1);
    return hold;
}

inline const WeaponVisual WEAPON_VIS[WEP_COUNT] = { UZI_VIS, GLOCK19_VIS, KAR98_VIS };

inline const WeaponVisual& weaponVisual(uint8_t id) {
    return WEAPON_VIS[id < WEP_COUNT ? id : WEP_UZI];
}
