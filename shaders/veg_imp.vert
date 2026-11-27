#version 330 core
// One quad per far tree, textured with an LOD0 bake. Same instance layout as veg.vert.
layout(location = 0) in vec2 aCorner;  // x in [-0.5,0.5], y in [0,1]
layout(location = 1) in vec2 aUV;
layout(location = 4) in vec4 iA;       // world x,y,z + scale (tree height, m)
layout(location = 5) in vec4 iB;       // yaw, phase, brightness, unused

uniform mat4  view;
uniform mat4  proj;
uniform vec3  eyePos;
uniform sampler2D landscapeMap;
uniform vec3  sunDir;
uniform int stableBroadleaf;
uniform int multiAngle;
uniform vec3  impSize;   // width, height, and vertical center of the bake at scale 1
uniform vec2  fadeIn;    // dither-in band (complements mesh LOD1's fade-out)
uniform vec2  fadeOut;   // far dither-out band toward the impostor cap (x<y = active)

out vec3  worldPos;
out vec2  vUV;
out float vTint;
out float vCutNear;
out float vSide;
out float vShade;
out float vHue;

void main() {
    vec3 toEye = eyePos - iA.xyz;
    float horizontal = length(toEye.xz);
    vec3 fwd = horizontal > 0.0 ? vec3(toEye.x, 0.0, toEye.z) / horizontal : vec3(1, 0, 0);
    vec3 right = vec3(-fwd.z, 0.0, fwd.x);
    vec3 up = vec3(0, 1, 0);
    vec3 center = iA.xyz + up * (impSize.z * iA.w);
    vUV = aUV;
    if (multiAngle == 1) {
        const float azimuthStep = 6.2831853 / 8.0;
        float azimuth = atan(fwd.z, fwd.x) - iB.x;
        float column = floor(azimuth / azimuthStep + 0.5);
        float viewPitch = atan(eyePos.y - center.y, max(horizontal, 0.001));
        // Keep elevations and row order in sync with vegBakeImpostor.
        int row = viewPitch < radians(-10.0) ? 0 : viewPitch > radians(12.5) ? 2 : 1;
        float pitch = radians(row == 0 ? -20.0 : row == 2 ? 25.0 : 0.0);
        float yaw = column * azimuthStep + iB.x;
        vec3 outward = vec3(cos(yaw) * cos(pitch), sin(pitch), sin(yaw) * cos(pitch));
        // Reconstruct the baked plane in world space so the trunk stays aligned
        // on slopes and texture X agrees with the camera right used in the bake.
        right = vec3(sin(yaw), 0.0, -cos(yaw));
        up = cross(outward, right);
        vUV = (vec2(mod(column, 8.0), float(row)) + aUV) / vec2(8.0, 3.0);
    } else if (stableBroadleaf == 1) {
        // Eight baked directions, relative to the same instance yaw as the mesh.
        float angle=atan(fwd.z,fwd.x)-iB.x;
        float direction=mod(floor(angle*8.0/6.2831853+0.5)+8.0,8.0);
        vUV.x=(direction+aUV.x)/8.0;
    }
    vec3 wp = center + (right * (aCorner.x * impSize.x) + up * ((aCorner.y - 0.5) * impSize.y)) * iA.w;
    worldPos = wp;
    vTint    = iB.z;
    vSide    = dot(right, normalize(vec3(sunDir.x, 0.0, sunDir.z)));
    vShade   = texture(landscapeMap, iA.xz / 2048.0 + 0.5).g;
    vHue     = fract(iB.x * 3.7);
    float dist = length(iA.xyz - eyePos);
    float cutNear = (fadeIn.y > fadeIn.x) ? 1.0 - smoothstep(fadeIn.x, fadeIn.y, dist) : 0.0;
    float cutFar  = (fadeOut.y > fadeOut.x) ? smoothstep(fadeOut.x, fadeOut.y, dist) : 0.0;
    // Threshold rises at both ends of the impostor's range; more fragments dither
    // away as the tree nears the near hand-off or the far cap. Nothing pops.
    vCutNear = max(cutNear, cutFar);
    gl_Position = proj * view * vec4(wp, 1.0);
}
