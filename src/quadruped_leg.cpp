#include "quadruped_gait.h"
#include <cmath>

// Metapodial at a set tilt (curled in swing, leaning with the paw's reach), then
// analytic two-bone IK with the stifle bending forward (hind) and the elbow
// bending back (front), never straighter than the species allows.
void QuadrupedGait::solveLeg(int leg, glm::vec3 forward, float swing, float load) {
    const bool hind = leg >= 2;
    const float* len = hind ? species->hindLeg : species->frontLeg;
    glm::vec3* j = joints.data() + FrontLeft + 4 * leg;
    const glm::vec3 up(0, 1, 0);
    const int k = hind ? 1 : 0;
    const float ahead = glm::clamp(glm::dot(feet[leg].pos - j[0], forward) / (.5f * legLength), 0.f, 1.f);
    const float tilt = glm::radians(hind ? -species->hindPastern - species->swingCurl[1] * swing
                                         : -species->frontPastern + species->swingCurl[0] * swing)
                     - glm::radians(species->pasternReach[k]) * ahead
                     - glm::radians(species->pasternLoad[k]) * load;    // the pastern gives under weight
    float share;
    const float measured = profileTilt(leg, share);
    float blended = glm::mix(tilt, glm::radians(measured), share);
    if (!hind) blended = glm::mix(blended, glm::radians(-35.f), angryNow);    // angry: braced forepaws, pasterns sloped back
    const glm::vec3 paw = feet[leg].pos + (up * .1f + forward * .04f) * tuck[leg];
    // A paw lifted well clear (leaps, rearing) lines its pastern up with the leg.
    const float lifted = glm::clamp((paw.y - ground(paw.x, paw.z) - .1f) / .25f, 0.f, 1.f);
    // A body rolled well onto its side (falls, death) lays the leg out in its own frame:
    // its up, not the world's, sets the pastern and the knee.
    const int other = FrontLeft + 4 * (leg % 2 ? leg - 1 : leg + 1);
    glm::vec3 bodyUp = glm::cross((j[0] - joints[other]) * (leg % 2 ? 1.f : -1.f), forward);
    bodyUp = glm::dot(bodyUp, bodyUp) > 1e-8f ? glm::normalize(bodyUp) : up;
    const float rolled = glm::clamp((.94f - bodyUp.y) / (.94f - .5f), 0.f, 1.f);    // 20..60 degrees
    const glm::vec3 legUp = rolled > 0 ? glm::normalize(glm::mix(up, bodyUp, rolled)) : up;
    glm::vec3 meta = legUp * cosf(blended) + forward * sinf(blended);
    if (lifted > 0) meta = glm::normalize(glm::mix(meta, glm::normalize(j[0] - paw + up * 1e-4f), .7f * lifted));
    // Measured over the stride: the pastern's side tilt and the knee's twist off the
    // fore-aft plane (paws track in under the body, knees and pasterns angle out).
    const glm::vec3 rightV(-forward.z, 0, forward.x);
    float sideTilt, kneeTwist, legMeasured;
    profileLeg(leg, sideTilt, kneeTwist, legMeasured);
    if (legMeasured > 0) {
        const float s = glm::radians(sideTilt) * legMeasured;
        meta = glm::normalize(meta * cosf(s) + rightV * sinf(s));
    }
    // In an action the pastern lines up with the measured ankle and the knee bends toward
    // the measured knee: the clip's leg shape, solved with our own bone lengths.
    if (legShape > 0) {
        const glm::vec3 toAnkle = legAnkle[leg] - paw;
        if (glm::dot(toAnkle, toAnkle) > 1e-6f) meta = glm::normalize(glm::mix(meta, glm::normalize(toAnkle), legShape));
    }
    // Anatomical ranges, measured over every clip: each joint's signed bend (180 = straight,
    // the side measured against the line across the hips or shoulders). Elbow, stifle:
    // one way only. Wrist: no tighter than 140 at a walk, the clips' 84 at a gallop.
    const glm::vec3 sideV = glm::normalize(leg % 2 ? j[0] - joints[other] : joints[other] - j[0]);
    auto bendOf = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        const glm::vec3 u = glm::normalize(a - b), v = glm::normalize(c - b);
        const float angle = glm::degrees(acosf(glm::clamp(glm::dot(u, v), -1.f, 1.f)));
        return glm::dot(glm::cross(u, v), sideV) >= 0 ? angle : 360.f - angle;
    };
    const float upperLo = hind ? 30.f : 199.f, upperHi = hind ? 146.f : 312.f;
    const float lowerLo = hind ? 214.f : glm::mix(140.f, 84.f, weight[2]), lowerHi = hind ? 334.f : 225.f;
    auto excess = [](float a, float lo, float hi) { return a < lo ? lo - a : a > hi ? a - hi : 0.f; };
    for (int pass = 0; pass < 6; ++pass) {
        glm::vec3 ankle = paw + meta * len[2];
        glm::vec3 delta = ankle - j[0];
        float distance = glm::length(delta);
        glm::vec3 axis = distance > 1e-4f ? delta / distance : -up;
        const float straightest = glm::radians(species->maxExtend[k]);
        const float longest = sqrtf(len[0] * len[0] + len[1] * len[1] - 2.f * len[0] * len[1] * cosf(straightest));
        // Never folded tighter than the clips: elbow 48, stifle 30 degrees.
        const float tightest = glm::radians(hind ? 30.f : 48.f);
        const float shortest = sqrtf(len[0] * len[0] + len[1] * len[1] - 2.f * len[0] * len[1] * cosf(tightest));
        float reach = glm::clamp(distance, fmaxf(shortest, fabsf(len[0] - len[1]) + .001f), fminf(longest, len[0] + len[1] - .001f));
        // Bend forward (stifle) or back (elbow), and a little outward: with the paws
        // tracking toward the midline the knees stay out under the hips, as in the clips.
        const glm::vec3 outward = glm::vec3(-forward.z, 0, forward.x) * (leg % 2 ? 1.f : -1.f);
        // Knees out only while the paw tracks inside the hip: a wide-set paw (angry stance)
        // keeps the leg in one straight plane instead of bowing the elbow further out.
        const float splay = species->kneeOut[k] * glm::clamp(1.f - glm::dot(paw - j[0], outward) / .06f, 0.f, 1.f);
        glm::vec3 poleDir = (hind ? forward : -forward) + outward * splay * (1.f - rolled) - legUp * lifted;
        if (legMeasured > 0) {
            const float tw = glm::radians(kneeTwist);
            const glm::vec3 measured = (hind ? forward : -forward) * cosf(tw) + rightV * sinf(tw) - legUp * lifted;
            poleDir = glm::mix(poleDir, measured, legMeasured * (1.f - rolled));
        }
        if (legShape > 0) {
            const glm::vec3 bend = legBend[leg] - j[0], off = bend - axis * glm::dot(axis, bend);
            if (glm::dot(off, off) > 1e-6f) poleDir = glm::mix(poleDir, glm::normalize(off) * glm::length(poleDir), legShape);
        }
        glm::vec3 pole = poleDir - axis * glm::dot(axis, poleDir);
        pole = glm::dot(pole, pole) > 1e-6f ? glm::normalize(pole) : poleDir;
        float along = (len[0] * len[0] - len[1] * len[1] + reach * reach) / (2.f * reach);
        float bendOut = sqrtf(fmaxf(0.f, len[0] * len[0] - along * along));
        j[2] = j[0] + axis * reach;
        j[1] = j[0] + axis * along + pole * bendOut;
        const glm::vec3 mirrored = j[0] + axis * along - pole * bendOut;    // the knee bent the other way
        if (excess(bendOf(j[0], j[1], j[2]), upperLo, upperHi) > excess(bendOf(j[0], mirrored, j[2]), upperLo, upperHi))
            j[1] = mirrored;
        j[3] = j[2] - meta * len[2];
        // Wrist / hock out of range: turn the pastern back inside it and solve again.
        const float lower = bendOf(j[1], j[2], j[3]);
        const float over = lower < lowerLo ? lowerLo - lower : lower > lowerHi ? lowerHi - lower : 0.f;
        if (over == 0.f) break;
        const float t = glm::radians(over);
        meta = glm::normalize(meta * cosf(t) + glm::cross(sideV, meta) * sinf(t) + sideV * glm::dot(sideV, meta) * (1.f - cosf(t)));
        if (pass == 5) j[3] = j[2] - meta * len[2];
    }
}
