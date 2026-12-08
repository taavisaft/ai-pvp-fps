#include <metal_stdlib>
using namespace metal;

struct Camera {
    float4x4 vp;
    float4 planes[6];
    float4 eye;
    float4 right;
    uint4 counts;
};

struct DrawArguments {
    uint vertexCount;
    atomic_uint instanceCount;
    uint vertexStart;
    uint baseInstance;
};

kernel void cullTrees(device const float4* trees [[buffer(0)]],
                      device uint* visible [[buffer(1)]],
                      device DrawArguments& draw [[buffer(2)]],
                      constant Camera& camera [[buffer(3)]],
                      uint index [[thread_position_in_grid]]) {
    if (index >= camera.counts.x) return;
    float4 tree = trees[index];
    float3 delta = tree.xyz - camera.eye.xyz;
    if (dot(delta, delta) >= camera.eye.w) return;
    float4 center = float4(tree.xyz + float3(0, tree.w * .5, 0), 1);
    for (uint p = 0; p < 6; ++p)
        if (dot(camera.planes[p], center) < -tree.w * .6) return;
    uint slot = atomic_fetch_add_explicit(&draw.instanceCount, 1, memory_order_relaxed);
    visible[slot] = index;
}

struct TreePixel {
    float4 position [[position]];
    float2 uv;
};

vertex TreePixel treeVertex(uint vertexID [[vertex_id]], uint instanceID [[instance_id]],
                            device const float4* trees [[buffer(0)]],
                            device const uint* visible [[buffer(1)]],
                            constant Camera& camera [[buffer(3)]]) {
    const float2 corners[] = {{-1,0}, {1,0}, {-1,1}, {1,1}};
    float2 uv = corners[vertexID];
    float4 tree = trees[visible[instanceID]];
    float3 world = tree.xyz + camera.right.xyz * (uv.x * tree.w * .25);
    world.y += uv.y * tree.w;
    float4 clip = camera.vp * float4(world, 1);
    clip.z = (clip.z + clip.w) * .5;
    return {clip, uv};
}

fragment half4 treeFragment(TreePixel in [[stage_in]]) {
    float width = (1 - in.uv.y) * (.8 + .2 * fract(in.uv.y * 5));
    if (abs(in.uv.x) > width || (in.uv.y < .15 && abs(in.uv.x) > .09))
        discard_fragment();
    half light = half(.14 + .14 * in.uv.y - .04 * in.uv.x);
    return half4(light * .6h, light, light * .52h, 1);
}
