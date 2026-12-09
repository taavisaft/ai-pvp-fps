#include "vegetation.h"
#include "renderer.h"
#include "map.h"
#include "game.h"
#include "perf.h"
#include <algorithm>
namespace {
struct ScopeTree {
    int index;
    float priority;
    bool operator<(const ScopeTree& other) const { return priority > other.priority; }
};

float scopeTreePriority(const glm::mat4& vp, const glm::vec3& center, float radius,
                        float projection, float aspect, int height) {
    const glm::vec4 clip = vp * glm::vec4(center, 1.0f);
    if (clip.w <= radius) return 0.0f;
    const float size = projection * radius / (clip.w - radius);
    if (size * height < 128.0f) return 0.0f;
    const float offCenter = glm::length(glm::vec2(clip.x * aspect, clip.y)) / clip.w;
    if (offCenter > .83f + size) return 0.0f;
    return size / (1.0f + 2.0f * offCenter);
}
}

static void pushTree(std::vector<float>& b, const Vegetation::Tree& t) {
    b.insert(b.end(), {t.pos.x, t.pos.y, t.pos.z, t.scale,
                       t.yaw, t.yaw * 0.159f, t.tint, t.interior});
}

static void drawStream(GLuint vao, GLuint stream, GLsizei idxCount,
                       const std::vector<float>& buf) {
    if (buf.empty()) return;
    glBindBuffer(GL_ARRAY_BUFFER, stream);
    glBufferData(GL_ARRAY_BUFFER, buf.size() * sizeof(float), buf.data(),
                 GL_STREAM_DRAW);
    glBindVertexArray(vao);
    glDrawElementsInstanced(GL_TRIANGLES, idxCount, GL_UNSIGNED_INT, nullptr,
                            (GLsizei)(buf.size() / 8));
    glBindVertexArray(0);
}

void Vegetation::drawLit(const Renderer& r, const Frustum& fr, const glm::vec3& eye) {
    if (!placed) { buildTrees(); buildBushes(); buildTrunks(); buildRocks(); }

    const float zoom=r.reflectionPass ? 1.0f : fmaxf(1.0f,fminf(8.0f,
        r.curProj[1][1]*tanf(glm::radians(HIP_FOV)*.5f)));
    const float end0=treeL0End_*(lobbyAssets() ? fminf(zoom,1.5f) : zoom);
    // Imported crowns retain all needle cards; keep the usual handoff as a baseline.
    const float end1=lobbyAssets() ? fminf(treeL1End_,70.0f)*fminf(zoom,2.0f)
                                           : treeL1End_*zoom;
    const bool queryTrees=!r.reflectionPass && gMapId==MAP_LOBBY && occlusion.enabled();
    const bool occlude=queryTrees && !r.wireframe;
    const bool earlyImpostors = earlyTreeImpostors && lobbyAssets();
    const float earlyHandoff = fmaxf(end0, end1 * .75f);
    static const bool scopeMeshes = getenv("FPS_NOSCOPE_TREE_LOD")==nullptr;
    const bool scopeDetail = scopeMeshes && gMapId==MAP_LOBBY && zoom>=6.0f;
    const glm::mat4 viewProjection = scopeDetail ? r.curProj * r.curView : glm::mat4(1.0f);
    const float projection = r.curProj[1][1];
    const float aspect = projection / r.curProj[0][0];
    std::array<ScopeTree,64> scopeTrees;
    auto scopeEnd = scopeTrees.begin();
    if(queryTrees) occlusion.collect(r,eye);
    gVegStats.reset();
    bufBush.clear();
    for(auto& buf:natureLit) buf.clear();
    for (SpeciesStaging* staging : {&speciesL0, &speciesL1, &speciesImp, &speciesShrub})
        for (auto& buf : *staging) buf.clear();
    // MAP_WOLF sees across the whole map: every tree stays drawn, as in the 2 km lobby.
    const float reach = r.reflectionPass ? 420.0f : gMapId == MAP_WOLF ? 4.0f * WOLF_HALF : treeImpEnd_;
    auto pushImpostor = [&](const Tree& t) {
        pushTree(speciesImp[t.type], t);
        ++gVegStats.treesImp;
    };
    grid.forEachVisibleWithin(fr, eye, reach, [&](int i) {
        const Tree& t = trees[i];
        if(occlude && !occlusion.visible(grid.cellIndex(t.pos.x,t.pos.z))) return;
        glm::vec3 d = t.pos - eye;
        float dist = sqrtf(glm::dot(d, d));
        const bool shrub = t.scale < SHRUB_SCALE;
        const auto& mesh = trainingSpruce[t.type];
        const float handoff = earlyImpostors && mesh.impostorAlbedo ? earlyHandoff : end1;
        const float radius = mesh.impostorRadius * t.scale;
        const glm::vec3 center(t.pos.x, t.pos.y + mesh.impostorCenterY * t.scale, t.pos.z);
        if (scopeDetail && dist < handoff && !fr.sphereVisible(center, 1.25f * radius)) return;
        if (shrub && dist < handoff) { pushTree(speciesShrub[t.type], t); gVegStats.treesL1++; }
        if (!shrub && dist < end0 && !r.reflectionPass) { pushTree(speciesL0[t.type], t); gVegStats.treesL0++; }
        if (!shrub && (dist >= end0 || r.reflectionPass) && dist < handoff) { pushTree(speciesL1[t.type], t); gVegStats.treesL1++; }
        if (dist < handoff || dist >= reach) return;
        if (scopeDetail && !shrub) {
            const float priority = scopeTreePriority(viewProjection, center, radius,
                                                     projection, aspect, r.fbH);
            if (priority > 0) {
                if (scopeEnd != scopeTrees.end()) {
                    *scopeEnd++ = {i, priority};
                    std::push_heap(scopeTrees.begin(), scopeEnd);
                    return;
                }
                if (priority > scopeTrees.front().priority) {
                    std::pop_heap(scopeTrees.begin(), scopeEnd);
                    pushImpostor(trees[(scopeEnd-1)->index]);
                    *(scopeEnd-1) = {i, priority};
                    std::push_heap(scopeTrees.begin(), scopeEnd);
                    return;
                }
            }
        }
        pushImpostor(t);
    });
    if (scopeEnd != scopeTrees.begin()) {
        std::sort_heap(scopeTrees.begin(), scopeEnd);
        constexpr int triangleBudgets[] = {240000, 540000, 900000};
        int remaining = triangleBudgets[gQuality.tier];
        for (auto it = scopeTrees.begin(); it != scopeEnd; ++it) {
            const Tree& t = trees[it->index];
            const int triangles = trainingSpruce[t.type].lowCount / 3;
            if (triangles <= remaining) {
                pushTree(speciesL1[t.type], t);
                ++gVegStats.treesL1;
                remaining -= triangles;
            } else {
                pushImpostor(t);
            }
        }
    }
    bushGrid.forEachVisible(fr, [&](int i) {
        const Tree& t = bushes[i];
        glm::vec3 d = t.pos - eye;
        float end=t.type ? (t.type<=3 ? 60.0f : 28.0f) : bushEnd_;
        if (glm::dot(d, d) < end * end) { pushTree(t.type ? natureLit[t.type-1] : bufBush, t); gVegStats.bushes++; }
    });

    vegSh.use();
    vegSh.setMat4(vegSh.locView, r.curView);
    vegSh.setMat4(vegSh.locProj, r.curProj);
    vegSh.setVec3(vegSh.locEye, eye);
    vegSh.setFloat(vegSh.locTime, r.frameTime);
    vegSh.setMat4(vegSh.locLightSpace, r.lightSpace);
    vegSh.setInt(vegSh.locShadowMap, 1);
    vegSh.setInt(vegSh.locUseShadow, 1);
    vegSh.setInt(locBake, 0);
    vegSh.setFloat(vegSh.locClipWater,r.reflectionPass ? TRAINING_POND_Y : 0);
    vegSh.setVec3(vegSh.locSunDir, r.sunDir);
    vegSh.setVec3(vegSh.locSunColor, r.sunColor);
    vegSh.setVec3(vegSh.locSkyZenith, r.skyZenith);
    vegSh.setVec3(vegSh.locSkyHorizon, r.skyHorizon);
    vegSh.setVec3(vegSh.locGroundAmb, r.groundAmbient);
    vegSh.setFloat(vegSh.locFogDist, r.fogDist);
    vegSh.setFloat(vegSh.locFogHeight, r.fogHeightAmt);
    vegSh.setFloat(vegSh.locCloud, r.cloudAmount);
    vegSh.setFloat(vegSh.locExposure, r.exposure);
    vegSh.setFloat(vegSh.locSaturation, r.saturation);
    vegSh.setFloat(vegSh.locHazeCool, r.hazeCool);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, trainingBranchTex);
    vegSh.setInt(locTrainingTree,1);
    glActiveTexture(GL_TEXTURE0);

    vegSh.setFloat(locWind, lobbyAssets() ? 0.0f : 0.05f);
    vegSh.setFloat(locRange, 0.0f);
    glUniform2f(locFadeIn, 0.0f, 0.0f);
    glUniform2f(locFadeOut, 0.0f, 0.0f);
    drawTrainingTreeStream(speciesL0,TRAINING_L0);
    glUniform2f(locFadeIn, 0.0f, 0.0f);
    glUniform2f(locFadeOut, 0.0f, 0.0f);
    drawTrainingTreeStream(speciesShrub,TRAINING_L1);
    drawTrainingTreeStream(speciesL1,TRAINING_L1);

    vegSh.setInt(locTrainingTree,0);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, bushTex);
    glActiveTexture(GL_TEXTURE0);
    vegSh.setFloat(locWind, lobbyAssets() ? 0.0f : 0.06f);
    glUniform2f(locFadeIn, 0.0f, 0.0f);
    glUniform2f(locFadeOut, bushFade_, bushEnd_);
    drawStream(vaoBush, streamBush, bushIdx, bufBush);
    drawNaturePlants(false);
    drawTrunks(fr, eye, false);
    drawRocks(fr, eye, false);

    if(!r.reflectionPass) drawMeadow(r,fr,eye);
    glBindVertexArray(0);

    {
        impSh.use();
        impSh.setFloat(locImpLandscapeHalf, gArenaHalf);
        impSh.setFloat(impSh.locClipWater,r.reflectionPass ? TRAINING_POND_Y : 0);
        impSh.setMat4(impSh.locView, r.curView);
        impSh.setMat4(impSh.locProj, r.curProj);
        impSh.setVec3(impSh.locEye, eye);
        impSh.setFloat(impSh.locTime, r.frameTime);
        impSh.setVec3(impSh.locSunDir, r.sunDir);
        impSh.setVec3(impSh.locSunColor, r.sunColor);
        glActiveTexture(GL_TEXTURE8);
        glBindTexture(GL_TEXTURE_2D, landscapeTex);
        glActiveTexture(GL_TEXTURE0);
        impSh.setVec3(impSh.locSkyZenith, r.skyZenith);
        impSh.setVec3(impSh.locSkyHorizon, r.skyHorizon);
        impSh.setVec3(impSh.locGroundAmb, r.groundAmbient);
        impSh.setFloat(impSh.locFogDist, r.fogDist);
        impSh.setFloat(impSh.locFogHeight, r.fogHeightAmt);
        impSh.setFloat(impSh.locCloud, r.cloudAmount);
        impSh.setFloat(impSh.locExposure, r.exposure);
        impSh.setFloat(impSh.locSaturation, r.saturation);
        impSh.setFloat(impSh.locHazeCool, r.hazeCool);
        glUniform2f(locImpFadeIn, 0.0f, 0.0f);
        glUniform2f(locImpFadeOut, 0.0f, 0.0f);
        drawTrainingTreeStream(speciesImp,TRAINING_IMPOSTOR);
    }
    if(occlude) occlusion.issue(r,fr,eye);
}

void Vegetation::drawShadow(const Frustum& sunFr, const glm::vec3& focus, float time,
                            const glm::mat4& lightSpace, const glm::vec3& sunDir) {
    if (!placed) { buildTrees(); buildBushes(); buildTrunks(); buildRocks(); }

    bufBushShadow.clear();
    spruceShadowImpostors.clear();
    for(auto& buf:natureShadow) buf.clear();
    for (SpeciesStaging* staging : {&speciesShadow, &speciesShadowLow})
        for (auto& buf : *staging) buf.clear();
    const float shadowDetail = treeFade0_ * .4f;
    const bool useProxy = lobbyAssets() && shadowImpSh.program;
    bool anyTree = false;
    grid.forEachVisible(sunFr, [&](int i) {
        const Tree& t = trees[i];
        glm::vec3 d = t.pos - focus;
        float distanceSq = glm::dot(d, d);
        const float proxyDistance = 38.0f + t.yaw * (16.0f / 6.2831853f);
        if (useProxy && t.type == TRAINING_IMPORTED_SPRUCE && distanceSq > proxyDistance * proxyDistance)
            pushTree(spruceShadowImpostors, t);
        else pushTree(distanceSq < shadowDetail * shadowDetail && t.scale >= SHRUB_SCALE ? speciesShadow[t.type] : speciesShadowLow[t.type], t);
        anyTree = true;
    });
    bushGrid.forEachVisible(sunFr, [&](int i) {
        const Tree& t = bushes[i];
        glm::vec3 d = t.pos - focus;
        if (glm::dot(d, d) < bushShadowRange_ * bushShadowRange_)
            pushTree(t.type ? natureShadow[t.type-1] : bufBushShadow, t);
    });
    bool anyNature=false;
    for(const auto& buf:natureShadow) anyNature|=!buf.empty();
    if (!anyTree && bufBushShadow.empty() && !anyNature) return;
    vegDepthSh.use();
    vegDepthSh.setMat4(vegDepthSh.locLightSpace, lightSpace);
    vegDepthSh.setFloat(vegDepthSh.locTime, time);
    glUniform1f(locWindD, lobbyAssets() ? 0.0f : 0.05f);
    vegDepthSh.setFloat(locMeadowRange,0);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, trainingBranchTex);
    vegDepthSh.setInt(locTrainingTreeD,1);
    drawTrainingTreeStream(speciesShadow,TRAINING_SHADOW);
    drawTrainingTreeStream(speciesShadowLow,TRAINING_SHADOW_LOW);
    vegDepthSh.setInt(locTrainingTreeD,0);
    glBindTexture(GL_TEXTURE_2D, bushTex);
    glActiveTexture(GL_TEXTURE0);
    drawStream(vaoBushShadow, streamBushShadow, bushIdx, bufBushShadow);
    drawNaturePlants(true);
    drawTrunks(sunFr, focus, true);
    drawRocks(sunFr, focus, true);
    if (!spruceShadowImpostors.empty()) {
        const auto& mesh = trainingSpruce[TRAINING_IMPORTED_SPRUCE];
        shadowImpSh.use();
        shadowImpSh.setMat4(shadowImpSh.locLightSpace, lightSpace);
        shadowImpSh.setVec3(shadowImpSh.locSunDir, sunDir);
        glUniform2f(locShadowImpBounds, mesh.impostorRadius, mesh.impostorCenterY);
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, mesh.impostorAlbedo);
        glActiveTexture(GL_TEXTURE0);
        glBindBuffer(GL_ARRAY_BUFFER, streamImp);
        glBufferData(GL_ARRAY_BUFFER, spruceShadowImpostors.size() * sizeof(float),
                     spruceShadowImpostors.data(), GL_STREAM_DRAW);
        glBindVertexArray(vaoImp);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)(spruceShadowImpostors.size()/8));
        glBindVertexArray(0);
    }
    // Grass receives world shadows in the lit pass, but does not cast them.
}

void Vegetation::drawNaturePlants(bool shadow) {
    auto& staging=shadow ? natureShadow : natureLit;
    GLuint stream=shadow ? streamBushShadow : streamBush;
    GLuint vao=shadow ? vaoBushShadow : vaoBush;
    for(int type=0;type<NATURE_PLANT_TYPES;++type) {
        const auto& buf=staging[type];
        if(buf.empty()) continue;
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D,type==0 ? trainingBranchTex : bushTex);
        glActiveTexture(GL_TEXTURE0);
        if(!shadow) glUniform2f(locFadeOut,type<3 ? 45.0f : 18.0f,type<3 ? 60.0f : 28.0f);
        glBindBuffer(GL_ARRAY_BUFFER,stream);
        glBufferData(GL_ARRAY_BUFFER,buf.size()*sizeof(float),buf.data(),GL_STREAM_DRAW);
        glBindVertexArray(vao);
        glDrawElementsInstanced(GL_TRIANGLES,natureCount[type],GL_UNSIGNED_INT,
            reinterpret_cast<const void*>(size_t(natureFirst[type])*sizeof(unsigned)),
            GLsizei(buf.size()/8));
    }
    glBindVertexArray(0);
}
