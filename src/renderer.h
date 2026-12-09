#pragma once
#include "imported_kar98.h"
#include "pond_reflection.h"
#include <SDL.h>
#include <vector>
#include <glm/glm.hpp>
#include "shader.h"
#include "mesh.h"
#include "font.h"
#include "material.h"
#include "frustum.h"
#include "terrain_render.h"
#include "vegetation.h"
#include "khrushchevka_visual.h"
#include "imported_uzi.h"
#include "skinned_animal_model.h"

struct Box;  // map.h; for the satellite map-texture bake

struct Renderer {
    SDL_Window*   window    = nullptr;
    SDL_GLContext glContext = nullptr;
    int           width     = 1280;
    int           height    = 720;
    bool          wireframe = false;
    float         frameTime = 0.0f;   // seconds; shared clock for wind/shimmer effects
                                      // (the future vegetation rewrite reads this too)

    Shader shader;
    bool reflectionPass=false;
    Shader pondShader;
    GLuint meadowSky=0, daySky=0, pondFBO=0, pondTexture=0, pondDepth=0;
    GLuint roadSurfaceTex=0, roadGravelTex=0;
    GLint skyPanoramaLoc=-1, skyUsePanoramaLoc=-1;
    GLint landscapeHalfLoc=-1, skyPanoramaTurnLoc=-1, meadowMapLoc=-1;
    float hazeCool=0;
    GLint pondReflectionLoc=-1, pondTimeLoc=-1, pondReflectionMixLoc=-1;
    float pondReflectionMix=0;
    PondReflectionCache pondCache;
    GLint pondCaptureVPLoc=-1;
    bool initLandscape(const char* base);
    void destroyLandscape();
    void drawPondReflection(const glm::mat4& view,const glm::mat4& proj,const glm::vec3& eye);
    void drawPond();
    static constexpr int POND_W=512, POND_H=288;
    Shader waterShader;   // MAP_WOLF river/lake
    GLint waterReflectionLoc=-1, waterCaptureVPLoc=-1, waterMixLoc=-1;
    bool initWater(const char* base);
    void drawWaterReflection(const glm::mat4& view,const glm::mat4& proj,const glm::vec3& eye);
    void drawLake();
    Shader skyShader;    // fullscreen gradient sky + sun disk
    Shader scopeShader;  // circular rifle optic mask and reticle
    GLint scopeAspectLoc = -1, scopeOpacityLoc = -1;
    Shader depthShader;  // sun-POV depth pass for shadow mapping
    Shader texShader;    // textured HUD quad (satellite minimap)
    GLint  texUvCenterLoc = -1, texUvHalfLoc = -1;  // texShader custom uniforms
    Shader* active = nullptr;  // program the world draws target (basic or depth)

    // Lazily-built per-map satellite textures (indexed by MapId).
    GLuint mapTex[MAP_COUNT]      = {};
    bool   mapTexTried[MAP_COUNT] = {};

    // Camera matrices of the current lit pass (set by beginFrame; the vegetation
    // programs need them since they don't share the basic program's uniforms).
    glm::mat4 curView = glm::mat4(1.0f);
    glm::mat4 curProj = glm::mat4(1.0f);

    // Shadow map: single ortho sun frustum following the camera (near-field shadows).
    GLuint    shadowFBO   = 0;
    GLuint    shadowTex   = 0;
    int       shadowSize  = 2048;
    glm::mat4 lightSpace  = glm::mat4(1.0f);
    glm::vec3 shadowFocus = glm::vec3(0.0f);  // camera eye the sun frustum is centered on
    int       fbW = 0, fbH = 0;   // drawable size, to restore viewport after shadow pass
    // Daylight palette — single source of truth, pushed to both basic and sky programs.
    // All fields are set together by setAtmosphere(); initializers = ATMO_CLEAR palette.
    glm::vec3 sunDir        = glm::normalize(glm::vec3(0.50f, 0.65f, 0.25f));
    glm::vec3 sunColor      = {1.00f, 0.96f, 0.88f};
    glm::vec3 skyZenith     = {0.30f, 0.50f, 0.78f};
    glm::vec3 skyHorizon    = {0.74f, 0.82f, 0.90f};
    glm::vec3 groundAmbient = {0.26f, 0.27f, 0.24f};
    float fogDist      = 4500.0f;  // distance-fog reach (m)
    float fogHeightAmt = 0.35f;   // low-altitude haze boost (valleys fill first)
    float cloudAmount  = 0.20f;   // drifting cloud-shadow strength 0..1
    float exposure     = 0.82f;   // pre-tonemap exposure
    float saturation   = 1.12f;   // grade saturation (1 = neutral)
    int   atmoPreset   = 1;       // ATMO_* currently applied (starts ATMO_OVERCAST)

    // Atmosphere presets: DayZ overcast gloom / PUBG warm clear / golden-hour dusk.
    enum Atmo { ATMO_CLEAR = 0, ATMO_OVERCAST, ATMO_GOLDEN, ATMO_CLOUDY_EVENING, ATMO_SUNSET, ATMO_COUNT };
    const char* atmosphereName() const {
        switch(atmoPreset) {
        case ATMO_OVERCAST: return "OVERCAST";
        case ATMO_GOLDEN: return "GOLDEN HOUR";
        case ATMO_CLOUDY_EVENING: return "CLOUDY EVENING";
        case ATMO_SUNSET: return "DARK SUNSET";
        default: return "CLEAR DAY";
        }
    }
    void setAtmosphere(int preset);   // sets every palette field above
    void setShadowMapSize(int size);  // recreate sun shadow map (quality tier)
    Mesh   cube;     // unit cube, scaled per draw
    Mesh   ground;   // 100x100 quad at y=0 (water plane, scaled per draw)
    Mesh   kar98;    // scoped bolt-action rifle, shared by both player views
    Mesh   terrain;        // small lobby heightfield (rebuilt on map switch)
    TerrainChunks taigaTerrain;
    Vegetation    veg;           // instanced grass + LOD spruce forest (taiga only)
    Mesh natureFence;
    bool initNatureFence();
    void drawNatureFence(const Frustum& fr);
    Mesh   stand;
    KhrushVisual building;
    // Blender-authored player body parts (tools/player_model.py), unit-box space —
    // drawn with the same M * scale(2*half) transform as the plain cube, so the
    // pose boxes/hitboxes are unchanged. Order matches PMESH_PARTS in player_mesh.h.
    enum PlayerPartId { PART_HEAD = 0, PART_TORSO, PART_PELVIS, PART_NECK,
                        PART_ARM, PART_HAND, PART_LEG, PART_FOOT, PART_FOREARM, PART_SHIN, PART_COUNT };
    Mesh   playerPart[PART_COUNT];
    Mesh   uzi, uziLod;
    ImportedUzi importedUzi;
    ImportedKar98 importedKar98;
    Mesh   playerLod[PART_COUNT];
    Mesh   quad2d;   // unit quad for HUD rects
    Font   font;     // bitmap text, HUD pass only
    MaterialLib materials;

    int    worldBuiltFor = -1;   // MapId the lazy caches (town/trees/props) were built for

    bool  init(const char* title, int w, int h);
    float aspect() const;
    void  setTime(float t) { frameTime = t; }
    void  beginFrame(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye);
  void  drawSky(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye);
  // Shadow pass: render world geometry between these, viewed from the sun. Centers
  // the light frustum on `focus` (the camera eye). Sets the depth program active.
  void  beginShadowPass(const glm::vec3& focus);
  void  endShadowPass();
    void  drawCube(const glm::vec3& center, const glm::vec3& scale, const glm::vec3& color);
    void  drawCube(const glm::vec3& center, const glm::vec3& scale, MaterialId mat);
    void  drawCubeModel(const glm::mat4& model, const glm::vec3& color);  // oriented (gun)
    void  drawMeshModel(const Mesh& m, const glm::mat4& model, const glm::vec3& color);
    void  drawMesh(const Mesh& m, const glm::vec3& pos, MaterialId mat);
    // Alpha-blended oriented cube for debug overlays (hitbox view). Depth-tested but
    // not depth-written; lit-pass only — never call during the shadow pass.
    void  drawCubeModelTranslucent(const glm::mat4& model, const glm::vec3& color,
                                   float alpha);
    // Refresh logical/backing sizes after event polling, including monitor moves.
    void refreshWindowSize();
    void toggleFullscreen();
    // Ground: chunked LOD taiga (+ vista in the lit pass) or the lobby mesh.
    void  drawTerrain(const Frustum& fr, const glm::vec3& eye);
    // Grass + trees for the taiga map, in whichever world pass is active (lit or
    // sun-depth). No-op on maps without vegetation. Call right after drawTerrain.
    void  drawVegetation(const Frustum& fr, const glm::vec3& eye);
    void  drawGround();    // flat 2*gArenaHalf quad at y=0 (lobby pad)
    // Drop lazily-built world caches (town meshes, tree/prop scatters) when the
    // active map changed — call once per frame before the world passes.
    void  invalidateWorldOnMapChange();
    // Translucent sea plane at SEA_LEVEL, spanning past the map edge so the water
    // meets the fog. Draw late in the lit pass (after opaque world), never in shadow.
    void  drawWater();
    // HUD pass: depth off, blending on, coordinates in NDC [-1,1]
    void  beginHUD();
    void  drawScope(float opacity);
    void  drawRect(const glm::vec2& center, const glm::vec2& size,
                   const glm::vec3& color, float alpha);
    // Like drawRect but rotated by angle (radians) about screen +Z. size is in
    // aspect-corrected square space so a 45 deg stroke renders at 45 deg.
    void  drawRectRot(const glm::vec2& center, const glm::vec2& size,
                      const glm::vec3& color, float alpha, float angle);
    // Textured HUD quad. Samples the sub-rect [uvCenter +/- uvHalf] of `tex`
    // (uvHalf {0.5,0.5} = whole image). Restores the flat shader after.
    void  drawTexQuad(const glm::vec2& center, const glm::vec2& size, unsigned int tex,
                      float alpha, const glm::vec2& uvCenter = {0.5f, 0.5f},
                      const glm::vec2& uvHalf = {0.5f, 0.5f},
                      const glm::vec3& tint = {1.0f, 1.0f, 1.0f});
    // Satellite texture for a map: hand-made textures/map_<name>.png if present,
    // else a procedural bake from `boxes`. Built once and cached. 0 on failure.
    unsigned int mapTexture(int mapId, const Box* boxes, int count, float worldHalf);
    // x,y = bottom-left in NDC, h = char height in NDC
    void  drawText(const char* s, float x, float y, float h,
                   const glm::vec3& color, float alpha);
    float textWidth(const char* s, float h) const;
    void  endHUD();
    void  endFrame();
    void  toggleWireframe();
    void  shutdown();
};
