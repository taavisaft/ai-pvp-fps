#include "animal_models.h"
#include "practice_wolf.h"
#include "renderer.h"
#include "terrain.h"
#include "wolf_render.h"

namespace {
using J = QuadrupedGait;
const glm::vec3 Coat(.34f, .32f, .29f), Back(.22f, .21f, .20f), Paw(.16f, .15f, .14f);

// Unit cube stretched from a to b, `side` fixes its roll, `lift` raises it off the axis.
glm::mat4 span(glm::vec3 a, glm::vec3 b, float width, float height, glm::vec3 side, float lift = 0) {
    glm::vec3 z = b - a;
    float length = glm::length(z);
    z = length > 1e-4f ? z / length : glm::vec3(0, 0, 1);
    glm::vec3 x = side - z * glm::dot(side, z);
    x = glm::dot(x, x) > 1e-6f ? glm::normalize(x) : glm::vec3(1, 0, 0);
    glm::vec3 y = glm::cross(z, x);
    glm::vec3 c = (a + b) * .5f + y * lift;
    return glm::mat4(glm::vec4(x * width, 0), glm::vec4(y * height, 0),
                     glm::vec4(z * length, 0), glm::vec4(c, 1));
}

// Fallback body without the skinned mesh (FPS_WOLF_BOXES=1 or missing files).
void drawBoxes(Renderer& r, const glm::vec3* j, glm::vec3 side) {
    const glm::vec3 waist = glm::mix(j[J::Pelvis], j[J::Chest], .45f);
    r.drawCubeModel(span(j[J::Pelvis] - (j[J::Chest] - j[J::Pelvis]) * .12f, waist, .21f, .24f, side, .05f), Coat);
    r.drawCubeModel(span(waist, j[J::Chest] + (j[J::Chest] - j[J::Pelvis]) * .1f, .23f, .32f, side, .02f), Coat);
    r.drawCubeModel(span(j[J::Pelvis], j[J::Chest], .12f, .06f, side, .17f), Back);
    r.drawCubeModel(span(j[J::Chest], j[J::NeckBase], .17f, .22f, side), Coat);
    r.drawCubeModel(span(j[J::NeckBase], j[J::Head], .13f, .15f, side), Coat);

    const glm::vec3 snout = j[J::Muzzle] - j[J::Head];
    const glm::vec3 skullEnd = j[J::Head] + snout * .5f;
    r.drawCubeModel(span(j[J::Head] - snout * .1f, skullEnd, .14f, .12f, side), Coat);
    r.drawCubeModel(span(skullEnd, j[J::Muzzle], .065f, .065f, side, -.012f), Coat);
    r.drawCubeModel(span(j[J::Muzzle] - snout * .08f, j[J::Muzzle], .04f, .035f, side, .005f), Paw);
    glm::vec3 earSide = glm::normalize(side) * .042f;
    glm::vec3 earUp = glm::normalize(glm::cross(glm::normalize(side), snout)) * .08f;
    if (earUp.y < 0) earUp = -earUp;
    for (float s : {-1.f, 1.f}) {
        glm::vec3 base = j[J::Head] + snout * .05f + earSide * s;
        r.drawCubeModel(span(base, base + earUp, .035f, .018f, side), Back);
    }

    for (int leg = 0; leg < 4; ++leg) {
        const int b = J::FrontLeft + 4 * leg;
        const bool hind = leg >= 2;
        r.drawCubeModel(span(j[b] + glm::vec3(0, .05f, 0), j[b + 1], hind ? .09f : .075f,
                             hind ? .13f : .08f, side), Coat);
        r.drawCubeModel(span(j[b + 1], j[b + 2], .05f, .055f, side), Coat);
        r.drawCubeModel(span(j[b + 2], j[b + 3], .036f, .04f, side), Coat);
        glm::vec3 toe = glm::normalize(glm::cross(glm::vec3(0, 1, 0), side)) * .06f;
        r.drawCubeModel(span(j[b + 3] - toe * .3f, j[b + 3] + toe, .055f, .03f, side), Paw);
    }
    for (int i = 0; i < 3; ++i)
        r.drawCubeModel(span(j[J::Tail + i], j[J::Tail + i + 1], .075f - .008f * i,
                             .075f - .008f * i, side), i == 2 ? Back : Coat);
}
}

// Skinned mesh from the physics joints. Jaw and ears are not physical: they
// keep their rest placement in the head's frame, opened or laid back by `jaw`
// (0..1) and `ears` (-1 back .. 1 pricked forward).
static void drawSkinned(Renderer& r, SkinnedAnimalModel& model, const glm::vec3* j, glm::vec3 left,
                 float jaw, float ears) {
    using Span = SkinnedAnimalModel::Span;
    Span rig[26] = {{j[J::Pelvis], j[J::SpineA]}, {j[J::SpineA], j[J::SpineB]}, {j[J::SpineB], j[J::Chest]},
                    {j[J::NeckBase], j[J::NeckMid]}, {j[J::NeckMid], j[J::Head]}, {j[J::Head], j[J::Muzzle]}};
    // Head frames, rest (model space, +X left) and posed.
    const Span& restHead = model.rest(5);
    const glm::vec3 rf = glm::normalize(restHead[1] - restHead[0]);
    const glm::vec3 rl = glm::normalize(glm::vec3(1, 0, 0) - rf * rf.x), ru = glm::cross(rf, rl);
    // The head and neck take their roll from the body's up, not its side: turned
    // round 90 degrees the head points along the side axis, which cannot fix a roll.
    const glm::vec3 spine = glm::normalize(j[J::Chest] - j[J::Pelvis]);
    const glm::vec3 up = glm::normalize(glm::cross(spine, left));
    auto sideOf = [&](glm::vec3 dir) {
        const glm::vec3 s = glm::cross(up, dir);
        return glm::dot(s, s) > .04f * glm::dot(dir, dir) ? glm::normalize(s)
                                                        : glm::normalize(left - dir * glm::dot(left, dir) / glm::dot(dir, dir));
    };
    const glm::vec3 f = glm::normalize(j[J::Muzzle] - j[J::Head]);
    const glm::vec3 l = sideOf(f), u = glm::cross(f, l);
    auto place = [&](glm::vec3 p) {
        glm::vec3 d = p - restHead[0];
        return j[J::Head] + f * glm::dot(d, rf) + u * glm::dot(d, ru) + l * glm::dot(d, rl);
    };
    // Positive angles about the left axis tip forward-pointing parts down.
    auto swing = [&](Span s, float degrees) {
        glm::vec3 a = place(s[0]), v = place(s[1]) - a;
        float t = glm::radians(degrees);
        return Span{a, a + v * cosf(t) + glm::cross(l, v) * sinf(t) + l * glm::dot(l, v) * (1 - cosf(t))};
    };
    rig[6] = swing(model.rest(6), 32.f * jaw);
    const float earAngle = ears > 0 ? 15.f * ears : 60.f * ears;
    rig[7] = swing(model.rest(7), earAngle);
    rig[8] = swing(model.rest(8), earAngle);
    rig[9] = {j[J::ScapulaLeft], j[J::FrontLeft]};
    rig[10] = {j[J::ScapulaRight], j[J::FrontRight]};
    int bone = 11;
    for (int hip : {J::FrontLeft, J::FrontRight, J::HindLeft, J::HindRight})
        for (int k = 0; k < 3; ++k) rig[bone++] = {j[hip + k], j[hip + k + 1]};
    for (int k = 0; k < 3; ++k) rig[bone++] = {j[J::Tail + k], j[J::Tail + k + 1]};
    glm::vec3 sides[26];
    for (glm::vec3& s : sides) s = left;
    sides[3] = sideOf(j[J::NeckMid] - j[J::NeckBase]);
    sides[4] = sideOf(j[J::Head] - j[J::NeckMid]);
    for (int b = 5; b <= 8; ++b) sides[b] = l;    // skull, jaw and ears share the head's frame
    model.draw(r, rig, sides);
}

void drawWolfBody(Renderer& r, const glm::vec3* j, float jaw, float ears) {
    glm::vec3 side = j[J::FrontRight] - j[J::FrontLeft] + j[J::HindRight] - j[J::HindLeft];
    if (gAnimalModels.wolf.available() && gAnimalModels.wolf.boneCount() == 26)
        drawSkinned(r, gAnimalModels.wolf, j, -side, jaw, ears);
    else drawBoxes(r, j, side);
}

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
