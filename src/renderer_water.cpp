// MAP_WOLF river/lake surface: planar reflection shared with the pond target.
#include "renderer.h"
#include "map.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cstdio>
#include <cstdlib>

bool Renderer::initWater(const char* base) {
    char v[768], f[768];
    snprintf(v, sizeof(v), "%sshaders/pond.vert", base);
    snprintf(f, sizeof(f), "%sshaders/water.frag", base);
    if (!waterShader.load(v, f) && !waterShader.load("shaders/pond.vert", "shaders/water.frag")) return false;
    waterReflectionLoc = glGetUniformLocation(waterShader.program, "reflectionMap");
    waterCaptureVPLoc = glGetUniformLocation(waterShader.program, "captureVP");
    waterMixLoc = glGetUniformLocation(waterShader.program, "reflectionMix");
    return true;
}

void Renderer::drawWaterReflection(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye) {
    static const bool noReflection = getenv("FPS_NOREFLECT") != nullptr;
    pondReflectionMix = 0;
    if (noReflection || gMapId != MAP_WOLF || eye.y < SEA_LEVEL + 0.05f) { pondCache.invalidate(); return; }
    pondReflectionMix = 1;
    if (!pondCache.needsCapture(view, proj, eye)) return;
    pondCache.capture(view, proj, eye, SEA_LEVEL);
    glm::mat4 reflected = view * glm::scale(glm::mat4(1), {1, -1, 1});
    glm::vec3 reflectedEye(eye.x, 2 * SEA_LEVEL - eye.y, eye.z);
    glBindFramebuffer(GL_FRAMEBUFFER, pondFBO);
    glViewport(0, 0, POND_W, POND_H);
    reflectionPass = true;
    beginFrame(reflected, proj, reflectedEye);
    drawSky(reflected, proj, reflectedEye);
    glDisable(GL_CULL_FACE);
    Frustum fr = Frustum::fromVP(proj * reflected);
    drawTerrain(fr, reflectedEye);
    drawVegetation(fr, reflectedEye);
    reflectionPass = false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbW, fbH);
    glEnable(GL_CULL_FACE);
}

void Renderer::drawLake() {
    const float span = WOLF_VISTA_HALF / 50.0f;   // quad half-extent is 50
    waterShader.use();
    waterShader.setMat4(waterShader.locModel, glm::scale(
        glm::translate(glm::mat4(1), {0, SEA_LEVEL, 0}), {span, 1, span}));
    waterShader.setMat4(waterShader.locView, curView);
    waterShader.setMat4(waterShader.locProj, curProj);
    waterShader.setMat4(waterCaptureVPLoc, pondCache.captureVP);
    waterShader.setFloat(waterShader.locTime, frameTime);
    waterShader.setFloat(waterMixLoc, pondReflectionMix);
    waterShader.setVec3(waterShader.locSunDir, sunDir);
    waterShader.setVec3(waterShader.locSunColor, sunColor);
    waterShader.setVec3(waterShader.locSkyZenith, skyZenith);
    waterShader.setVec3(waterShader.locSkyHorizon, skyHorizon);
    waterShader.setFloat(waterShader.locFogDist, fogDist);
    waterShader.setFloat(waterShader.locFogHeight, fogHeightAmt);
    waterShader.setFloat(waterShader.locExposure, exposure);
    waterShader.setFloat(waterShader.locSaturation, saturation);
    waterShader.setFloat(waterShader.locHazeCool, hazeCool);
    waterShader.setVec3(waterShader.locEye, glm::vec3(glm::inverse(curView)[3]));
    waterShader.setInt(waterReflectionLoc, 7);
    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_2D, pondTexture);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    ground.draw();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    shader.use();
}
