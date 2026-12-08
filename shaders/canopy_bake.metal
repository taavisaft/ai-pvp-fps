#include <metal_stdlib>
using namespace metal;

struct Tree {
    float x, z, crown, root, reach;
    uint conifer;
};

struct Bake {
    uint count, side;
    float halfSpan, texel;
    float2 away;
};

static void splat(device atomic_uint* pixels, constant Bake& bake, uint channel,
                  float2 center, float radius, float strength) {
    float2 uv = (center + bake.halfSpan) / bake.texel;
    float r = radius / bake.texel + .75f;
    int2 lo = max(int2(0), int2(floor(uv - r)));
    int2 hi = min(int2(bake.side - 1), int2(ceil(uv + r)));
    uint shift = channel * 8;
    uint mask = 255u << shift;
    for (int z = lo.y; z <= hi.y; ++z) for (int x = lo.x; x <= hi.x; ++x) {
        float2 delta = float2(x, z) + .5f - uv;
        float t = clamp((sqrt(delta.x * delta.x + delta.y * delta.y) / r - .35f) / .65f, 0.0f, 1.0f);
        uint value = uint(255.0f * strength * (1 - t * t * (3 - 2 * t))) << shift;
        if (!value) continue;
        device atomic_uint* pixel = pixels + uint(z) * bake.side + uint(x);
        uint old = atomic_load_explicit(pixel, memory_order_relaxed);
        while ((old & mask) < value) {
            uint updated = (old & ~mask) | value;
            if (atomic_compare_exchange_weak_explicit(pixel, &old, updated,
                                                      memory_order_relaxed, memory_order_relaxed)) break;
        }
    }
}

kernel void bakeCanopy(device const Tree* trees [[buffer(0)]],
                       device atomic_uint* pixels [[buffer(1)]],
                       constant Bake& bake [[buffer(2)]],
                       uint i [[thread_position_in_grid]]) {
    if (i >= bake.count) return;
    Tree tree = trees[i];
    float2 pos(tree.x, tree.z);
    splat(pixels, bake, 0, pos, tree.crown, 1);
    if (tree.conifer) splat(pixels, bake, 2, pos, tree.crown * 1.05f, 1);
    splat(pixels, bake, 3, pos, tree.root, 1);
    for (float s = tree.reach * .25f; s <= tree.reach; s += bake.texel * 1.5f) {
        float along = s / tree.reach;
        splat(pixels, bake, 1, pos + bake.away * s, tree.crown * (1 - .35f * along), .85f - .45f * along);
    }
}
