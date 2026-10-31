#pragma once
#include <cmath>

// Mirrored in training_road.glsl. Metres, north-south valley route.
constexpr float TRAINING_ROAD_HALF=5.0f;
constexpr float TRAINING_ROAD_SHOULDER=6.8f;
constexpr float TRAINING_ROAD_BANK=13.0f;
constexpr float TRAINING_ACCESS_Z=-82.0f;
inline float trainingRoadX(float z) {
    return 200+65*sinf(z*.003f)+35*sinf(z*.006f+1);
}
inline float trainingRoadOffset(float x,float z) {
    float slope=.195f*cosf(z*.003f)+.21f*cosf(z*.006f+1);
    return (x-trainingRoadX(z))/sqrtf(1+slope*slope);
}
inline float trainingAccessDistance(float x,float z) {
    float end=trainingRoadX(TRAINING_ACCESS_Z);
    return hypotf(x-fmaxf(0,fminf(x,end)),z-TRAINING_ACCESS_Z);
}
inline float trainingParkingDistance(float x,float z) {
    float dx=fabsf(x)-60, dz=fabsf(z-TRAINING_ACCESS_Z)-12;
    return hypotf(fmaxf(dx,0),fmaxf(dz,0))+fminf(fmaxf(dx,dz),0);
}
inline float trainingPavedDistance(float x,float z) {
    return fminf(fabsf(trainingRoadOffset(x,z))-TRAINING_ROAD_HALF,
                 fminf(trainingAccessDistance(x,z)-3.5f,trainingParkingDistance(x,z)));
}
inline float trainingPavementEdge(float x,float z) {
    return fminf(fabsf(trainingRoadOffset(x,z))-TRAINING_ROAD_SHOULDER,
                 fminf(trainingAccessDistance(x,z)-4.8f,trainingParkingDistance(x,z)-1.2f));
}
