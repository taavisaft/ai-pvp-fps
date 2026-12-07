#version 330 core
// 8x8 hemi-octahedral billboard impostor with 3-frame plane reprojection.
layout(location = 0) in vec2 aCorner;  // x in [-0.5,0.5], y in [0,1]
layout(location = 1) in vec2 aUV;
layout(location = 4) in vec4 iA;       // world x,y,z + scale (tree height, m)
layout(location = 5) in vec4 iB;       // yaw, phase, brightness, unused

uniform mat4  view;
uniform mat4  proj;
uniform vec3  eyePos;
uniform sampler2D landscapeMap;
uniform float landscapeHalf;
uniform vec2  impBounds;               // x = bounding sphere radius, y = center Y (scale 1)
uniform vec2  fadeIn;
uniform vec2  fadeOut;

out vec3  worldPos;
out vec2  vUV0;
out vec2  vUV1;
out vec2  vUV2;
flat out vec2 vCell0;
flat out vec2 vCell1;
flat out vec2 vCell2;
flat out vec3 vWeights;
flat out vec2 vYawCS;
out float vTint;
out float vCutNear;
out float vShade;
out float vHue;

const float GRID_N = 8.0;
const float GRID_M = GRID_N - 1.0;

vec2 projectFrame(vec2 cellIdx, vec3 offL) {
    vec2 e = (cellIdx / GRID_M) * 2.0 - 1.0;
    float x = (e.x + e.y) * 0.5;
    float z = (e.x - e.y) * 0.5;
    float y = max(1.0 - abs(x) - abs(z), 0.0);
    vec3 d = normalize(vec3(x, y, z));
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), d));
    vec3 up = cross(d, right);
    return vec2(dot(offL, right), dot(offL, up)) * 0.5 + 0.5;
}

void main() {
    float R = impBounds.x;
    vec3 center = iA.xyz + vec3(0.0, impBounds.y * iA.w, 0.0);
    vec3 toEye = eyePos - center;
    float eyeLen = max(length(toEye), 0.001);
    vec3 viewDirW = toEye / eyeLen;

    float c = cos(iB.x), s = sin(iB.x);
    vYawCS = vec2(c, s);
    vec3 viewDirL = vec3(c * viewDirW.x + s * viewDirW.z,
                         viewDirW.y,
                        -s * viewDirW.x + c * viewDirW.z);

    // Hemi-octahedral projection onto [0, 1]^2 (y clamped >= 0 for uphill views).
    vec3 hemi = vec3(viewDirL.x, max(viewDirL.y, 0.0), viewDirL.z);
    float l1 = max(abs(hemi.x) + abs(hemi.y) + abs(hemi.z), 0.0001);
    vec2 oct = hemi.xz / l1;
    vec2 octUV = clamp(vec2(oct.x + oct.y, oct.x - oct.y) * 0.5 + 0.5, 0.0, 1.0);

    vec2 grid = octUV * GRID_M;
    vec2 cell = min(floor(grid), vec2(GRID_M - 1.0));
    vec2 f = grid - cell;
    bool upper = f.x >= f.y;
    vCell0 = cell;
    vCell1 = upper ? cell + vec2(1.0, 0.0) : cell + vec2(0.0, 1.0);
    vCell2 = cell + vec2(1.0, 1.0);
    vWeights = upper ? vec3(1.0 - f.x, f.x - f.y, f.y)
                     : vec3(1.0 - f.y, f.y - f.x, f.x);

    vec3 refUp = abs(viewDirW.y) > 0.995 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 qRight = normalize(cross(refUp, viewDirW));
    vec3 qUp = cross(viewDirW, qRight);
    vec2 q = vec2(aCorner.x * 2.0, (aCorner.y - 0.5) * 2.0);
    vec3 offW = qRight * q.x + qUp * q.y;
    vec3 wp = center + offW * (R * iA.w);
    vec3 offL = vec3(c * offW.x + s * offW.z, offW.y, -s * offW.x + c * offW.z);

    vUV0 = projectFrame(vCell0, offL);
    vUV1 = projectFrame(vCell1, offL);
    vUV2 = projectFrame(vCell2, offL);

    worldPos = wp;
    vTint    = iB.z;
    vShade   = texture(landscapeMap, iA.xz / (2.0 * landscapeHalf) + 0.5).g;
    vHue     = fract(iB.x * 3.7);
    float dist = length(iA.xyz - eyePos);
    if (dist > 250.0) {
        if (vWeights.x >= vWeights.y && vWeights.x >= vWeights.z) vWeights = vec3(1.0, 0.0, 0.0);
        else if (vWeights.y >= vWeights.z)                        vWeights = vec3(0.0, 1.0, 0.0);
        else                                                      vWeights = vec3(0.0, 0.0, 1.0);
    }
    float cutNear = (fadeIn.y > fadeIn.x) ? 1.0 - smoothstep(fadeIn.x, fadeIn.y, dist) : 0.0;
    float cutFar  = (fadeOut.y > fadeOut.x) ? smoothstep(fadeOut.x, fadeOut.y, dist) : 0.0;
    vCutNear = max(cutNear, cutFar);
    gl_Position = proj * view * vec4(wp, 1.0);
}
