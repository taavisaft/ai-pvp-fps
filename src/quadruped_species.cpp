#include "quadruped_gait.h"

namespace {
// Wolf gaits calibrated from the rigged wolf's locomotion clips (measured with
// tools/wolf/clip_reference.py; reference only, never played back): footfall
// order and timing, front/hind duty factors and paw lift. Walk is lateral
// sequence (each hind paw lands a quarter stride before the front paw on its
// side); in the trot each hind paw lands 0.11 stride after its diagonal fore.
const Gait wolfGaits[] = {
    {"walk",   {0.f, .48f, .22f, .74f}, .50f, .45f, 0.f,  .63f, .154f, .107f, -.05f, &wolfProfiles[0]},
    {"trot",   {0.f, .47f, .37f, .89f}, .35f, 3.5f, .30f, .40f, .124f, .121f, .02f, &wolfProfiles[1]},
    {"gallop", {0.f, .15f, .23f, .38f}, .26f, 1e9f, 2.4f, .23f, .20f, .22f, .02f, &wolfProfiles[2]},
};
// Wolf: proportions measured from the rigged wolf mesh (tools/wolf/export_wolf.py);
// stance heights, paw track, neck/head/tail carriage, blade, elbow/stifle limits
// and stride fitted to the same clips (whole-skeleton distance, walk and trot).
// Pastern, curl, lean and load only apply where a gait has no measured profile.
const QuadrupedSpecies wolf = {
    {.287f, .241f, .110f}, {.282f, .272f, .194f},
    .55f, .61f, .335f, .095f,
    {.01f, .07f}, .22f, .16f, .163f, .153f,
    12.f, 10.f, wolfGaits, 3,
    {10.f, 3.f, 8.f}, {.08f, .02f}, 40.f, {.14f, .02f},
    {.173f, .41f}, .01f, {.03f, .145f, .038f}, 12.f, {40.f, 0.f},
    {45.f, 40.f}, {155.f, 149.f}, {1.f, 1.f}, {15.f, 15.f}, 1.21f,
    {.05f, .05f}, -10.f, -30.f, -14.f, {.2f, .25f}, wolfRest, wolfRestMoves, wolfActions
};

// Deer: proportions match the skinned deer rig; transverse gallop HL, HR, FL, FR.
const Gait deerGaits[] = {
    {"walk",   {.25f, .75f, 0.f, .50f}, .66f, .45f, 0.f,  .66f, .09f, .09f, 0.f},
    {"trot",   {0.f,  .50f, .50f, 0.f}, .45f, 2.5f, .30f, .45f, .13f, .13f, 0.f},
    {"gallop", {.90f, 0.f,  .50f, .60f}, .32f, 1e9f, 1.8f, .32f, .2f, .2f, .05f},
};
const QuadrupedSpecies deer = {
    {.22f, .28f, .31f}, {.265f, .295f, .285f},
    .71f, .72f, .35f, .12f,
    {.22f, .19f}, .36f, .12f, .12f, .05f,
    5.f, 15.f, deerGaits, 3,
    {50.f, 38.f, 22.f}, {.26f, -.06f}, 70.f, {.07f, .05f},
    {.2f, .45f}, .02f, {.05f, .2f, .04f}, 15.f, {95.f, 25.f},
    {0.f, 0.f}, {179.f, 179.f}, {1.f, 1.f}, {0.f, 0.f}, 1.f,
    {.12f, .12f}, -38.f, -58.f, -18.f, {0.f, 0.f}
};
}

const QuadrupedSpecies& wolfSpecies() { return wolf; }
const QuadrupedSpecies& deerSpecies() { return deer; }
