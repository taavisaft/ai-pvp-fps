#version 330 core
// 8x8 hemi-octahedral impostor: 3-frame barycentric blend + baked normal/AO lighting.
in vec3  worldPos;
in vec2  vUV0;
in vec2  vUV1;
in vec2  vUV2;
flat in vec2 vCell0;
flat in vec2 vCell1;
flat in vec2 vCell2;
flat in vec3 vWeights;
flat in vec2 vYawCS;
in float vTint;
in float vCutNear;
in float vShade;
in float vHue;

uniform sampler2D impTex;
uniform sampler2D impNormTex;
uniform vec3  eyePos;
uniform float time;
uniform float clipWater;

uniform vec3  sunDir;
uniform vec3  sunColor;
uniform vec3  skyZenith;
uniform vec3  skyHorizon;
uniform vec3  groundAmbient;
uniform float fogDist;
uniform float fogHeightAmt;
uniform float cloudAmount;
uniform float exposure;
uniform float saturation;

out vec4 fragColor;
#include "atmosphere.glsl"
#include "cloud_shadow.glsl"

float bayer(vec2 p) {
    int x = int(mod(p.x, 4.0));
    int y = int(mod(p.y, 4.0));
    int m[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    return (float(m[y * 4 + x]) + 0.5) / 16.0;
}

vec3 grade(vec3 c) {
    c *= exposure;
    c = mix(vec3(dot(c, vec3(0.299, 0.587, 0.114))), c, saturation);
    return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
}

const float GRID_N = 8.0;
const float CELL_PAD = 0.5 / 128.0;

void main() {
    if (clipWater > 0.0 && worldPos.y < clipWater) discard;
    if (vCutNear > 0.0 && bayer(gl_FragCoord.xy) < vCutNear) discard;

    vec4 alb = vec4(0.0);
    vec4 nao = vec4(0.0);
    if (vWeights.x > 0.005) {
        vec2 uv = (vCell0 + clamp(vUV0, CELL_PAD, 1.0 - CELL_PAD)) / GRID_N;
        alb += texture(impTex, uv) * vWeights.x;
        nao += texture(impNormTex, uv) * vWeights.x;
    }
    if (vWeights.y > 0.005) {
        vec2 uv = (vCell1 + clamp(vUV1, CELL_PAD, 1.0 - CELL_PAD)) / GRID_N;
        alb += texture(impTex, uv) * vWeights.y;
        nao += texture(impNormTex, uv) * vWeights.y;
    }
    if (vWeights.z > 0.005) {
        vec2 uv = (vCell2 + clamp(vUV2, CELL_PAD, 1.0 - CELL_PAD)) / GRID_N;
        alb += texture(impTex, uv) * vWeights.z;
        nao += texture(impNormTex, uv) * vWeights.z;
    }

    float coverage = clamp((alb.a - 0.34) / max(fwidth(alb.a), 0.0001) + 0.5, 0.0, 1.0);
    if (coverage < 0.5) discard;

    float invA = 1.0 / max(alb.a, 0.001);
    vec3 albedo = alb.rgb * invA;
    vec4 normAO = nao * invA;

    vec3 nL = normAO.rgb * 2.0 - 1.0;
    float nLen = length(nL);
    nL = nLen > 0.001 ? nL / nLen : vec3(0.0, 1.0, 0.0);
    vec3 n = vec3(vYawCS.x * nL.x - vYawCS.y * nL.z,
                  nL.y,
                  vYawCS.y * nL.x + vYawCS.x * nL.z);
    float access = clamp(normAO.a, 0.2, 1.0);

    vec3 L = normalize(sunDir);
    vec3 V = normalize(eyePos - worldPos);
    float ndl = dot(n, L);
    float diffuse = 0.55 * max(ndl, 0.0) + 0.45 * abs(ndl);
    float transmitted = pow(max(dot(-L, V), 0.0), 3.0) * 0.10 * access;
    float neighbours = 1.0 - 0.55 * vShade * (1.0 - 0.65 * access);
    float cloud = cloudShadow(worldPos.xz, time);

    vec3 hue = mix(vec3(0.95, 1.0, 0.93), vec3(1.05, 1.0, 0.91), vHue);
    vec3 sun = sunColor * (diffuse * mix(0.35, 1.0, access) + transmitted) * neighbours * cloud;
    vec3 ambient = mix(skyHorizon, skyZenith, 0.65) * mix(0.32, 0.72, access)
                 * mix(0.84, 1.0, n.y * 0.5 + 0.5);
    vec3 lit3 = albedo * vTint * hue * (sun + ambient);

    float dens = 1.0 + fogHeightAmt * exp(-max(worldPos.y, 0.0) / 12.0);
    float fog  = clamp(length(worldPos - eyePos) * dens / fogDist, 0.0, 1.0);
    fragColor = vec4(grade(mix(lit3, fogColor(worldPos - eyePos), fog * fog)), coverage);
}
