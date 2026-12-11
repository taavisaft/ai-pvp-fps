#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <array>
#include <climits>
#include "gl_loader.h"
#include "shader.h"
#include "frustum.h"
#include "spatial.h"
#include "tree_occlusion.h"
#include "meadow_timer.h"
#include "training_woodland.h"
#include "nature_plants.h"

struct Renderer;
struct QualitySettings;

// Instanced vegetation for the taiga map: grass blades near the camera and a
// spruce forest at three LODs. Geometry is generated; the spruce branches carry
// one photo texture (textures/spruce_branch.png, CC0 needle spray, alpha
// cutout). Placement is deterministic from the shared terrain noise,
// client-side only.
//
// Grass: real blade geometry lives in camera-centered 5 m tiles. The training
// landscape keeps sparse far clumps to 90 m; the online map fades at 50 m.
// Tiles are stored in a
// toroidally-addressed slot grid and rebuilt (budgeted) as the camera crosses
// tile boundaries; by the time a tile enters the visible range its blades are
// still at zero height, so rebuilds never pop.
//
// Trees: one deterministic scatter (forest-mask patches + lone stragglers),
// culled per frame through a SpatialGrid, then bucketed by camera distance:
//   LOD0 detailed mesh (0..72 m) -> LOD1 low mesh (58..320 m) -> impostor quad
//   (280 m..map edge; the spruce baked to a texture once at startup).
// Adjacent LODs overlap across a fade band and draw with complementary
// screen-door dither (see veg.frag) — every tree is visible at every distance
// and never pops. LOD0 trees also render into the sun shadow map.
struct Vegetation {
    static constexpr float TREE_FADE0 = 30.0f,  TREE_L0_END = 42.0f;
    static constexpr float TREE_FADE1 = 90.0f, TREE_L1_END = 115.0f;
    // Impostor far cap: past ~1.35 km a spruce billboard is a fog-dimmed speck, and
    // on a ridge the whole 2 km map's trees would otherwise queue as impostors every
    // frame (CPU bucket + stream re-upload + tens of thousands of alpha quads). Cap
    // and dither out over a band so nothing pops. Tunable — lower for more headroom.
    static constexpr float TREE_IMP_FADE = 1350.0f, TREE_IMP_END = 1500.0f;
    // Bushes: one mesh, dithered fully out by BUSH_END (no impostor — undergrowth
    // is concealment detail, not silhouette; past 150 m it wouldn't cover a pixel).
    static constexpr float BUSH_FADE = 120.0f, BUSH_END = 150.0f;
    static constexpr float BUSH_SHADOW_RANGE = 40.0f;

    struct Tree { glm::vec3 pos; float scale, yaw, tint; uint8_t type=0; float interior=0; };
    static constexpr int MEADOW_DECORATED = 96;
    static constexpr int MEADOW_SIDE = 48;
    static constexpr int MEADOW_CAPACITY = 450;
    static constexpr int TRAINING_BLADE_INDICES = 24 * 3 * 6;
    static constexpr float MEADOW_DECORATED_PHASE = .88f;
    struct GrassTile {
        int    decoratedCount = 0;
        int    count = 0;
        int    tx = INT_MIN, tz = INT_MIN;   // world tile held (INT_MIN = stale)
        float  minY = 0.0f, maxY = 0.0f;
    };

    MeadowTimer meadowTimer[2];
    bool meadowEnabled = true; // FPS_NOMEADOW comparison aid
    bool meadowLobbyMesh = false;
    GLuint meadowAtlas=0;
    int meadowSide = 24;
    GrassTile meadowTiles[MEADOW_SIDE*MEADOW_SIDE];
    std::vector<std::array<float,MEADOW_CAPACITY>> meadowRanks;
    std::vector<std::array<float,MEADOW_DECORATED>> meadowDecoratedRanks;
    std::vector<std::array<float,MEADOW_CAPACITY*8>> meadowData;
    std::vector<std::array<float,MEADOW_DECORATED*8>> meadowDecoratedData;
    GLuint meadowVbo=0, meadowEbo=0;
    GLsizei meadowIdx=0, meadowFarIdx=0;
    GLuint meadowFarVbo=0, meadowFarEbo=0;
    GLuint meadowNearInstVbo=0, meadowDecInstVbo=0, meadowFarInstVbo=0;
    GLuint meadowNearVao=0, meadowDecVao=0, meadowFarVao=0;
    std::vector<float> meadowNearBuf, meadowDecBuf, meadowFarBuf;
    GLint locMeadowEye=-1, locMeadowRange=-1;
    GLuint landscapeTex=0;
    glm::vec3 landscapeSun{0};
    bool landscapeMetal=false;
    std::vector<uint8_t> landscapePixels;
    void bakeLandscape(const glm::vec3& sunDir);
    void destroyLandscape();
    Shader meadowSh;
    GLint locGrassWind=-1, locGrassRange=-1;
    void initMeadowAtlas(const char* base);
    void prepareMeadow();
    void updateWorldGrass(const glm::vec3& eye);
    void buildWorldGrassTile(int slot, int tx, int tz);
    void drawMeadow(const Renderer& r, const Frustum& fr, const glm::vec3& eye);
    void destroyMeadow();

    Shader vegSh;        // instanced mesh vegetation (grass + tree LOD0/LOD1)
    Shader impSh;        // far-tree billboard impostors
    Shader vegDepthSh;   // instanced sun-depth pass (tree LOD0 shadow casters)
    Shader shadowImpSh;
    // Custom uniforms not covered by Shader's standard cache:
    GLint locWind = -1, locRange = -1, locFadeIn = -1, locFadeOut = -1, locBake = -1;
    GLint locStableBroadleaf = -1;
    GLint locWindD = -1;                       // vegDepthSh windAmp
    GLint locImpBounds = -1, locImpFadeIn = -1, locImpFadeOut = -1;  // impSh
    GLint locImpLandscapeHalf = -1;
    GLint locShadowImpBounds = -1;
    bool earlyTreeImpostors = false;

    // Geometry: shared vertex/index buffers; one VAO per (mesh, instance stream).
    GLuint  bushVbo = 0, bushEbo = 0;   GLsizei bushIdx = 0;
    GLuint  quadVbo = 0;                          // impostor corners+uv (4 verts)
    GLuint  streamL0 = 0, streamL1 = 0, streamImp = 0, streamShadow = 0;
    GLuint  streamBush = 0, streamBushShadow = 0;
    GLuint  vaoImp = 0;
    GLuint  vaoBush = 0, vaoBushShadow = 0;
    GLuint trainingBranchTex=0,trainingBroadleafTex=0,importedTreeTex[3]{};
    struct SpruceMesh {
        GLuint vbo=0,ebo=0,lowVbo=0,lowEbo=0,vao[4]{};
        GLuint impostorAlbedo=0,impostorNormal=0;
        float impostorRadius=0,impostorCenterY=0;
        GLsizei count=0,lowCount=0;
        float radius=0,minY=0,maxY=0;
    };
    SpruceMesh trainingSpruce[TRAINING_TREE_TYPES];
    GLint locTrainingTree=-1, locTrainingTreeD=-1;
    bool initTrainingTrees(const char* base);
    void destroyTrainingTrees();
    enum TrainingPass { TRAINING_L0, TRAINING_L1, TRAINING_SHADOW, TRAINING_SHADOW_LOW, TRAINING_IMPOSTOR };
    using SpeciesStaging=std::array<std::vector<float>,TRAINING_TREE_TYPES>;
    SpeciesStaging speciesL0, speciesL1, speciesImp, speciesShadow, speciesShadowLow, speciesShrub;
    std::vector<float> spruceShadowImpostors;
    static constexpr float SHRUB_SCALE = 6.5f;
    void reserveTrainingStaging();
    void drawTrainingTreeStream(const SpeciesStaging& staging,TrainingPass pass);
    void logTrainingTreeMix() const;
    GLsizei natureFirst[NATURE_PLANT_TYPES]{},natureCount[NATURE_PLANT_TYPES]{};
    std::array<std::vector<float>,NATURE_PLANT_TYPES> natureLit,natureShadow;
    void drawNaturePlants(bool shadow);
    static constexpr int TRUNK_TYPES = 7;   // 0-3 stumps, 4 fallen tree, 5 driftwood, 6 dead snag
    GLuint trunkVbo = 0, trunkEbo = 0, trunkTex = 0, vaoTrunk = 0, vaoTrunkShadow = 0;
    GLsizei trunkFirst[TRUNK_TYPES]{}, trunkCount[TRUNK_TYPES]{};
    std::vector<Tree> trunks;
    SpatialGrid trunkGrid;
    std::array<std::vector<float>, TRUNK_TYPES> trunkLit, trunkShadow;
    bool initTrunks(const char* base);
    void buildTrunks();
    void drawTrunks(const Frustum& fr, const glm::vec3& eye, bool shadow);
    void destroyTrunks();
    GLuint rockVbo = 0, rockEbo = 0, rockTex = 0, vaoRock = 0, vaoRockShadow = 0;
    GLsizei rockIdx = 0;
    std::vector<Tree> rocks;
    SpatialGrid rockGrid;
    std::vector<float> rockLit, rockShadow;
    bool initRocks(const char* base);
    void buildRocks();
    void drawRocks(const Frustum& fr, const glm::vec3& eye, bool shadow);
    void destroyRocks();
    GLuint  bushTex = 0;                          // berry-bush photo, alpha cutout
    GLuint  shadowTex = 0;                        // shadow map texture reference for impostor bake

    std::vector<Tree> trees;
    std::vector<Tree> bushes;                     // same instance layout as trees
    SpatialGrid       grid;
    TreeOcclusion     occlusion;
    SpatialGrid       bushGrid;
    bool              placed = false;
    // Instance staging, reused every frame (capacity settles, no steady-state allocs)
    std::vector<float> bufBush, bufBushShadow;

    // Runtime LOD distances (defaults mirror the constexprs; overridden by quality tier).
    float treeFade0_ = TREE_FADE0, treeL0End_ = TREE_L0_END;
    float treeFade1_ = TREE_FADE1, treeL1End_ = TREE_L1_END;
    float treeImpFade_ = TREE_IMP_FADE, treeImpEnd_ = TREE_IMP_END;
    float bushFade_ = BUSH_FADE, bushEnd_ = BUSH_END;
    float bushShadowRange_ = BUSH_SHADOW_RANGE;

    bool init(const char* basePath, GLuint shadowTex = 0);   // shaders + meshes + impostor bake (GL ready)
    void applyQuality(const QualitySettings& q);  // runtime LOD distances (FPS_QUALITY)
    void invalidate();                 // active map changed: drop placements/tiles
    void drawLit(const Renderer& r, const Frustum& fr, const glm::vec3& eye);
    void drawShadow(const Frustum& sunFr, const glm::vec3& focus, float time,
                    const glm::mat4& lightSpace, const glm::vec3& sunDir);
    void destroy();

    void buildTrees();
    void buildBushes();
};

// veg_mesh.cpp — build-time helpers.
void   vegBuildTrainingMeadow(std::vector<float>& v, std::vector<unsigned>& idx, bool far, bool lobby);
void   vegBuildBush(std::vector<float>& v, std::vector<unsigned>& idx);
GLuint vegMakeVAO(GLuint vbo, GLuint ebo, GLuint inst);   // 10-float verts + stream
bool   vegBakeImpostor(Vegetation& veg, int type);
// GLSL-mirror of basic.frag's fbm (same float math) so CPU placement masks agree
// with the shader's dirt-field / dry-patch regions.
float  vegFbm(float x, float y);
