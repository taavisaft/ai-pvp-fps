#pragma once
#include "khrushchevka.h"
#include "training_road.h"
// Included after terrain noise helpers. Shared by rendering and collision.
constexpr float TRAINING_POND_Y=6.0f;
constexpr float TRAINING_POND_Z=184.0f;
constexpr float TRAINING_POND_RADIUS_X=44.0f;
constexpr float TRAINING_POND_RADIUS_Z=30.0f;
inline float trainingPondRadius(float x,float z) {
    float dx=x/TRAINING_POND_RADIUS_X,dz=(z-TRAINING_POND_Z)/TRAINING_POND_RADIUS_Z;
    return sqrtf(dx*dx+dz*dz)*(1.0f+.06f*sinf(x*.12f+z*.09f));
}
constexpr float TRAINING_OVERLOOK_X=-650.0f, TRAINING_OVERLOOK_Z=460.0f;
constexpr float TRAINING_FOREST_THRESHOLD=.543f;
inline float trainingRidge(float x,float z,float cx,float cz,float rx,float rz) {
    float dx=(x-cx)/rx,dz=(z-cz)/rz;
    float distSq=dx*dx+dz*dz;
    return distSq>=1 ? 0 : 1-lobbySmooth(0,1,sqrtf(distSq));
}
inline float trainingLandscapeHeight(float x,float z) {
    // Two kilometre-scale ridges frame the open central valley.
    float h=8.0f+4.0f*terrValueNoise(x*.0035f+7,z*.0035f-2);
    h+=1.2f*sinf(x*.005f+z*.003f)*sinf(z*.006f+.4f);
    h+=170*trainingRidge(x,z,-780,180,750,1500);
    h+=95*trainingRidge(x,z,-930,180,x<-930 ? 880 : 440,1600);
    h+=195*trainingRidge(x,z,850,-450,700,1250);
    float outer=lobbySmooth(1024,1800,fmaxf(fabsf(x),fabsf(z)));
    if(outer>0) {
        // Offset the outer ridges so their saddles open onto different valleys.
        float west=208*trainingRidge(x,z,-2440,900,1200,2050)
                  +155*trainingRidge(x,z,-2540,-2450,1200,1350);
        float east=235*trainingRidge(x,z,2420,-1380,1250,2000)
                  +175*trainingRidge(x,z,2490,2100,1200,1400);
        h+=outer*(west+east+105*terrValueNoise(x*.0011f-21,z*.0011f+39));
    }
    float r=trainingPondRadius(x,z);
    float basin=1-lobbySmooth(1.5f,3.5f,r);
    h=h*(1-basin)+(6.3f+2.2f*(r-1.0f)+.12f*(h-12.0f))*basin;
    float bowl=1-lobbySmooth(.45f,1.05f,r);
    h=h*(1-bowl)+3.8f*bowl;
    h+=(terrValueNoise(x*.08f,z*.08f)-.5f)*.40f;
    return h;
}
inline float trainingReeds(float x,float z) {
    float shore=1-lobbySmooth(1.05f,1.7f,trainingPondRadius(x,z));
    float farSide=fmaxf(lobbySmooth(176,190,z),lobbySmooth(24,36,fabsf(x)));
    return shore*farSide;
}
inline float trainingForest(float x,float z) {
    float warp=terrValueNoise(x*.009f+31,z*.009f-17)-.5f;
    float patch=terrValueNoise(x*.0035f+19+warp*.35f,z*.0035f-7+warp*.25f);
    float edge=terrValueNoise(x*.018f+5,z*.018f+23)-.5f;
    float density=.92f*lobbySmooth(.47f,.62f,patch+edge*.15f);
    float pondRing=(1-lobbySmooth(1.5f,2.4f,trainingPondRadius(x,z)))*lobbySmooth(.95f,1.3f,trainingPondRadius(x,z));
    float clump=lobbySmooth(.50f,.64f,terrValueNoise(x*.045f+3,z*.045f+11));
    density=fmaxf(density,pondRing*.55f*clump*lobbySmooth(173,202,z));
    return density;
}
inline float trainingRangeHeight(float x, float z) {
        float lane = terrSmooth(terrClamp01((fabsf(z) - 14.0f) / 12.0f));
        float edge = terrSmooth(terrClamp01((sqrtf(x*x + z*z) - 18.0f) / 35.0f));
        float broad = (terrValueNoise(x * 0.035f + 8.0f, z * 0.035f - 3.0f) - 0.42f) * 5.0f;
        float detail = (terrValueNoise(x * 0.11f, z * 0.11f) - 0.5f) * 0.7f;
        float h = fmaxf(0.0f, (broad + detail) * fmaxf(lane, edge));
        // Ballistics hill (west, behind the firing line): ~16 m terraced rise —
        // Paldiski's terraced swells in miniature. The flat ledges are known
        // shooter heights for comparing per-weapon drop/holdover on downhill
        // shots at the target wall (~60-90 m).
        float dw = sqrtf((x + 40.0f) * (x + 40.0f) + z * z);
        h += terrTerrace(terrSmooth(terrClamp01(1.0f - dw / 34.0f)) * 16.0f, 5.0f, 0.6f);
        // Target knoll (north-east, past the wall's end): a smooth bare slope
        // facing the pad, so uphill impact points read directly as drop at range.
        float dk = sqrtf((x - 40.0f) * (x - 40.0f) + (z - 42.0f) * (z - 42.0f));
        h += terrSmooth(terrClamp01(1.0f - dk / 30.0f)) * 9.0f;
        // Low meadow hummocks outside the established range/prop pad.
        float meadow = lobbySmooth(14, 22, fabsf(z));
        float rolls = 0.45f + 1.15f*terrValueNoise(x*.085f+17, z*.085f-9);
        float rough = (terrValueNoise(x*.55f, z*.55f)-.5f)*.14f;
        h += meadow * (rolls + rough) * (1-.7f*lobbyWear(x,z));
        return h;
}

inline float trainingHeight(float x,float z) {
    float blend=lobbySmooth(58,140,sqrtf(x*x+z*z));
    float h=blend==0 ? trainingRangeHeight(x,z) : blend==1 ? trainingLandscapeHeight(x,z)
        : trainingRangeHeight(x,z)*(1-blend)+trainingLandscapeHeight(x,z)*blend;
    float edge=fmaxf(fabsf(x-KHRUSH_X)-(KHRUSH_LENGTH*.5f+6),fabsf(z-KHRUSH_Z)-13);
    float pad=1-lobbySmooth(0,36,edge);
    h=h*(1-pad)+KHRUSH_Y*pad;
    float d=fabsf(trainingRoadOffset(x,z));
    if(d<TRAINING_ROAD_BANK) {
        float cx=trainingRoadX(z);
        float bed=(trainingLandscapeHeight(trainingRoadX(z-8),z-8)+
                   2*trainingLandscapeHeight(cx,z)+
                   trainingLandscapeHeight(trainingRoadX(z+8),z+8))*.25f;
        float crown=.10f*(1-fminf(d/TRAINING_ROAD_HALF,1.0f));
        float shoulder=.12f*lobbySmooth(TRAINING_ROAD_HALF,TRAINING_ROAD_SHOULDER,d);
        float blend=1-lobbySmooth(TRAINING_ROAD_SHOULDER,TRAINING_ROAD_BANK,d);
        h=h*(1-blend)+(bed+.70f+crown-shoulder)*blend;
    }
    float access=fminf(trainingAccessDistance(x,z)-3.5f,trainingParkingDistance(x,z));
    if(access<26) {
        float end=trainingRoadX(TRAINING_ACCESS_Z);
        float road=(trainingLandscapeHeight(trainingRoadX(TRAINING_ACCESS_Z-8),TRAINING_ACCESS_Z-8)+
                    2*trainingLandscapeHeight(end,TRAINING_ACCESS_Z)+
                    trainingLandscapeHeight(trainingRoadX(TRAINING_ACCESS_Z+8),TRAINING_ACCESS_Z+8))*.25f+.8f;
        float target=KHRUSH_Y+(road-KHRUSH_Y)*lobbySmooth(60,end,x);
        float blend=1-lobbySmooth(1.2f,26,access);
        h=h*(1-blend)+target*blend;
    }
    return h;
}
