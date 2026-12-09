#pragma once
#include "map.h"

// Visual habitat mask mirrored by woodlandCover() in forest_floor.glsl.
// Ground material and streamed grass use the same boundary; no new scatter.
inline float forestFloorCover(float x, float z, float h) {
    if(gMapId==MAP_PALDISKI) return 0;   // empty flat map
    float forest = gMapId==MAP_LOBBY ? trainingForest(x,z) : wolfForest(x,z);
    float cover=lobbySmooth(.10f,.70f,forest);
    if(gMapId==MAP_WOLF) cover*=lobbySmooth(2.0f,3.2f,h);
    return cover;
}
