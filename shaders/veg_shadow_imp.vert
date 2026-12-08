#version 330 core
#include "impostor_projection.glsl"

layout(location = 0) in vec2 aCorner;
layout(location = 4) in vec4 iA;
layout(location = 5) in vec4 iB;

uniform mat4 lightSpace;
uniform vec3 sunDir;
uniform vec2 impBounds;

out vec2 uv0;
out vec2 uv1;
out vec2 uv2;
flat out vec2 cell0;
flat out vec2 cell1;
flat out vec2 cell2;
flat out vec3 weights;

vec3 localDirection(vec3 p, float c, float s) {
    return vec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z);
}

void main() {
    float c = cos(iB.x), s = sin(iB.x);
    impostorViews(localDirection(sunDir, c, s), cell0, cell1, cell2, weights);

    vec3 axis = abs(sunDir.y) > 0.99 ? vec3(0, 0, 1) : vec3(0, 1, 0);
    vec3 right = normalize(cross(axis, sunDir));
    vec3 up = cross(sunDir, right);
    vec3 offset = right * (aCorner.x * 2.0) + up * (aCorner.y * 2.0 - 1.0);
    vec3 local = localDirection(offset, c, s);
    uv0 = projectFrame(cell0, local);
    uv1 = projectFrame(cell1, local);
    uv2 = projectFrame(cell2, local);

    vec3 center = iA.xyz + vec3(0, impBounds.y * iA.w, 0);
    // Bias into the crown to limit self-shadowing on sun-facing branches.
    vec3 world = center + (offset - sunDir * 0.18) * (impBounds.x * iA.w);
    gl_Position = lightSpace * vec4(world, 1.0);
}
