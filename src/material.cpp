#include "material.h"
#include "texture.h"
#include <SDL.h>
#include <cstdio>
#include <string>

bool MaterialLib::init() {
    // Per material: try textures/<name>.png then .jpg (stb decodes both); fall back to
    // the procedural generator when no file is present. Loaded images carry their own
    // color, so their tint is neutralised; procedural paths keep the tints set below.
    struct Entry { MaterialId id; const char* name; GLuint (*proc)(); };
    const Entry table[] = {
        {MAT_GROUND,   "ground",   makeGroundTexture},
        {MAT_CONCRETE, "concrete", makeConcreteTexture},
        {MAT_METAL,    "metal",    makeMetalTexture},
        {MAT_WOOD,     "wood",     makeWoodTexture},
        {MAT_ROCK,     "rock",     makeRockTexture},
        {MAT_DIRT,     "dirt",     makeDirtTexture},
    };

    mats[MAT_GROUND].tint   = {1.0f, 1.0f, 1.0f};
    mats[MAT_CONCRETE].tint = {1.0f, 1.0f, 1.0f};
    mats[MAT_METAL].tint    = {0.85f, 0.88f, 0.92f};
    mats[MAT_WOOD].tint     = {1.0f, 1.0f, 1.0f};
    mats[MAT_ROCK].tint     = {1.0f, 1.0f, 1.0f};
    mats[MAT_DIRT].tint     = {1.0f, 1.0f, 1.0f};

    for (const Entry& e : table) {
        std::string base = std::string("textures/") + e.name;
        GLuint tex = loadTexture((base + ".png").c_str());
        if (!tex) tex = loadTexture((base + ".jpg").c_str());
        if (tex) {
            mats[e.id].tint = {1.0f, 1.0f, 1.0f};        // image has its own color
            if (e.id == MAT_GROUND) {
                groundHasImage = true;
                mats[e.id].tint = {1.0f, 1.0f, 1.0f};
            }
            printf("material: loaded image for %s\n", e.name);
        } else {
            tex = e.proc();                              // procedural fallback
        }
        mats[e.id].tex = tex;
    }

    mats[MAT_GROUND].tile   = 3.5f;
    mats[MAT_CONCRETE].tile = 1.0f;
    mats[MAT_METAL].tile    = 1.0f;
    mats[MAT_WOOD].tile     = 0.8f;
    mats[MAT_ROCK].tile     = 1.5f;
    mats[MAT_DIRT].tile     = 1.5f;

    mats[MAT_GROUND].spec   = 0.0f;
    mats[MAT_CONCRETE].spec = 0.05f;
    mats[MAT_METAL].spec    = 0.35f;
    mats[MAT_WOOD].spec     = 0.02f;
    mats[MAT_ROCK].spec     = 0.04f;
    mats[MAT_DIRT].spec     = 0.0f;

    for (int i = 0; i < MAT_COUNT; i++) {
        if (!mats[i].tex) {
            fprintf(stderr, "material: failed to create texture %d\n", i);
            destroy();
            return false;
        }
    }

    // Four woodland floor materials in one binding: moss/needles/leaves/soil.
    char forestPath[768];
    const char* exeBase = SDL_GetBasePath();
    snprintf(forestPath,sizeof(forestPath),"%stextures/environment/forest_ground_1k.jpg",
             exeBase ? exeBase : "");
    forestGroundTex=loadTexture(forestPath);
    if(!forestGroundTex) forestGroundTex=loadTexture("textures/environment/forest_ground_1k.jpg");
    if(!forestGroundTex) forestGroundTex=mats[MAT_GROUND].tex;
    snprintf(forestPath, sizeof(forestPath), "%stextures/environment/woodland_floor_atlas.png",
             exeBase ? exeBase : "");
    woodlandGroundTex = loadTexture(forestPath);
    if (!woodlandGroundTex)
        woodlandGroundTex = loadTexture("textures/environment/woodland_floor_atlas.png");
    if (!woodlandGroundTex) {
        fprintf(stderr, "material: woodland floor atlas missing, using ground fallback\n");
        woodlandGroundTex = mats[MAT_GROUND].tex;
    } else {
        glBindTexture(GL_TEXTURE_2D,woodlandGroundTex);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,6);
        // Atlas filtering uses explicit, quadrant-safe footprints in the shader.
        glTexParameterf(GL_TEXTURE_2D,0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */,1.0f);
        printf("material: loaded woodland floor atlas\n");
    }
    snprintf(forestPath, sizeof(forestPath), "%stextures/training_meadow_ground.png",
             exeBase ? exeBase : "");
    trainingGroundTex = loadTexture(forestPath);
    if (!trainingGroundTex) trainingGroundTex = loadTexture("textures/training_meadow_ground.png");
    SDL_free((void*)exeBase);
    return true;
}

bool MaterialLib::ensureWolfPBR() {
    if (wolfPbrAttempted) return wolfAlbedoArray && wolfNrmArray;
    wolfPbrAttempted = true;
    static const char* kLayers[6] = {"grass", "forest", "dirt", "rock", "gravel", "snow"};
    const char* exeBase = SDL_GetBasePath();
    std::string roots[3] = {
        std::string(exeBase ? exeBase : "") + "textures/wolf_terrain/",
        "textures/wolf_terrain/",
        "models/textures/wolf_terrain/"
    };
    SDL_free((void*)exeBase);
    for (const std::string& root : roots) {
        std::string aStr[6], nStr[6];
        const char* aPtr[6];
        const char* nPtr[6];
        for (int i = 0; i < 6; ++i) {
            aStr[i] = root + kLayers[i] + "_albedo.png";
            nStr[i] = root + kLayers[i] + "_nrm.png";
            aPtr[i] = aStr[i].c_str();
            nPtr[i] = nStr[i].c_str();
        }
        GLuint a = loadTextureArrayRGBA(aPtr, 6, 2048);
        if (!a) continue;
        GLuint n = loadTextureArrayRGBA(nPtr, 6, 2048);
        if (!n) { destroyTexture(a); continue; }
        wolfAlbedoArray = a;
        wolfNrmArray = n;
        printf("material: loaded MAP_WOLF 2K PBR terrain arrays (6 layers)\n");
        return true;
    }
    fprintf(stderr, "material: MAP_WOLF 2K PBR terrain arrays missing, using fallback\n");
    return false;
}

void MaterialLib::bind(MaterialId id) const {
    int i = (int)id;
    if (i < 0 || i >= MAT_COUNT) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, mats[i].tex);
}

void MaterialLib::destroy() {
    if (wolfAlbedoArray) destroyTexture(wolfAlbedoArray);
    if (wolfNrmArray) destroyTexture(wolfNrmArray);
    wolfAlbedoArray = wolfNrmArray = 0;
    wolfPbrAttempted = false;
    if(woodlandGroundTex && woodlandGroundTex!=mats[MAT_GROUND].tex)
        destroyTexture(woodlandGroundTex);
    woodlandGroundTex=0;
    if (trainingGroundTex) destroyTexture(trainingGroundTex);
    trainingGroundTex = 0;
    if (forestGroundTex && forestGroundTex != mats[MAT_GROUND].tex)
        destroyTexture(forestGroundTex);
    forestGroundTex = 0;
    for (int i = 0; i < MAT_COUNT; i++) {
        destroyTexture(mats[i].tex);
        mats[i].tex = 0;
    }
}
