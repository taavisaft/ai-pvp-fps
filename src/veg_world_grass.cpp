#include "vegetation.h"
#include "perf.h"
#include "map.h"
#include "meadow_density.h"
#include "lobby_growth.h"
#include "forest_floor.h"
#include <algorithm>
#include <array>

// Refill only preallocated buffers. No container growth or GL object creation
// occurs while walking. Tile-coordinate seeds survive eviction and revisits.
void Vegetation::buildWorldGrassTile(int slot, int tx, int tz) {
    ScopedBuildTimer timer(BUILD_GRASS);
    GrassTile& tile=meadowTiles[slot];
    std::array<std::array<float,8>,MEADOW_CAPACITY> plants;
    int boxes[MAX_MAP_BOXES], boxCount=0, count=0;
    const float x0=tx*5.0f, z0=tz*5.0f;
    for(int j=0;j<gMapBoxCount;++j) {
        const Box& b=gMapBoxes[j];
        if(fabsf(x0+2.5f-b.center.x)<b.half.x+2.8f &&
           fabsf(z0+2.5f-b.center.z)<b.half.z+2.8f) boxes[boxCount++]=j;
    }
    tile.minY=1e9f; tile.maxY=-1e9f;
    for(int i=0;i<MEADOW_CAPACITY;++i) {
        int key=tx*1024+i;
        float x=x0+mapRand(key,tz,211)*5, z=z0+mapRand(key,tz,212)*5;
        if(fabsf(x)>gArenaHalf || fabsf(z)>gArenaHalf) continue;
        float h=terrainHeight(x,z);
        if(gMapId==MAP_LOBBY && naturePlantClearing(x,z)>mapRand(key,tz,219)) continue;
        if(gMapId==MAP_LOBBY) {
            if(trainingPavementEdge(x,z)<.4f) continue;
            if(khrushchevkaClearance(x,z,.6f)) continue;
            if(naturePreviewArea(x,z) &&
               (naturePreviewBareGround(x,z)>mapRand(key,tz,218) ||
                hypotf(x-NATURE_MEADOW_X,z-NATURE_MEADOW_Z)<1.5f)) continue;
            if(trainingPondRadius(x,z)<1.8f && h<TRAINING_POND_Y+.12f) continue;
        } else if(gMapId==MAP_WOLF) {
            if(h<1.95f || h>520.0f) continue;
        } else if(h<1.25f || h>115.0f) continue;
        bool blocked=false;
        for(int k=0;k<boxCount;++k) {
            const Box& b=gMapBoxes[boxes[k]];
            if(fabsf(x-b.center.x)<b.half.x+.3f && fabsf(z-b.center.z)<b.half.z+.3f) {
                blocked=true; break;
            }
        }
        if(blocked) continue;
        glm::vec3 n=glm::normalize(glm::vec3(terrainHeight(x-.25f,z)-terrainHeight(x+.25f,z),
                                            .5f,terrainHeight(x,z-.25f)-terrainHeight(x,z+.25f)));
        // Same slope, dirt and pine masks used by the Paldiski terrain material.
        float slope=(1-n.y)*6+(vegFbm(x*.06f,z*.06f)-.5f)*.10f;
        float rock=lobbySmooth(.30f,.55f,slope);
        float dirt=lobbySmooth(.52f,.70f,vegFbm(x*.004f,z*.004f))*.35f;
        float growth=lobbyGrowth(x,z);
        float woodland=forestFloorCover(x,z,h);
        float keep=(1-rock)*(1-dirt)*(1-.97f*woodland)*(.32f+.68f*growth);
        if(gMapId==MAP_LOBBY) {
            keep=(.32f+.68f*growth)*(1-lobbyWear(x,z))*(1-.97f*woodland);
            keep=fmaxf(keep,trainingReeds(x,z));
        }
        if(mapRand(key,tz,213)>=keep) continue;
        int nx=(int)((n.x*.5f+.5f)*255+.5f), nz=(int)((n.z*.5f+.5f)*255+.5f);
        float packedNormal=(float)(nx+256*nz);
        float scale=(.70f+.45f*growth)*(.8f+.4f*mapRand(key,tz,214));
        scale*=1-.65f*woodland;  // Occasional short tufts, not meadow-height blades.
        if(gMapId==MAP_LOBBY) {
            const float stemHeight=.37f+.24f*lobbySmooth(.18f,.80f,growth);
            scale*=stemHeight*(1+.9f*trainingReeds(x,z));
        }
        plants[count++]={x,h-.025f,z,scale,
                         mapRand(key,tz,215)*6.2831853f,mapRand(key,tz,216),
                         .85f+.25f*mapRand(key,tz,217),packedNormal};
        tile.minY=fminf(tile.minY,h); tile.maxY=fmaxf(tile.maxY,h);
    }
    // A single fully decorated clump shows blades, straw, seed heads and leaves.
    if(gMapId==MAP_LOBBY && tx==int(NATURE_MEADOW_X/5) && tz==int(NATURE_MEADOW_Z/5)) {
        float h=terrainHeight(NATURE_MEADOW_X,NATURE_MEADOW_Z);
        if(count==MEADOW_CAPACITY) --count;
        plants[count++]={NATURE_MEADOW_X,h-.025f,NATURE_MEADOW_Z,.5f,0,13.0f/13.37f,1,32896};
        tile.minY=fminf(tile.minY,h); tile.maxY=fmaxf(tile.maxY,h);
    }
    std::sort(plants.begin(),plants.begin()+count,[](const auto& a,const auto& b) {
        return meadowRank(a[5])<meadowRank(b[5]);
    });
    float* dst = meadowData[slot].data();
    for(int i=0;i<count;++i) {
        meadowRanks[slot][i]=meadowRank(plants[i][5]);
        std::copy_n(plants[i].data(), 8, dst + i * 8);
    }
    float* decDst = meadowDecoratedData[slot].data();
    int decoratedCount=0;
    for(int i=0;i<count && decoratedCount<MEADOW_DECORATED;++i) {
        if(plants[i][5]<MEADOW_DECORATED_PHASE) continue;
        meadowDecoratedRanks[slot][decoratedCount]=meadowRank(plants[i][5]);
        std::copy_n(plants[i].data(), 8, decDst + decoratedCount * 8);
        ++decoratedCount;
    }
    tile.decoratedCount=decoratedCount;
    tile.count=count; tile.tx=tx; tile.tz=tz;
}

void Vegetation::updateWorldGrass(const glm::vec3& eye) {
    int cx=(int)floorf(eye.x/5), cz=(int)floorf(eye.z/5);
    int budget=gMapId==MAP_LOBBY ? 10 : 6;
    // Fill nearest rings first after spawn/teleport. At normal walking speeds
    // the outer preload ring is ready before its blades become visible.
    const int outerRing=gMapId==MAP_LOBBY ? 19 : 11;
    for(int ring=0;ring<=outerRing && budget>0;++ring)
        for(int dz=-ring;dz<=ring && budget>0;++dz)
            for(int dx=-ring;dx<=ring && budget>0;++dx) {
                if(std::max(abs(dx),abs(dz))!=ring) continue;
                int tx=cx+dx, tz=cz+dz;
                int slot=meadowTileSlot(tx,tz,meadowSide);
                GrassTile& t=meadowTiles[slot];
                if(t.tx==tx && t.tz==tz) continue;
                buildWorldGrassTile(slot,tx,tz); --budget;
            }
}
