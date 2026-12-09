#version 330 core
// MAP_WOLF river and lake: rippled Fresnel mirror over the depth-tinted bed.
in vec3 worldPos;
in vec4 reflectionPos;
uniform vec3 eyePos;
uniform float time;
uniform sampler2D reflectionMap;
uniform float reflectionMix;
uniform vec3 sunDir;
uniform vec3 sunColor;
uniform vec3 skyZenith;
uniform vec3 skyHorizon;
uniform float fogDist;
uniform float fogHeightAmt;
uniform float exposure;
uniform float saturation;
out vec4 fragColor;
#include "atmosphere.glsl"
vec3 grade(vec3 c) {
    c *= exposure;
    c = mix(vec3(dot(c, vec3(0.299, 0.587, 0.114))), c, saturation);
    return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
}
float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x),
               mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
float ripple(vec2 p) {
    return vnoise(p * 0.9 + vec2(time * 0.35, time * 0.22))
         + vnoise(p * 2.3 - vec2(time * 0.30, time * 0.41)) * 0.5;
}

void main() {
    vec3 toEye = eyePos - worldPos;
    float dist = length(toEye);
    vec3 v = toEye / dist;
    vec2 p = worldPos.xz;
    // Ripples flatten with distance so the far lake stays a calm mirror.
    float strength = 0.035 / (1.0 + dist * 0.02);
    vec2 g = vec2(ripple(p + vec2(0.12, 0.0)) - ripple(p - vec2(0.12, 0.0)),
                  ripple(p + vec2(0.0, 0.12)) - ripple(p - vec2(0.0, 0.12)));
    vec3 n = normalize(vec3(-g.x * strength * 4.0, 1.0, -g.y * strength * 4.0));
    float fresnel = 0.03 + 0.97 * pow(1.0 - max(dot(n, v), 0.0), 5.0);
    vec3 r = reflect(-v, n);
    r.y = abs(r.y);

    float sunElev = clamp(sunDir.y, 0.0, 1.0);
    vec3 horizon = mix(skyHorizon, sunColor * 0.35 + skyHorizon * 0.65, (1.0 - sunElev) * 0.55);
    vec3 sky = grade(mix(horizon, skyZenith, pow(clamp(r.y, 0.0, 1.0), mix(0.38, 0.52, sunElev))));
    vec2 uv = reflectionPos.xy / max(reflectionPos.w, 0.0001) * 0.5 + 0.5 + n.xz * 0.25;
    vec2 edge = min(uv, 1.0 - uv);
    float coverage = smoothstep(0.002, 0.025, min(edge.x, edge.y)) * step(0.0001, reflectionPos.w);
    vec3 reflected = mix(sky, texture(reflectionMap, clamp(uv, 0.002, 0.998)).rgb, reflectionMix * coverage);
    float glint = pow(max(dot(r, normalize(sunDir)), 0.0), 420.0);
    reflected += sunColor * glint * 1.6;

    vec3 body = vec3(0.035, 0.170, 0.180);
    vec3 col = mix(body, reflected, fresnel);
    float dens = 1.0 + fogHeightAmt;
    float fog = clamp(dist * dens / fogDist, 0.0, 1.0);
    col = mix(col, grade(fogColor(-toEye)), fog * fog);
    fragColor = vec4(col, mix(0.42, 1.0, fresnel));
}
