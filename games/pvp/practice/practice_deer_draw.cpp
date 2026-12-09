#include "animal_models.h"
#include "practice_deer.h"
#include "renderer.h"
#include <glm/gtc/matrix_transform.hpp>

void PracticeDeer::draw(Renderer& renderer, const Frustum& frustum, bool hitboxes) const {
    glm::vec3 low = joints[0], high = low;
    for (const glm::vec3& point : joints) {
        low = glm::min(low, point);
        high = glm::max(high, point);
    }
    if (!frustum.aabbVisible((low + high) * .5f, (high - low) * .5f + glm::vec3(.65f)))
        return;

    const bool shadow = renderer.active == &renderer.depthShader;
    if (gAnimalModels.deer.available()) {
        PracticeDeerModel::Rig pose{{ {joints[Pelvis], joints[Chest]}, {joints[Chest], joints[NeckBase]},
                                     {joints[NeckBase], joints[Poll]}, {joints[Poll], joints[Muzzle]} }};
        int bone = 4;
        for (int hip : {FrontLeft, FrontRight, HindLeft, HindRight})
            for (int segment = 0; segment < 3; ++segment, ++bone)
                pose[bone] = {joints[hip + segment], joints[hip + segment + 1]};
        glm::vec3 side = joints[FrontRight] - joints[FrontLeft] + joints[HindRight] - joints[HindLeft];
        gAnimalModels.deer.draw(renderer, pose, side, clock, graze);
        if (!shadow && hitboxes && !dead) {
            for (const Bone& bone : bones) {
                HitRegion box = region(bone);
                renderer.drawCubeModelTranslucent(glm::scale(box.M, 2.f * box.half), {.16f, .86f, .44f}, .26f);
            }
        }
        return;
    }
    if (shadow) return;
    const glm::vec3 boneColor = dead ? glm::vec3(.83f, .44f, .31f) : glm::vec3(.96f, .87f, .68f);
    const glm::vec3 jointColor = dead ? glm::vec3(.94f, .24f, .15f) : glm::vec3(.99f, .56f, .19f);
    std::array<HitRegion, BoneCount> regions;
    for (int i = 0; i < BoneCount; ++i) {
        HitRegion& box = regions[i];
        box = region(bones[i]);
        const float width = glm::clamp(box.half.x * .62f, .027f, .082f);
        renderer.drawCubeModel(glm::scale(box.M, {width, 2.f * box.half.y, width}), boneColor);
    }
    for (const glm::vec3& point : joints)
        renderer.drawCube(point, glm::vec3(.051f), jointColor);
    if (hitboxes && !dead) {
        for (const HitRegion& box : regions)
            renderer.drawCubeModelTranslucent(glm::scale(box.M, 2.f * box.half), {.16f, .86f, .44f}, .26f);
    }
}
