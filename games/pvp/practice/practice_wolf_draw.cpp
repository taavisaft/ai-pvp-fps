#include "practice_wolf.h"
#include "renderer.h"
#include "terrain.h"
#include "wolf_render.h"

using J = QuadrupedGait;

void PracticeWolf::draw(Renderer& r, const Frustum& frustum, bool debug) const {
    const auto& j = body.p;
    glm::vec3 low = j[0], high = low;
    for (const glm::vec3& p : j) {
        low = glm::min(low, p);
        high = glm::max(high, p);
    }
    if (!frustum.aabbVisible((low + high) * .5f, (high - low) * .5f + glm::vec3(.25f))) return;

    drawWolfBody(r, j.data(), jaw, ears);
    if (!debug || r.active == &r.depthShader) return;
    for (const auto& f : gait.feet)
        r.drawCube(f.planted ? f.pos : f.goal, glm::vec3(.045f),
                   f.planted ? glm::vec3(.2f, .9f, .3f) : glm::vec3(.95f, .2f, .15f));
    glm::vec3 com = glm::mix(j[J::Pelvis], j[J::Chest], .55f);
    com.y = terrainHeight(com.x, com.z) + .02f;
    static const glm::vec3 gaitColor[] = {{1, 1, 1}, {1, .85f, .2f}, {1, .3f, .1f}};
    r.drawCube(com, glm::vec3(.06f, .02f, .06f), gaitColor[gait.gait % 3]);
    static const glm::vec3 stateColor[] = {{.2f, .9f, .3f}, {.95f, .2f, .15f}, {1, .8f, .2f}, {.2f, .2f, .2f}};
    glm::vec3 strength = j[J::NeckBase] + glm::vec3(0, .25f, 0);
    r.drawCube(strength, glm::vec3(.03f, .2f * body.strength + .01f, .03f), stateColor[body.state]);
}
