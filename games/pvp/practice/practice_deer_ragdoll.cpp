#include "practice_deer.h"
#include "map.h"
#include "tree_scatter.h"
#include <cmath>

namespace {
glm::vec3 sphereBoxCorrection(glm::vec3 point, float radius, const Box& box) {
    glm::vec3 offset = point - box.center;
    glm::vec3 delta = offset - glm::clamp(offset, -box.half, box.half);
    float length2 = glm::dot(delta, delta);
    if (length2 >= radius * radius) return glm::vec3(0);
    if (length2 > 0.0000001f) {
        float length = sqrtf(length2);
        return delta * ((radius - length) / length);
    }
    glm::vec3 gap = box.half - glm::abs(offset);
    int axis = gap.x < gap.y ? 0 : 1;
    if (gap.z < gap[axis]) axis = 2;
    glm::vec3 correction(0);
    correction[axis] = (radius + fmaxf(0, gap[axis])) * (offset[axis] < 0 ? -1.f : 1.f);
    return correction;
}

// Shared terrain and movement obstacles. The debug bones use sampled
// sphere contacts for the collapse and oriented boxes for bullet hits.
glm::vec3 contactCorrection(glm::vec3 point, float radius, const int* boxes, int count) {
    glm::vec3 start = point;
    for (int i = 0; i < count; ++i)
        point += sphereBoxCorrection(point, radius, gMapBoxes[boxes[i]]);
    float floor = terrainHeight(point.x, point.z);
    if (point.y - floor < 5.f) {
        gTreeColGrid.forEachNear(point.x, point.z, radius + gTreeTrunkMaxRadius, [&](int i) {
            const TreeCol& tree = gTreeCols[i];
            glm::vec2 delta(point.x - tree.x, point.z - tree.z);
            float distance2 = glm::dot(delta, delta);
            float minimum = radius + tree.r;
            if (distance2 >= minimum * minimum) return;
            float distance = sqrtf(distance2);
            glm::vec2 normal = distance > .0001f ? delta / distance : glm::vec2(1, 0);
            point.x += normal.x * (minimum - distance);
            point.z += normal.y * (minimum - distance);
        });
    }
    if (point.x != start.x || point.z != start.z) floor = terrainHeight(point.x, point.z);
    const float height = point.y - floor;
    if (height < radius * 1.8f) {
        constexpr float sample = .10f;
        const float dx = (terrainHeight(point.x + sample, point.z)
                         - terrainHeight(point.x - sample, point.z)) / (2.f * sample);
        const float dz = (terrainHeight(point.x, point.z + sample)
                         - terrainHeight(point.x, point.z - sample)) / (2.f * sample);
        const glm::vec3 normal = glm::normalize(glm::vec3(-dx, 1.f, -dz));
        point += normal * fmaxf(0, radius - height * normal.y);
    }
    return point - start;
}

float bendSpan(float a, float b, float degrees) {
    return sqrtf(fmaxf(0, a * a + b * b - 2.f * a * b * cosf(glm::radians(degrees))));
}

glm::vec3 antlerContact(glm::vec3 poll, glm::vec3 muzzle, glm::vec3 width,
                        const int* boxes, int count) {
    glm::vec3 axis = muzzle - poll;
    if (glm::dot(axis, axis) < .0001f) return glm::vec3(0);
    axis = glm::normalize(axis);
    width -= axis * glm::dot(axis, width);
    if (glm::dot(width, width) < .0001f) return glm::vec3(0);
    width = glm::normalize(width);
    const glm::vec3 above = glm::cross(axis, width);
    // Orient the rack with the head. Its bind head points forward and down.
    const glm::vec3 up = above * .922f - axis * .388f;
    const glm::vec3 forward = axis * .922f + above * .388f;
    // Sparse contacts on each outer beam and the tallest tines.
    constexpr glm::vec3 tips[] = {{.329f, .292f, -.437f}, {.341f, .483f, -.178f},
                                 {.360f, .407f, -.367f}, {.182f, .234f, .126f},
                                 {.075f, .198f, .188f}, {.311f, .238f, -.073f}};
    glm::vec3 correction(0);
    for (float side : {-1.f, 1.f}) {
        for (glm::vec3 tip : tips) {
            glm::vec3 point = poll + width * (tip.x * side) + up * tip.y + forward * tip.z;
            glm::vec3 delta = contactCorrection(point, .032f, boxes, count);
            if (glm::dot(delta, delta) > glm::dot(correction, correction)) correction = delta;
        }
    }
    return correction;
}
}

void PracticeDeer::collapse(int hit, const glm::vec3& direction) {
    dead = true;
    inverseMass.fill(1.f);
    radii.fill(.024f);
    inverseMass[Pelvis] = inverseMass[Chest] = .26f;
    inverseMass[FrontLeft] = inverseMass[FrontRight] = .55f;
    inverseMass[HindLeft] = inverseMass[HindRight] = .48f;
    inverseMass[NeckBase] = .67f;
    radii[Pelvis] = radii[Chest] = .15f;
    for (const Bone& bone : bones) {
        float length = glm::length(joints[bone.a] - joints[bone.b]);
        links[linkCount++] = {bone.a, bone.b, length, length};
        if (bone.a == Chest || bone.a == Pelvis) continue;
        float radius = glm::min(bone.half.x, bone.half.y);
        radii[bone.a] = fmaxf(radii[bone.a], radius);
        radii[bone.b] = fmaxf(radii[bone.b], radius);
    }
    for (int hip : {FrontLeft, FrontRight, HindLeft, HindRight})
        radii[hip + 3] = .052f;

    auto brace = [&](int a, int b) {
        float length = glm::length(joints[a] - joints[b]);
        links[linkCount++] = {a, b, length, length};
    };
    brace(FrontLeft, HindRight);
    brace(FrontRight, HindLeft);
    brace(Chest, HindLeft);
    brace(Chest, HindRight);
    brace(Pelvis, FrontLeft);
    brace(Pelvis, FrontRight);

    auto jointLimit = [&](int a, int pivot, int b, float minBend, float maxBend) {
        float l1 = glm::length(joints[a] - joints[pivot]);
        float l2 = glm::length(joints[b] - joints[pivot]);
        float current = glm::length(joints[a] - joints[b]);
        links[linkCount++] = {a, b, fminf(current, bendSpan(l1, l2, minBend)),
                                   fmaxf(current, bendSpan(l1, l2, maxBend))};
    };
    for (int hip : {FrontLeft, FrontRight, HindLeft, HindRight}) {
        jointLimit(hip, hip + 1, hip + 2, 52.f, 158.f);
        jointLimit(hip + 1, hip + 2, hip + 3, 45.f, 169.f);
    }
    jointLimit(Chest, NeckBase, Poll, 80.f, 178.f);
    jointLimit(NeckBase, Poll, Muzzle, 75.f, 175.f);

    // The previous live pose preserves running and limb velocity at the handoff.
    glm::vec3 side = glm::normalize(joints[FrontRight] - joints[FrontLeft]);
    if (glm::dot(side, direction) < 0) side = -side;
    for (int i = 0; i < JointCount; ++i) {
        glm::vec3 velocity = (joints[i] - previous[i]) * float(PHYS_HZ);
        float speed = glm::length(velocity);
        if (speed > 6.f) velocity *= 6.f / speed;
        if (i == bones[hit].a || i == bones[hit].b)
            velocity += direction * (.85f * inverseMass[i]);
        if (i == Chest || i == Pelvis)
            velocity += side * .48f - glm::vec3(0, .18f, 0);
        previous[i] = joints[i] - velocity * (.5f / float(PHYS_HZ));
    }
}

void PracticeDeer::stepCorpse(float dt) {
    constexpr int Substeps = 2;
    constexpr int Iterations = 8;
    const float h = dt / Substeps;
    int nearby[MAX_MAP_BOXES];
    int count = 0;
    glm::vec3 low = joints[0], high = low;
    for (const glm::vec3& point : joints) {
        low = glm::min(low, point);
        high = glm::max(high, point);
    }
    for (int i = 0; i < gMapBoxCount; ++i) {
        const Box& box = gMapBoxes[i];
        if (glm::all(glm::lessThanEqual(box.center - box.half, high + glm::vec3(1)))
            && glm::all(glm::greaterThanEqual(box.center + box.half, low - glm::vec3(1))))
            nearby[count++] = i;
    }
    bool slow = true;
    bool supported = false;
    for (int step = 0; step < Substeps; ++step) {
        std::array<bool, JointCount> touching{};
        for (int i = 0; i < JointCount; ++i) {
            glm::vec3 velocity = (joints[i] - previous[i]) * .991f;
            previous[i] = joints[i];
            joints[i] += velocity - glm::vec3(0, GRAVITY * h * h, 0);
        }
        for (int iteration = 0; iteration < Iterations; ++iteration) {
            for (int k = 0; k < linkCount; ++k) {
                const Constraint& link = links[k];
                glm::vec3 delta = joints[link.b] - joints[link.a];
                float length = glm::length(delta);
                if (length < .0001f) continue;
                float desired = glm::clamp(length, link.min, link.max);
                float weight = inverseMass[link.a] + inverseMass[link.b];
                glm::vec3 correction = delta * ((length - desired) / (length * weight));
                joints[link.a] += correction * inverseMass[link.a];
                joints[link.b] -= correction * inverseMass[link.b];
            }
            for (const Bone& bone : bones) {
                glm::vec3 center = (joints[bone.a] + joints[bone.b]) * .5f;
                glm::vec3 delta = contactCorrection(center, glm::min(bone.half.x, bone.half.y), nearby, count);
                if (delta == glm::vec3(0)) continue;
                float weight = inverseMass[bone.a] + inverseMass[bone.b];
                joints[bone.a] += delta * (2.f * inverseMass[bone.a] / weight);
                joints[bone.b] += delta * (2.f * inverseMass[bone.b] / weight);
                touching[bone.a] = touching[bone.b] = true;
            }
            for (int i = 0; i < JointCount; ++i) {
                glm::vec3 delta = contactCorrection(joints[i], radii[i], nearby, count);
                if (delta == glm::vec3(0)) continue;
                joints[i] += delta;
                touching[i] = true;
            }
            glm::vec3 width = joints[FrontRight] - joints[FrontLeft] + joints[HindRight] - joints[HindLeft];
            glm::vec3 torsoUp = glm::cross(joints[Chest] - joints[Pelvis], width);
            if (glm::dot(torsoUp, torsoUp) > .0001f) {
                // The textured torso extends below the connecting spine bones.
                torsoUp = glm::normalize(torsoUp);
                glm::vec3 belly = glm::mix(joints[Pelvis], joints[Chest], .56f) - torsoUp * .14f;
                glm::vec3 delta = contactCorrection(belly, .18f, nearby, count);
                if (delta != glm::vec3(0)) {
                    joints[Chest] += delta;
                    joints[Pelvis] += delta;
                    touching[Chest] = touching[Pelvis] = true;
                }
            }
            glm::vec3 rack = antlerContact(joints[Poll], joints[Muzzle], width, nearby, count);
            if (rack != glm::vec3(0)) {
                joints[Poll] += rack * .85f;
                joints[Muzzle] += rack * .42f;
                touching[Poll] = touching[Muzzle] = true;
            }
        }
        for (int i = 0; i < JointCount; ++i) {
            glm::vec3 motion = joints[i] - previous[i];
            if (touching[i]) {
                supported = true;
                motion *= glm::vec3(.58f, .45f, .58f);
                previous[i] = joints[i] - motion;
            }
            if (glm::dot(motion, motion) > .20f * .20f * h * h) slow = false;
        }
    }
    quietTime = slow && supported ? quietTime + dt : 0.f;
    settled = quietTime > .45f;
}
