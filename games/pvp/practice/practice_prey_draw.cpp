#include "animal_models.h"
#include "practice_prey.h"
#include "renderer.h"
#include <cstdio>

namespace {
using J = QuadrupedGait;

glm::mat4 span(glm::vec3 a, glm::vec3 b, float width) {
    glm::vec3 z = b - a;
    float length = glm::length(z);
    z = length > 1e-4f ? z / length : glm::vec3(0, 0, 1);
    glm::vec3 x = fabsf(z.y) < .9f ? glm::normalize(glm::cross(glm::vec3(0, 1, 0), z)) : glm::vec3(1, 0, 0);
    glm::vec3 y = glm::cross(z, x);
    return glm::mat4(glm::vec4(x * width, 0), glm::vec4(y * width, 0),
                     glm::vec4(z * length, 0), glm::vec4((a + b) * .5f, 1));
}
}

void PracticePrey::draw(Renderer& r, const Frustum& frustum, bool debug) const {
    const auto& j = body.p;
    glm::vec3 low = j[0], high = low;
    for (const glm::vec3& p : j) { low = glm::min(low, p); high = glm::max(high, p); }
    if (!frustum.aabbVisible((low + high) * .5f, (high - low) * .5f + glm::vec3(.4f))) return;

    if (gAnimalModels.prey.available()) {
        // The skinned rig names legs from the deer's other side: swap left and right.
        PracticeDeerModel::Rig rig{{ {j[J::Pelvis], j[J::Chest]}, {j[J::Chest], j[J::NeckBase]},
                                     {j[J::NeckBase], j[J::Head]}, {j[J::Head], j[J::Muzzle]} }};
        int bone = 4;
        for (int hip : {J::FrontRight, J::FrontLeft, J::HindRight, J::HindLeft})
            for (int k = 0; k < 3; ++k, ++bone) rig[bone] = {j[hip + k], j[hip + k + 1]};
        glm::vec3 side = j[J::FrontLeft] - j[J::FrontRight] + j[J::HindLeft] - j[J::HindRight];
        gAnimalModels.prey.draw(r, rig, side, clock, mode == Graze ? 1.f : 0.f);
    } else {
        for (int i = 0; i < body.boneCount; ++i)
            r.drawCubeModel(span(j[body.links[i].a], j[body.links[i].b], i == 0 ? .3f : .07f), {.55f, .40f, .27f});
    }
    if (!debug || r.active == &r.depthShader) return;
    glm::vec3 bar = j[J::NeckBase] + glm::vec3(0, .35f, 0);
    r.drawCube(bar, glm::vec3(.03f, .25f * health + .01f, .03f), bite >= 0 ? glm::vec3(.95f, .2f, .15f) : glm::vec3(.2f, .9f, .3f));
}

// Head, neck and torso shots kill; leg shots wound and slow it.
void PracticePrey::hit(int bone, glm::vec3 direction) {
    if (!alive()) return;
    const auto& link = body.links[bone];
    const bool lethal = QuadrupedBody::vital(bone);
    for (int i : {link.a, link.b}) body.push(i, direction * (lethal ? 3.f : 2.f), 1.f / 60.f);
    health = lethal ? 0.f : health - .4f;
    if (health <= 0) { body.kill(); mode = Down; }
    else { body.stagger(.3f); mode = Flee; }
    if (log) printf("[deer] shot bone %d -> %s\n", bone, health <= 0 ? "dead" : "wounded");
}

PracticeBulletTarget PracticePrey::bulletTarget() {
    return {this,
        [](const void* context, const glm::vec3& a, const glm::vec3& b, float& best) {
            return static_cast<const PracticePrey*>(context)->body.sweep(a, b, best);
        },
        [](void* context, int bone, const glm::vec3& direction) {
            static_cast<PracticePrey*>(context)->hit(bone, glm::normalize(direction));
        }};
}
