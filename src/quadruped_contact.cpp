#include "quadruped_ragdoll.h"
#include <cmath>

namespace {
using J = QuadrupedGait;

// Fraction along a->b of the closest approach to segment c->d, and that distance.
float closest(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, float& distance) {
    glm::vec3 u = b - a, v = d - c, w = a - c;
    float uu = glm::dot(u, u), uv = glm::dot(u, v), vv = glm::dot(v, v);
    float uw = glm::dot(u, w), vw = glm::dot(v, w), den = uu * vv - uv * uv;
    float s = den > 1e-9f ? glm::clamp((uv * vw - vv * uw) / den, 0.f, 1.f) : 0.f;
    float t = vv > 1e-9f ? glm::clamp((uv * s + vw) / vv, 0.f, 1.f) : 0.f;
    s = uu > 1e-9f ? glm::clamp((uv * t - uw) / uu, 0.f, 1.f) : 0.f;
    distance = glm::length(a + u * s - c - v * t);
    return s;
}

// Hit capsule radius per bone, in bone order: torso, neck x2, head, legs, tail.
// Bone order: torso, neck, head, muzzle, 12 leg spans, 3 tail, 3 spine, 2 blades, 2 neck.
float boneRadius(int bone) {
    if (bone == 0 || (bone >= 19 && bone <= 21)) return .14f;
    if (bone <= 2 || bone >= 24) return .08f;
    if (bone == 3) return .065f;
    if (bone == 22 || bone == 23) return .06f;
    return bone < 16 ? .045f : .04f;
}
}

// Leg hinges in the sagittal plane (around the shoulder/hip right axis): elbow,
// wrist, stifle and hock stay inside anatomical signed-angle bounds (180 = straight).
void QuadrupedBody::solveHinges() {
    auto rot = [](glm::vec3 v, glm::vec3 axis, float a) {
        const float c = cosf(a), s = sinf(a);
        return v * c + glm::cross(axis, v) * s + axis * glm::dot(axis, v) * (1.f - c);
    };
    for (int leg = 0; leg < 4; ++leg) {
        const int b = J::FrontLeft + 4 * leg;
        const bool hind = leg >= 2;
        const int left = hind ? J::HindLeft : J::FrontLeft, right = left + 4;
        glm::vec3 side = p[right] - p[left];
        const float sl = glm::length(side);
        if (sl < 1e-5f) continue;
        side /= sl;
        const float lo[2] = {hind ? 30.f : 199.f, hind ? 214.f : 84.f};
        const float hi[2] = {hind ? 146.f : 312.f, hind ? 334.f : 225.f};
        for (int k = 0; k < 2; ++k) {
            const int ia = b + k, ib = b + k + 1, ic = b + k + 2;
            if (limp[ib]) continue;
            const glm::vec3 u = p[ia] - p[ib], v = p[ic] - p[ib];
            const float lu = glm::length(u), lv = glm::length(v);
            if (lu < 1e-5f || lv < 1e-5f) continue;
            const glm::vec3 un = u / lu, vn = v / lv;
            const float a = glm::degrees(acosf(glm::clamp(glm::dot(un, vn), -1.f, 1.f)));
            const float cur = glm::dot(glm::cross(un, vn), side) >= 0.f ? a : 360.f - a;
            if (cur >= lo[k] && cur <= hi[k]) continue;
            const float dLo = remainderf(lo[k] - cur, 360.f), dHi = remainderf(hi[k] - cur, 360.f);
            const float delta = glm::radians(fabsf(dLo) < fabsf(dHi) ? dLo : dHi);
            const float wa = inverseMass[ia], wb = inverseMass[ib], wc = inverseMass[ic];
            const float wSum = wa + wc;
            if (wSum < 1e-8f) continue;
            const glm::vec3 da = rot(u, side, -delta * (wa / wSum)) - u;
            const glm::vec3 dc = rot(v, side, delta * (wc / wSum)) - v;
            const float ma = 1.f / wa, mb = 1.f / wb, mc = 1.f / wc;
            const glm::vec3 shift = -(da * ma + dc * mc) / (ma + mb + mc);
            p[ia] += da + shift;
            p[ib] += shift;
            p[ic] += dc + shift;
        }
    }
}

// Legs against the trunk core (the spine from pelvis to chest): elbows, knees and
// paws are pushed out of it, so folding or falling limbs cannot pass through.
void QuadrupedBody::solveSelf() {
    const int spine[4] = {J::Pelvis, J::SpineA, J::SpineB, J::Chest};
    const float core = .07f * size;
    for (int leg = 0; leg < 4; ++leg)
        for (int k = 1; k < 4; ++k) {
            const int i = J::FrontLeft + 4 * leg + k;
            if (limp[i]) continue;
            for (int s = 0; s < 3; ++s) {
                const int a = spine[s], b = spine[s + 1];
                const glm::vec3 seg = p[b] - p[a];
                const float t = glm::clamp(glm::dot(p[i] - p[a], seg) / fmaxf(glm::dot(seg, seg), 1e-8f), 0.f, 1.f);
                const glm::vec3 d = p[i] - (p[a] + seg * t);
                const float dist = glm::length(d), reach = core + radius[i];
                if (dist >= reach || dist < 1e-6f) continue;
                const glm::vec3 n = d / dist;
                const float wi = inverseMass[i], wa = inverseMass[a] * (1 - t), wb = inverseMass[b] * t;
                const float lambda = (reach - dist) / (wi + wa * (1 - t) + wb * t);
                p[i] += n * (lambda * wi);
                p[a] -= n * (lambda * wa);
                p[b] -= n * (lambda * wb);
            }
        }
}

// Two animals: each one's particles are pushed out of the other's bone capsules,
// split by inverse mass so the lighter body gives way. Limp particles pass, and so
// do bones limp at both ends.
void QuadrupedBody::bump(QuadrupedBody& a, QuadrupedBody& b) {
    glm::vec3 la = a.p[0], ha = la, lb = b.p[0], hb = lb;
    for (const glm::vec3& q : a.p) { la = glm::min(la, q); ha = glm::max(ha, q); }
    for (const glm::vec3& q : b.p) { lb = glm::min(lb, q); hb = glm::max(hb, q); }
    const glm::vec3 pad(.3f);
    if (glm::any(glm::lessThan(ha + pad, lb)) || glm::any(glm::lessThan(hb + pad, la))) return;
    for (int pass = 0; pass < 2; ++pass) {
        QuadrupedBody& u = pass ? b : a;
        QuadrupedBody& v = pass ? a : b;
        for (int i = 0; i < N; ++i) {
            if (u.limp[i]) continue;
            for (int k = 0; k < v.boneCount; ++k) {
                const Link& l = v.links[k];
                if (v.limp[l.a] && v.limp[l.b]) continue;    // a limp skull passes; a bitten trunk still blocks legs
                glm::vec3 seg = v.p[l.b] - v.p[l.a];
                float t = glm::clamp(glm::dot(u.p[i] - v.p[l.a], seg) / fmaxf(glm::dot(seg, seg), 1e-8f), 0.f, 1.f);
                glm::vec3 d = u.p[i] - (v.p[l.a] + seg * t);
                float dist = glm::length(d), reach = u.radius[i] + boneRadius(k) * v.size * .8f;
                if (dist >= reach || dist < 1e-6f) continue;
                glm::vec3 n = d / dist;
                const float wp = u.inverseMass[i], w0 = v.inverseMass[l.a] * (1 - t), w1 = v.inverseMass[l.b] * t;
                const float lambda = (reach - dist) / (wp + w0 * (1 - t) + w1 * t);
                u.p[i] += n * (lambda * wp);
                v.p[l.a] -= n * (lambda * w0);
                v.p[l.b] -= n * (lambda * w1);
            }
        }
    }
}

float QuadrupedBody::couple(QuadrupedBody& a, int ia, QuadrupedBody& b, int ib, float rest) {
    float stretch = 0;
    for (int it = 0; it < 4; ++it) {
        glm::vec3 d = b.p[ib] - a.p[ia];
        float len = glm::length(d);
        stretch = len - rest;
        if (stretch <= 0 || len < 1e-6f) return 0;
        float w = a.inverseMass[ia] + b.inverseMass[ib];
        glm::vec3 fix = d * (stretch / (len * w));
        a.p[ia] += fix * a.inverseMass[ia];
        b.p[ib] -= fix * b.inverseMass[ib];
        a.solve();
        b.solve();
    }
    return glm::length(b.p[ib] - a.p[ia]) - rest;
}

int QuadrupedBody::sweep(const glm::vec3& a, const glm::vec3& b, float& best) const {
    glm::vec3 low = p[0], high = low;
    for (const glm::vec3& q : p) { low = glm::min(low, q); high = glm::max(high, q); }
    glm::vec3 half = (high - low) * .5f + glm::vec3(.2f), centre = (low + high) * .5f;
    glm::vec3 d = b - a, lo = (centre - half - a), hi = (centre + half - a);
    float t0 = 0, t1 = 1;
    for (int k = 0; k < 3; ++k) {
        if (fabsf(d[k]) < 1e-9f) { if (lo[k] > 0 || hi[k] < 0) return -1; continue; }
        float u = lo[k] / d[k], v = hi[k] / d[k];
        t0 = fmaxf(t0, fminf(u, v));
        t1 = fminf(t1, fmaxf(u, v));
    }
    if (t0 > t1 || t0 >= best) return -1;
    int hit = -1;
    for (int i = 0; i < boneCount; ++i) {
        float distance, fraction = closest(a, b, p[links[i].a], p[links[i].b], distance);
        if (distance < boneRadius(i) * size && fraction < best) { best = fraction; hit = i; }
    }
    return hit;
}

bool QuadrupedBody::vital(int bone) { return bone <= 3 || (bone >= 19 && bone <= 21) || bone >= 24; }
