#include "animal_path.h"
#include "map.h"
#include "physics.h"
#include "tree_scatter.h"
#include <cmath>

namespace {
glm::vec2 xz(glm::vec3 p) { return {p.x, p.z}; }
}

bool animalClearPath(glm::vec3 from, glm::vec3 to, float footprint, bool solids) {
    glm::vec2 start = xz(from), delta = xz(to) - start;
    float length2 = glm::dot(delta, delta);
    if (length2 < .000001f) return true;

    if (fabsf(to.x) > gArenaHalf - footprint || fabsf(to.z) > gArenaHalf - footprint)
        return false;

    float length = sqrtf(length2);
    int samples = int(length / 1.5f) + 1;
    for (int i = 1; i <= samples; ++i) {
        glm::vec2 p = start + delta * (float(i) / samples);
        if (trainingPondRadius(p.x, p.y) < 1.15f &&
            terrainHeight(p.x, p.y) < TRAINING_POND_Y - .2f)
            return false;
    }

    if (!solids) return true;
    // Sweep a footprint covering the torso and lower body against the same
    // boxes and trunk cylinders that block the player.
    from.y = terrainHeight(from.x, from.z);
    to.y = terrainHeight(to.x, to.z);
    for (int i = 0; i < gMapBoxCount; ++i) {
        const Box& box = gMapBoxes[i];
        float t;
        if (segmentAabb(from + glm::vec3(0, .6f, 0), to + glm::vec3(0, .6f, 0),
                        box.center, box.half + glm::vec3(footprint, .47f, footprint), t))
            return false;
    }

    glm::vec2 center = start + delta * .5f;
    float range = .5f * fmaxf(fabsf(delta.x), fabsf(delta.y));
    bool blocked = false;
    gTreeColGrid.forEachNear(center.x, center.y, range + footprint + gTreeTrunkMaxRadius, [&](int i) {
        const TreeCol& tree = gTreeCols[i];
        glm::vec2 offset = glm::vec2(tree.x, tree.z) - start;
        float fraction = glm::clamp(glm::dot(offset, delta) / length2, 0.f, 1.f);
        glm::vec2 gap = offset - delta * fraction;
        float width = footprint + tree.r;
        blocked |= glm::dot(gap, gap) < width * width;
    });
    return !blocked;
}
