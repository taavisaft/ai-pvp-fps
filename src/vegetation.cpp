#include "vegetation.h"
#include "renderer.h"
#include "texture.h"
#include "map.h"
#include "tree_scatter.h"
#include "perf.h"
#include <cstdio>

static bool loadPair(Shader& sh, const char* base, const char* v, const char* f) {
    char vp[600], fp[600];
    snprintf(vp, sizeof(vp), "%sshaders/%s", base, v);
    snprintf(fp, sizeof(fp), "%sshaders/%s", base, f);
    if (sh.load(vp, fp)) return true;
    snprintf(vp, sizeof(vp), "shaders/%s", v);
    snprintf(fp, sizeof(fp), "shaders/%s", f);
    return sh.load(vp, fp);
}

void Vegetation::applyQuality(const QualitySettings& q) {
    treeFade0_        = q.treeFade0;
    treeL0End_        = q.treeL0End;
    treeFade1_        = q.treeFade1;
    treeL1End_        = q.treeL1End;
    treeImpFade_      = q.treeImpFade;
    treeImpEnd_       = q.treeImpEnd;
    bushFade_         = q.bushFade;
    bushEnd_          = q.bushEnd;
    bushShadowRange_  = q.bushShadowRange;
}

static void uploadMesh(GLuint& vbo, GLuint& ebo, GLsizei& count,
                       const std::vector<float>& v, const std::vector<unsigned>& idx) {
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(float), v.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned), idx.data(),
                 GL_STATIC_DRAW);
    count = (GLsizei)idx.size();
}

bool Vegetation::init(const char* base, GLuint shadow) {
    shadowTex = shadow;
    initMeadowAtlas(base);
    if (!loadPair(vegSh, base, "veg.vert", "veg.frag")) return false;
    if (!loadPair(meadowSh, base, "veg.vert", "meadow.frag")) return false;
    if (!loadPair(impSh, base, "veg_imp.vert", "veg_imp.frag")) return false;
    if (!loadPair(vegDepthSh, base, "veg_depth.vert", "veg_depth.frag")) return false;
    const char* shadowProxy = getenv("FPS_SPRUCE_SHADOW_PROXY");
    if ((!shadowProxy || strcmp(shadowProxy, "0") != 0) &&
        loadPair(shadowImpSh, base, "veg_shadow_imp.vert", "veg_shadow_imp.frag")) {
        shadowImpSh.use();
        glUniform1i(glGetUniformLocation(shadowImpSh.program, "impTex"), 5);
        locShadowImpBounds = glGetUniformLocation(shadowImpSh.program, "impBounds");
    }

    char tp[600];
    snprintf(tp, sizeof(tp), "%stextures/bush_1.png", base);
    bushTex = loadTextureRGBA(tp);
    if (!bushTex) bushTex = loadTextureRGBA("textures/bush_1.png");
    if (!bushTex) { printf("[veg] missing textures/bush_1.png\n"); return false; }
    glBindTexture(GL_TEXTURE_2D, bushTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 5);
    glBindTexture(GL_TEXTURE_2D, 0);
    locWind    = glGetUniformLocation(vegSh.program, "windAmp");
    locRange   = glGetUniformLocation(vegSh.program, "grassRange");
    locFadeIn  = glGetUniformLocation(vegSh.program, "fadeIn");
    locFadeOut = glGetUniformLocation(vegSh.program, "fadeOut");
    locBake    = glGetUniformLocation(vegSh.program, "bake");
    locWindD   = glGetUniformLocation(vegDepthSh.program, "windAmp");
    locMeadowEye = glGetUniformLocation(vegDepthSh.program,"grassEye");
    locMeadowRange = glGetUniformLocation(vegDepthSh.program,"grassRange");
    locStableBroadleaf = glGetUniformLocation(vegSh.program, "stableBroadleaf");
    locImpBounds  = glGetUniformLocation(impSh.program, "impBounds");
    locImpLandscapeHalf = glGetUniformLocation(impSh.program, "landscapeHalf");
    locImpFadeIn  = glGetUniformLocation(impSh.program, "fadeIn");
    locImpFadeOut = glGetUniformLocation(impSh.program, "fadeOut");
    impSh.use();
    glUniform1i(glGetUniformLocation(impSh.program, "landscapeMap"), 8);
    glUniform1i(glGetUniformLocation(impSh.program, "impTex"), 5);      // albedo+alpha atlas
    glUniform1i(glGetUniformLocation(impSh.program, "impNormTex"), 7);  // normal+AO atlas
    vegSh.use();
    glUniform1i(glGetUniformLocation(vegSh.program, "branchTex"), 6);
    glUniform1i(glGetUniformLocation(vegSh.program, "shadowMap"), 1); // shadow depth unit
    meadowSh.use();
    glUniform1i(glGetUniformLocation(meadowSh.program, "branchTex"), 6);
    glUniform1i(glGetUniformLocation(meadowSh.program, "shadowMap"), 1);
    locGrassWind  = glGetUniformLocation(meadowSh.program, "windAmp");
    locGrassRange = glGetUniformLocation(meadowSh.program, "grassRange");
    vegDepthSh.use();
    glUniform1i(glGetUniformLocation(vegDepthSh.program, "branchTex"), 6);

    std::vector<float> v;
    std::vector<unsigned> idx;
    vegBuildBush(v, idx);
    bushes.reserve(1+NATURE_PLANT_TYPES);
    bufBush.reserve(8); bufBushShadow.reserve(8);
    bushIdx=(GLsizei)idx.size();
    for(int type=0;type<NATURE_PLANT_TYPES;++type) {
        natureFirst[type]=(GLsizei)idx.size();
        vegBuildNaturePlant(v,idx,type);
        natureCount[type]=(GLsizei)idx.size()-natureFirst[type];
        printf("[veg] nature %s: %d triangles\n",NATURE_PLANTS[type].name,natureCount[type]/3);
        natureLit[type].reserve(8); natureShadow[type].reserve(8);
    }
    GLsizei total=0;
    uploadMesh(bushVbo, bushEbo, total, v, idx);

    glGenBuffers(1, &streamL0);
    glGenBuffers(1, &streamL1);
    glGenBuffers(1, &streamImp);
    glGenBuffers(1, &streamShadow);
    glGenBuffers(1, &streamBush);
    glGenBuffers(1, &streamBushShadow);
    vaoBush       = vegMakeVAO(bushVbo, bushEbo, streamBush);
    vaoBushShadow = vegMakeVAO(bushVbo, bushEbo, streamBushShadow);

    // Impostor quad: corner.xy + uv, drawn as a 4-vertex triangle strip.
    const float quad[16] = {-0.5f, 0, 0, 0,  0.5f, 0, 1, 0,
                            -0.5f, 1, 0, 1,  0.5f, 1, 1, 1};
    glGenBuffers(1, &quadVbo);
    glGenVertexArrays(1, &vaoImp);
    glBindVertexArray(vaoImp);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (void*)8);
    glBindBuffer(GL_ARRAY_BUFFER, streamImp);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 32, (void*)0);
    glVertexAttribDivisor(4, 1);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, 32, (void*)16);
    glVertexAttribDivisor(5, 1);
    glBindVertexArray(0);

    if(!initTrainingTrees(base)) return false;
    initTrunks(base);
    initRocks(base);
    occlusion.init(base);
    return true;
}

// Deterministic spruce scatter: one candidate per ~7 m cell, kept by the pine
// biome density (plus rare lone stragglers), rejected on water/sand, steep
// slopes and alpine height. Same math every launch — no sync, no assets.
void Vegetation::buildTrees() {
    placed = true;
    trees.clear();
    // Placement now lives in tree_scatter.cpp (shared with the server, so collision
    // matches). setMap() fills gTrees; consume it here for the rendered instances.
    if (gTrees.empty()) buildTreeColliders();   // safety if drawn before a setMap
    trees.reserve(gTrees.size());
    for (const TreeInstance& g : gTrees) {
        float biome = gMapId == MAP_LOBBY ? trainingForest(g.x, g.z)
                    : gMapId == MAP_WOLF  ? wolfForest(g.x, g.z)
                                          : pineForestBiome(g.x, g.z);
        int type = gMapId == MAP_LOBBY ? trainingTreeType(g.x, g.z)
                 : gMapId == MAP_WOLF  ? wolfTreeType(g.x, g.z, biome)
                                       : taigaTreeType(g.x, g.z, biome);
        float interior = fminf(1.0f, fmaxf(0.0f, (biome - .58f) / .30f));
        trees.push_back({{g.x, g.y, g.z}, g.scale, g.yaw, g.tint, (uint8_t)type, interior});
    }
    reserveTrainingStaging();

    float half  = gArenaHalf;
    int   cells = 64;
    float yMax  = 110.0f;
    for (const Tree& t : trees) yMax = fmaxf(yMax, t.pos.y + t.scale * 1.1f + 1.0f);
    grid.init(half, cells, 0.0f, yMax);
    for (int i = 0; i < (int)trees.size(); i++)
        grid.insert(trees[i].pos.x, trees[i].pos.z, i);
    occlusion.reset();
    if(occlusion.enabled()) for(const Tree& t:trees) {
        const auto& mesh=trainingSpruce[t.type];
        float radius=fmaxf(mesh.radius*1.6f,trainingTreeWidth(t.type)*.5f)*t.scale+2.0f;
        float bottom=(mesh.minY-.4f)*t.scale-2.0f;
        float top=fmaxf(mesh.maxY+.4f,1.10f)*t.scale+2.0f;
        occlusion.add(grid.cellIndex(t.pos.x,t.pos.z),
                      t.pos+glm::vec3(-radius,bottom,-radius),
                      t.pos+glm::vec3(radius,top,radius));
    }
    printf("[veg] %d trees (shared scatter)\n", (int)trees.size());
    logTrainingTreeMix();
}

// Deterministic bush scatter, forest-edge biased: b*(1-b) peaks where the pine
// biome thins out (stand edges, clearings) — that's where real undergrowth gets
// light. A small flat term dots the open meadows. Same no-sync/no-asset rules as
// the tree scatter.
void Vegetation::buildBushes() {
    bushes.clear();
    if (gMapId == MAP_LOBBY) {
        bushes.push_back({{NATURE_BUSH_X,terrainHeight(NATURE_BUSH_X,NATURE_BUSH_Z)-.04f,
                           NATURE_BUSH_Z},1.0f,0,1.0f});
        bushGrid.init(LOBBY_HALF, 16, 0.0f, 32.0f);
        for(int type=0;type<NATURE_PLANT_TYPES;++type) {
            const auto& p=NATURE_PLANTS[type];
            bushes.push_back({{p.x,terrainHeight(p.x,p.z)-.01f,p.z},1,0,1,uint8_t(type+1)});
        }
        for(int i=0;i<int(bushes.size());++i)
            bushGrid.insert(bushes[i].pos.x,bushes[i].pos.z,i);
        return;
    }
    const float half = gArenaHalf;
    const float STEP = gMapId == MAP_WOLF ? 11.0f : 7.0f;
    const float maxH = gMapId == MAP_WOLF ? 420.0f : 95.0f;
    const int n = (int)(2.0f * half / STEP);
    for (int iz = 0; iz < n; iz++)
        for (int ix = 0; ix < n; ix++) {
            float x = -half + (ix + 0.5f) * STEP + (mapRand(ix, iz, 51) - 0.5f) * (STEP * 0.85f);
            float z = -half + (iz + 0.5f) * STEP + (mapRand(ix, iz, 52) - 0.5f) * (STEP * 0.85f);
            float b = gMapId == MAP_WOLF ? wolfForest(x, z) : pineForestBiome(x, z);
            float dens = b * (1.0f - b) * 2.4f + 0.028f;
            if (mapRand(ix, iz, 53) > dens) continue;
            float h = terrainHeight(x, z);
            if (h < 1.9f || h > maxH) continue;
            float gx = (terrainHeight(x + 2.0f, z) - terrainHeight(x - 2.0f, z)) * 0.25f;
            float gz = (terrainHeight(x, z + 2.0f) - terrainHeight(x, z - 2.0f)) * 0.25f;
            if (gx * gx + gz * gz > 0.30f) continue;
            Tree t;
            t.pos   = {x, h - 0.04f, z};
            t.scale = 0.5f + mapRand(ix, iz, 54) * 0.7f;   // 0.5-1.2 m tall
            t.yaw   = mapRand(ix, iz, 55) * 6.2831853f;
            t.tint  = 0.85f + mapRand(ix, iz, 56) * 0.35f;
            // Reuse the lobby's authored shrubs and flowers in their habitats.
            // Detailed plants stay sparse and keep their shorter draw distances.
            float pick = mapRand(ix, iz, 57);
            if (b < .35f && pick < .55f) {
                t.type = uint8_t(4 + int(mapRand(ix, iz, 58) * 2.99f));
                t.scale = .80f + mapRand(ix, iz, 54) * .35f;
            } else if (pick < .22f || gMapId == MAP_WOLF) {
                t.type = uint8_t(1 + int(mapRand(ix, iz, 58) * 2.99f));
                t.scale = .70f + mapRand(ix, iz, 54) * .40f;
            }
            bushes.push_back(t);
        }
    float minY=0, maxY=3;
    size_t counts[1+NATURE_PLANT_TYPES]{};
    for (const Tree& t : bushes) {
        minY=fminf(minY,t.pos.y); maxY=fmaxf(maxY,t.pos.y+3);
        ++counts[t.type];
    }
    // Reserve every staging bucket before the first visible/shadow pass.
    bufBush.reserve(counts[0]*8); bufBushShadow.reserve(counts[0]*8);
    for(int type=0;type<NATURE_PLANT_TYPES;++type) {
        natureLit[type].reserve(counts[type+1]*8);
        natureShadow[type].reserve(counts[type+1]*8);
    }
    bushGrid.init(half, gMapId == MAP_WOLF ? 64 : 32, minY, maxY);
    for (int i = 0; i < (int)bushes.size(); i++)
        bushGrid.insert(bushes[i].pos.x, bushes[i].pos.z, i);
    printf("[veg] scattered %d bushes\n", (int)bushes.size());
}

void Vegetation::invalidate() {
    occlusion.reset();
    placed = false;
    landscapeSun = glm::vec3(0);
    trees.clear();
    grid.clear();
    bushes.clear();
    bushGrid.clear();
    trunks.clear();
    trunkGrid.clear();
    rocks.clear();
    rockGrid.clear();
}

void Vegetation::destroy() {
    occlusion.destroy();
    destroyMeadow();
    destroyLandscape();
    destroyTrainingTrees();
    destroyTrunks();
    destroyRocks();
    GLuint vaos[] = {vaoImp, vaoBush, vaoBushShadow};
    for (GLuint v : vaos) if (v) glDeleteVertexArrays(1, &v);
    GLuint bufs[] = {quadVbo,
                     bushVbo, bushEbo,
                     streamL0, streamL1, streamImp, streamShadow,
                     streamBush, streamBushShadow};
    for (GLuint b : bufs) if (b) glDeleteBuffers(1, &b);
    vaoImp = vaoBush = vaoBushShadow = 0;
    quadVbo = 0;
    bushVbo = bushEbo = 0;
    streamL0 = streamL1 = streamImp = streamShadow = 0;
    streamBush = streamBushShadow = 0;
    if (bushTex) glDeleteTextures(1, &bushTex);
    bushTex = 0;
    vegSh.destroy();
    meadowSh.destroy();
    impSh.destroy();
    vegDepthSh.destroy();
    shadowImpSh.destroy();
    trees.clear();
    grid.clear();
    bushes.clear();
    bushGrid.clear();
    placed = false;
}
