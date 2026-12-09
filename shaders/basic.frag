#version 330 core
#include "grass_surface.glsl"
#include "lobby_growth.glsl"
in vec3 worldPos;
in vec3 vNormal;
in vec2 vUV;
in vec4 lightSpacePos;
in vec4 vMaterial;
in vec3 vAssetPos;
uniform int authoredMaterial;
uniform vec3 color;
uniform int  useFacade;   // 1 = sample diffuseMap by vUV (building facade), no triplanar
uniform int  hasNormal;   // 1 = use supplied vertex normal (terrain), 0 = derivative
uniform float alpha;
uniform int lit;        // 1 = world pass (lighting/grid/fog), 0 = HUD
uniform vec3 eyePos;

uniform sampler2D diffuseMap;
uniform int useTexture;   // 0 = flat color, 1 = triplanar sample
uniform float tileSize;   // world meters per repeat
uniform float specular;     // view-aligned highlight strength
uniform vec3 tint;

uniform float time;       // seconds, for wind shimmer
uniform int   grass;      // 1 = procedural grass (ground only)

// Shared daylight palette (same values fed to the sky pass — see Renderer).
uniform vec3 sunDir;       // direction TOWARD the sun, normalized
uniform vec3 skyZenith;    // hemispheric ambient from above
uniform vec3 skyHorizon;   // horizon / distance-fog color
uniform vec3 groundAmbient;// ambient + bounce from below

// Atmosphere pass (preset-driven; see Renderer::setAtmosphere).
uniform vec3  sunColor;     // direct sun tint
uniform float fogDist;      // distance-fog reach in meters
uniform float fogHeightAmt; // low-altitude haze boost (valleys fill first)
uniform float cloudAmount;  // drifting cloud-shadow strength 0..1
uniform float exposure;     // pre-tonemap exposure
uniform float saturation;   // grade saturation (1 = neutral)

uniform sampler2D shadowMap;  // sun depth, texture unit 1
uniform int useShadow;        // 1 = sample shadow map, 0 = fully lit

// Terrain slope/height splat (terrain draw only).
uniform int       splat;      // 1 = blend grass/dirt/rock by slope+height
uniform sampler2D rockMap;    // texture unit 2
uniform sampler2D dirtMap;    // texture unit 3
uniform sampler2D forestMap;  // texture unit 4: needles, moss and very low growth
uniform float     rockTile;   // world meters per rock repeat
uniform float     dirtTile;   // world meters per dirt repeat
uniform float     forestTile; // world meters per forest-floor repeat

out vec4 fragColor;

// Fraction of the sun reaching this fragment (0 = full shadow, 1 = lit). 3x3 PCF
// with a slope-scaled bias. Anything outside the light frustum is treated as lit.
#include "atmosphere.glsl"
uniform sampler2D landscapeMap;
uniform float landscapeHalf;
vec4 landscapeCover(vec2 xz) {
    vec2 inside = step(abs(xz), vec2(landscapeHalf - 1.0));
    return texture(landscapeMap, xz / (2.0 * landscapeHalf) + 0.5) * (inside.x * inside.y);
}
float farSun = 1.0;
float canopy = 0.0;
float terrainWet = 0.0;

#include "shadow_bias.glsl"
float sunVisibility(vec3 n, vec3 L) {
    if (useShadow == 0) return farSun;
    vec3 p = lightSpacePos.xyz / lightSpacePos.w;
    p = p * 0.5 + 0.5;
    if (p.z > 1.0 || p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0) return farSun;
    float bias = shadowBias(n, L, 1.5);
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    float vis = 0.0;
    for (int x = -1; x <= 1; x++)
        for (int y = -1; y <= 1; y++) {
            float d = texture(shadowMap, p.xy + vec2(x, y) * texel).r;
            vis += (p.z - bias > d) ? 0.0 : 1.0;
        }
    float edge = max(abs(p.x - 0.5), abs(p.y - 0.5)) * 2.0;
    return mix(vis / 9.0, farSun, smoothstep(0.8, 1.0, edge));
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
float fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) { v += a * vnoise(p); p *= 2.0; a *= 0.5; }
    return v;
}
// Procedural grass color from ground-plane XZ, with a slow wind drift.
// FUTURE: when 3D instanced blades land, keep this as the far-LOD/ground fallback
// (near = blades, far = this). The greens, clump scale, blade freq and wind speed
// below are the shared "grass look" — match the blade shader to them.
// Procedural-detail band-limit: 0 up close, 1 in the mid distance (set in main from
// camera distance). High-frequency analytic noise (grass blades, etc.) is not
// mip-filtered, so past a few tens of metres it aliases into crawling sparkle —
// fade such detail to its mean by gProc. Declared here: grassColor uses it.
float gProc = 0.0;
vec3 grassColor(vec2 p, float t) {
    vec2 wind  = vec2(vnoise(p * 0.25 + t * 0.35),
                      vnoise(p * 0.25 - t * 0.28)) * 0.18;
    float clump = fbm((p + wind) * 0.6);     // broad light/dark patches
    float blade = vnoise((p + wind) * 9.0);  // fine blade texture
    // Collapse the fine blade detail to its mean (0.5) with distance: undersampled
    // at range, it is the terrain's worst sparkle source. clump is low-frequency
    // enough to keep. gProc is 0 near the camera so close grass stays crisp.
    blade = mix(blade, 0.5, gProc);
    // Olive-leaning bog palette (the reference taiga meadow), not lawn green.
    vec3 dark = vec3(0.075, 0.145, 0.050);
    vec3 lite = vec3(0.225, 0.315, 0.105);
    vec3 c = mix(dark, lite, clamp(clump * 0.85 + blade * 0.30, 0.0, 1.0));
    c += (blade - 0.5) * 0.045;              // micro contrast (also fades via blade)
    float dry = smoothstep(0.55, 0.85, fbm(p * 0.4 + 10.0));
    c = mix(c, vec3(0.36, 0.32, 0.14), dry * 0.45);  // dry straw patches
    return c;
}

// Cloud shadows: two octaves of drifting value noise over the ground plane, dimming
// the direct sun where a cloud passes. Same math in sky.frag (visible cloud layer),
// veg.frag/inst.frag so every surface darkens together.
float cloudShadow(vec2 xz, float t) {
    if (cloudAmount <= 0.0) return 1.0;
    float cl = vnoise(xz * 0.010 + t * 0.010) * 0.65
             + vnoise(xz * 0.027 - t * 0.013) * 0.35;
    return 1.0 - cloudAmount * (1.0 - smoothstep(0.35, 0.72, cl));
}

// Grade: exposure -> saturation -> ACES filmic curve (Narkowicz approximation).
// Applied to lit world pixels only (HUD stays raw); sky.frag runs the same grade
// so the fog-to-horizon seam stays invisible.
vec3 grade(vec3 c) {
    c *= exposure;
    c = mix(vec3(dot(c, vec3(0.299, 0.587, 0.114))), c, saturation);
    return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
}

// Triplanar sample of an arbitrary map, given precomputed axis blend weights `an`.
// Flat surfaces (an.y > 0.96) take a single planar XZ fetch; negligible axes are skipped.
vec3 triplanarTex(sampler2D s, vec3 p, float tile, vec3 an) {
    if (an.y > 0.96) return texture(s, p.xz / tile).rgb;
    vec3 c = vec3(0.0);
    float w = 0.0;
    if (an.x > 0.02) { c += texture(s, p.yz / tile).rgb * an.x; w += an.x; }
    if (an.y > 0.02) { c += texture(s, p.xz / tile).rgb * an.y; w += an.y; }
    if (an.z > 0.02) { c += texture(s, p.xy / tile).rgb * an.z; w += an.z; }
    return c / max(w, 1e-4);
}

vec3 axisBlend(vec3 p) {
    vec3 an = abs(normalize(cross(dFdx(p), dFdy(p))));
    return an / max(an.x + an.y + an.z, 1e-4);
}

// Anti-tiling: blend the same texture at two incommensurate scales. The combined
// pattern repeats only at the LCM of the two periods (far off-screen), so the obvious
// grid/diamond repeat dissolves. ~2x the samples — fine for ground.
// Far ground: the two scales interfere into a moire that crawls with every camera
// step (mips can't help — the interference is between the two lookups, not inside
// one). gFar (0 near .. 1 far, set in main) fades the detail out to a band-limited
// macro sample so distant terrain holds still.
vec2 hash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

// 3-tap hex stochastic sampling with per-cell random rotation + offset.
// Eliminates both grid seams and directional streaks while keeping crisp mips.
vec3 sampleStochastic(sampler2D s, vec2 uv) {
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec2 sk = mat2(1.0, 0.0, -0.57735027, 1.15470054) * (uv * 1.15);
    vec2 i = floor(sk);
    vec2 f = fract(sk);
    vec2 i0 = i;
    vec2 i1 = i + (f.x > f.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    vec2 i2 = i + vec2(1.0, 1.0);
    vec3 w = f.x > f.y ? vec3(1.0 - f.x, f.x - f.y, f.y)
                       : vec3(1.0 - f.y, f.y - f.x, f.x);
    w = w * w * (3.0 - 2.0 * w);
    w /= (w.x + w.y + w.z);

    vec2 h0 = hash22(i0), h1 = hash22(i1), h2 = hash22(i2);
    float a0 = h0.x * 6.2831853, a1 = h1.x * 6.2831853, a2 = h2.x * 6.2831853;
    mat2 r0 = mat2(cos(a0), -sin(a0), sin(a0), cos(a0));
    mat2 r1 = mat2(cos(a1), -sin(a1), sin(a1), cos(a1));
    mat2 r2 = mat2(cos(a2), -sin(a2), sin(a2), cos(a2));
    return textureGrad(s, r0 * uv + h0, r0 * dx, r0 * dy).rgb * w.x
         + textureGrad(s, r1 * uv + h1, r1 * dx, r1 * dy).rgb * w.y
         + textureGrad(s, r2 * uv + h2, r2 * dx, r2 * dy).rgb * w.z;
}

float gFar = 0.0;
vec3 antiTile(sampler2D s, vec3 p, float tile, vec3 an) {
    if (gFar >= 0.999) return textureLod(s, p.xz / (tile * 23.0), 4.0).rgb;
    vec3 fine;
    if (an.y > 0.35) {
        fine = sampleStochastic(s, p.xz / tile);
    } else if (an.x >= an.z) {
        fine = sampleStochastic(s, p.yz / tile);
    } else {
        fine = sampleStochastic(s, p.xy / tile);
    }
    if (gFar <= 0.0) return fine;
    vec3 macro = textureLod(s, p.xz / (tile * 23.0), 4.0).rgb;
    return mix(fine, macro, gFar);
}

// Height-aware two-layer blend: instead of a linear albedo cross-fade (which reads
// muddy — both layers half-visible through the seam), let the "taller" surface win
// per-pixel over a narrow band, so rock pokes through grass at edges. Texture
// luminance is a cheap stand-in for a real height map. t = weight toward c2.
vec3 heightBlend(vec3 c1, vec3 c2, float t) {
    float h1 = dot(c1, vec3(0.299, 0.587, 0.114)) + (1.0 - t);
    float h2 = dot(c2, vec3(0.299, 0.587, 0.114)) + t;
    const float depth = 0.28;
    float ma = max(h1, h2) - depth;
    float b1 = max(h1 - ma, 0.0);
    float b2 = max(h2 - ma, 0.0);
    return (c1 * b1 + c2 * b2) / max(b1 + b2, 1e-4);
}

vec3 triplanar(vec3 p, float tile) {
    return antiTile(diffuseMap, p, tile, axisBlend(p));
}

// Exact GLSL port of pineForestBiome() in terrain.h (same integer hash), so the
// textured forest floor sits precisely under the scattered spruce stands.
float terrHash(int x, int z) {
    uint n = uint(x * 374761393 + z * 668265263);
    n = (n ^ (n >> 13)) * 1274126177u;
    n ^= (n >> 16);
    return float(n & 0x7fffffffu) / 2147483647.0;
}
float terrVNoise(vec2 p) {
    vec2 f = floor(p);
    int xi = int(f.x), zi = int(f.y);
    vec2 t = p - f;
    t = t * t * (3.0 - 2.0 * t);
    float a = terrHash(xi, zi),     b = terrHash(xi + 1, zi);
    float c = terrHash(xi, zi + 1), d = terrHash(xi + 1, zi + 1);
    return mix(mix(a, b, t.x), mix(c, d, t.x), t.y);
}
float pineBiome(vec2 p) {
    float f = terrVNoise(p * 0.0016 + vec2(91.0, 47.0)) * 0.7
            + terrVNoise(p * 0.006) * 0.3;
    float t = clamp((f - 0.40) / 0.13, 0.0, 1.0);
    float base = t * t * (3.0 - 2.0 * t);
    // Keep in sync with pineForestBiome() in terrain.h (medium clump layer).
    float c = terrVNoise(p * 0.008 + vec2(13.0, 77.0));
    float u = clamp((c - 0.58) / 0.09, 0.0, 1.0);
    float clump = u * u * (3.0 - 2.0 * u);
    return max(base, clump * 0.85);
}

uniform float distantGrassMute;
#include "forest_floor.glsl"
uniform sampler2D meadowMap;
vec3 meadowLayer(vec3 p) {
    float distance=length(p.xz-eyePos.xz);
    vec3 farSurface=fieldColor(p.xz,.72)*.98;
    farSurface*=.90+.22*textureLod(meadowMap,p.xz/23.0,3.0).g;
    if(distance>=240.0) return farSurface;
    float growth=lobbyGrowth(p.xz);
    vec2 wv = vec2(growthNoise(p.xz * 0.09 + vec2(11.0, -7.0)),
                   growthNoise(p.xz * 0.09 + vec2(-19.0, 23.0))) - 0.5;
    vec2 pw = p.xz + wv * 1.6;
    vec3 litter = sampleStochastic(meadowMap, pw / 2.6);
    if(gFar>0.0) litter=mix(litter,textureLod(meadowMap,p.xz/31.0,4.0).rgb,gFar);
    float fibre=dot(litter,vec3(.299,.587,.114));
    vec3 dryGround=litter*vec3(.60,.70,.36);
    // As grass cards thin from 30-50 m, move the field toward a muted green
    // while retaining local growth variation; avoid straw-colored hill bands.
    float farField=smoothstep(30.0,90.0,distance);
    vec3 lush=fieldColor(p.xz,growth);
    lush=mix(lush,fieldColor(p.xz,.72),farField*.85);
    vec3 deepGround=lush*(.68+fibre*1.05);
    vec3 meadow=mix(dryGround,deepGround,growth*.85);
    // Domain-warped, rotated multi-scale variation (no axis-aligned grid blotches).
    vec2 wp = p.xz + wv * 6.5;
    vec2 rp = vec2(wp.x * 0.80 - wp.y * 0.60, wp.x * 0.60 + wp.y * 0.80);
    float macro   = growthNoise(wp * 0.022 + vec2(4.0, 9.0));
    float patches = growthNoise(rp * 0.085 + vec2(31.0, -7.0));
    float grain   = growthNoise(wp * 0.21  + vec2(-13.0, 21.0));
    float grainFootprint = max(fwidth(p.x * 0.21), fwidth(p.z * 0.21));
    grain = mix(0.5, grain, 1.0 - smoothstep(0.5, 1.5, grainFootprint));
    vec3 toEye=normalize(eyePos-p);
    float grazing=1.0-smoothstep(.04,.42,dot(normalize(vNormal),toEye));
    vec3 tips=mix(vec3(.43,.41,.17),vec3(.30,.37,.13),growth);
    float tipMix=grazing*.24*(1.0-farField);
    float detail = 0.86 + 0.10 * macro + 0.10 * patches + 0.08 * grain;
    detail = mix(detail, 1.0, farField * 0.65);
    vec3 field=mix(lush,tips,tipMix)*detail;
    vec3 result=mix(meadow,field,smoothstep(12.0,55.0,distance)*.94);
    if(splat==2 && distantGrassMute>0.0) {
        float mute=smoothstep(50.0,160.0,distance)*distantGrassMute;
        float luminance=dot(result,vec3(.299,.587,.114));
        vec3 olive=mix(vec3(luminance),result,.82)*vec3(.98,.97,.98);
        result=mix(result,olive,mute);
    }
    return mix(result,farSurface,smoothstep(120.0,240.0,distance));
}
// Blend grass/dirt/rock across the heightfield by surface slope (steep -> rock),
// with a height bias (peaks rockier) and fbm-jittered band edges so the material
// transitions look organic instead of contour-line clean. Erangel/Miramar look.
vec3 splatTerrain(vec3 p, vec3 an, vec4 cover) {
    // Slope: steep faces -> rock. The heightfield is gentle (~few deg), so amplify
    // the slope before thresholding, plus a height term for whatever peaks exist.
    float slope  = 1.0 - clamp(normalize(vNormal).y, 0.0, 1.0);  // 0 flat .. 1 vertical
    float jitter = (fbm(p.xz * 0.06) - 0.5) * 0.10;
    float s  = clamp(slope * 6.0 + jitter, 0.0, 1.0);
    float rw = smoothstep(0.30, 0.55, s);
    rw = max(rw, smoothstep(115.0, 175.0, p.y));  // bare rock on the mountain slopes
    // (band sits above the ~85 m playable ridge tops so they stay grassy)

    float treeLitter = smoothstep(0.08, 0.62, cover.r + (vnoise(p.xz * 0.35) - 0.5) * 0.25);
    float woodland = max(woodlandCover(p.xz), treeLitter * 0.92) * (1.0 - rw);
    // Full woodland hides the other layers; avoid sampling meadow/dirt/rock.
    if (woodland > .999)
        return woodlandFloor(p, cover.b, cover.a) * (.90 + .20 * fbm(p.xz * .03));
    vec3 grassC = meadowLayer(p);
    vec3 dirtC  = antiTile(dirtMap, p, dirtTile, an);
    vec3 rockC  = antiTile(rockMap, p, rockTile, an);

    // Large-scale "biome" mask (~250 m features): bare dirt fields vs lush grass.
    float region    = fbm(p.xz * 0.004);
    float dirtField = smoothstep(0.52, 0.70, region) * 0.35;

    vec3 dirtCol = dirtC * vec3(0.86, 0.90, 0.66);
    vec3 ground  = heightBlend(grassC, dirtCol, dirtField);
    vec3 col     = heightBlend(ground, rockC, rw);
    if (woodland > 0.001) col = heightBlend(col, woodlandFloor(p, cover.b, cover.a), woodland);

    // Beach: below ~1.2 m the ground fades to wet sand (tinted dirt).
    float sand = 1.0 - smoothstep(0.25, 0.95, p.y);
    sand *= 1.0 - smoothstep(-600.0, -350.0, p.x);
    float wetSand = sand * (1.0 - smoothstep(0.0, 0.55, p.y));
    terrainWet = max(terrainWet, wetSand * 0.65);
    col = mix(col, dirtC * mix(vec3(0.98, 0.96, 0.72), vec3(0.62, 0.60, 0.46), wetSand), sand);

    col *= 0.90 + 0.20 * fbm(p.xz * 0.03);

    // Snowcaps on the vista mountains.
    float snowLine = 210.0 + (fbm(p.xz * 0.01) - 0.5) * 70.0;
    float snow = smoothstep(snowLine, snowLine + 60.0, p.y);
    snow *= 0.35 + 0.65 * smoothstep(0.35, 0.75, normalize(vNormal).y);
    col = mix(col, vec3(0.93, 0.95, 0.99), snow);
    return col;
}

#include "wolf_terrain.glsl"
#include "training_road.glsl"
// Lobby-only meadow trial. Worn range and curved footpath share CPU masks.
float lobbyWear(vec2 p) {
    float range = (1.0-smoothstep(9.0,15.0,abs(p.y))) *
                  (1.0-smoothstep(26.0,32.0,p.x)) * smoothstep(-19.0,-13.0,p.x);
    float trail = 1.0-smoothstep(.7,2.2,abs(p.y-19.0-2.0*sin(p.x*.10)));
    return max(range, trail*.92);
}
vec3 lobbyTerrain(vec3 p, vec3 an, vec4 cover) {
    float roadOffset=trainingRoadOffset(p.xz);
    float roadEdge=(vnoise(p.xz*8.0)-.5)*.12;
    if(trainingPavementEdge(p.xz)<roadEdge) return trainingPavementColor(p,roadOffset);
    float wear=lobbyWear(p.xz);
    float edgeNoise=(vnoise(p.xz*0.35)-0.5)*0.28;
    // Per-tree canopy footprint creates needles/leaves/root soil under EVERY tree,
    // including lone trees and forest edges, not just broad biome patches.
    float treeLitter=smoothstep(0.08,0.62,cover.r+edgeNoise);
    float woodland=max(woodlandCover(p.xz),treeLitter*0.95);
    float slope=1.0-normalize(vNormal).y;
    float rock=smoothstep(.18,.38,slope+(vnoise(p.xz*0.14)-0.5)*0.08);
    float scree=smoothstep(.15,.28,slope+(vnoise(p.xz*0.11+vec2(9.0,-5.0))-0.5)*0.07)*(1.0-rock);
    // Pond shoreline & low-hollow damp mud.
    float pondDist=length((p.xz-vec2(0.0,184.0))/vec2(48.0,34.0));
    float shoreWet=(1.0-smoothstep(0.85,1.35,pondDist))*(1.0-smoothstep(5.7,7.6,p.y+edgeNoise*0.5));
    terrainWet=shoreWet;
    // A full woodland interior away from slopes/water needs no meadow/dirt sampling.
    if(woodland*(1.0-wear)>.999 && rock<.001 && scree<.001 && shoreWet<.001)
        return woodlandFloor(p,cover.b,cover.a);
    vec3 meadow=meadowLayer(p);
    meadow*=vec3(.91,.86,1.06);
    // Macro open-field variation: drier warm rises vs cooler damp hollows.
    float macroDry=smoothstep(0.35,0.75,vnoise(p.xz*0.015+vec2(7.0,-11.0)));
    meadow*=mix(vec3(0.93,0.98,0.91),vec3(1.05,1.02,0.90),macroDry);
    vec3 soil=antiTile(dirtMap,p,2.2,an)*vec3(.65,.58,.46);
    meadow=mix(meadow,soil,.16*(1.0-lobbyGrowth(p.xz)));
    wear = clamp(wear+(vnoise(p.xz*2.4)-.5)*.20*wear,0.0,1.0);
    vec3 ground = heightBlend(meadow,soil,max(wear,scree*0.40));
    woodland*=1.0-wear;
    if(woodland>.001) ground=heightBlend(ground,woodlandFloor(p,cover.b,cover.a),woodland);
    if(rock>.001) ground=heightBlend(ground,antiTile(rockMap,p,1.4,an)*.75,rock);
    if(shoreWet>.001) {
        vec3 mud=soil*vec3(0.52,0.48,0.42);
        ground=mix(ground,mud,shoreWet*0.82);
    }
    // Offline catalogue swatches, matching nature_preview.h's grass mask.
    if(p.x>6.0 && p.x<70.0 && p.z>92.0 && p.z<148.0) {
        for(int i=0;i<4;++i) {
            float patch=1.0-smoothstep(2.5,3.0,length(p.xz-vec2(18.0+14.0*float(i),100.0)));
            if(patch<=0.0) continue;
            vec3 sample=meadow;
            if(i==1) sample=soil;
            if(i==2) sample=antiTile(rockMap,p,1.4,an)*.75;
            if(i==3) sample=woodlandFloor(p,0.7,0.2);
            ground=mix(ground,sample,patch);
        }
    }
    return ground;
}

uniform float clipWater;
void main() {
    if(clipWater>0.0 && worldPos.y<clipWater) discard;
    float camDist = length(worldPos - eyePos);
    gFar  = (lit == 1) ? smoothstep(150.0, 550.0, camDist) : 0.0;
    gProc = (lit == 1) ? smoothstep(30.0, 140.0, camDist) : 0.0;
    vec3 c = authoredMaterial == 1 ? vMaterial.rgb : color;
    if (authoredMaterial == 1 && vMaterial.a < 0.0) {
        vec2 p = (vAssetPos.xy + vAssetPos.z * vec2(.73, .51)) * 8.0;
        float patch = vnoise(p + vec2(vnoise(p * 1.7), vnoise(p * 1.3 + 9.0)) * 2.0);
        c = mix(vec3(.080,.095,.055), vec3(.18,.205,.115), smoothstep(.32,.36,patch));
        c = mix(c, vec3(.26,.235,.15), smoothstep(.61,.65,patch));
        float weave = sin(vAssetPos.x * 1800.0) * sin(vAssetPos.y * 1800.0);
        float footprint = max(length(dFdx(vAssetPos)), length(dFdy(vAssetPos)));
        c *= 1.0 + .035 * weave * (1.0 - smoothstep(.001,.004,footprint));
    }
    // Fence-only material tags (2/3/4): longitudinal grain, checks and lichen.
    if(authoredMaterial==1 && vMaterial.a>=2.0) {
        float along=vMaterial.a<2.5 ? worldPos.y : vMaterial.a<3.5 ? worldPos.x : worldPos.z;
        float across=vMaterial.a<2.5 ? worldPos.x+worldPos.z : worldPos.y;
        vec2 grain=vec2(along*.8,across*95.0);
        float detail=1.0-smoothstep(.3,1.5,length(fwidth(grain)));
        float lines=vnoise(grain+vec2(0.0,vnoise(vec2(along*.6,across*9.0))*3.0));
        c*=mix(1.0,.55+.65*lines,detail);
        float cracks=(1.0-smoothstep(.10,.19,lines))*vnoise(vec2(along*3.0,across*14.0));
        c*=1.0-cracks*.7*detail;
        float weather=vnoise(worldPos.xz*4.0+worldPos.y*vec2(.8,.3));
        c=mix(c,vec3(.10,.115,.065),smoothstep(.69,.84,weather)*.45);
    }
    if (lit == 1 && useFacade == 1) {
        vec4 texel = texture(diffuseMap, vUV);
        if (texel.a < 0.03) discard;
        c = texel.rgb * tint;   // UV facade or transparent environment decal
    } else if (lit == 1 && splat == 2) {
        vec4 cover = landscapeCover(worldPos.xz);
        vec3 smoothAxis = pow(abs(normalize(vNormal)), vec3(8.0));
        c = lobbyTerrain(worldPos, smoothAxis / (smoothAxis.x + smoothAxis.y + smoothAxis.z), cover);
        c *= mix(vec3(1.0), vec3(.84,.86,.80), cover.r);
        canopy = cover.r;
        farSun = 1.0 - .85 * cover.g;
    } else if (lit == 1 && splat == 3) {
        vec4 cover = landscapeCover(worldPos.xz);
        c = wolfTerrain(worldPos, axisBlend(worldPos), cover);
        canopy = cover.r * (1.0 - smoothstep(90.0, 260.0, camDist));
        // Far forest shows sunlit crowns, not the shaded floor.
        farSun = 1.0 - mix(.85, .30, smoothstep(90.0, 260.0, camDist)) * cover.g;
    } else if (lit == 1 && splat == 1) {
        vec4 cover = landscapeCover(worldPos.xz);
        c = splatTerrain(worldPos, axisBlend(worldPos), cover);
        c *= mix(vec3(1.0), vec3(.86,.88,.82), cover.r);
        canopy = cover.r;
        farSun = 1.0 - .85 * cover.g;
    } else if (lit == 1 && grass == 1) {
        c = grassColor(worldPos.xz, time);
    } else if (lit == 1 && useTexture != 0) {
        vec3 texel = triplanar(worldPos, tileSize);
        if (authoredMaterial == 1) {
            // Authored concrete batches: retain per-panel colour variations.
            // Fine aggregate and runoff fade out before subpixel shimmer.
            c *= mix(vec3(.70), pow(texel, vec3(2.2)), .50);
            float grain = vnoise(worldPos.xy * 75.0 + worldPos.z * 29.0);
            float near = 1.0-smoothstep(8.0,35.0,camDist);
            c *= 1.0 + (grain-.5)*.22*near;
            float runoff = vnoise(worldPos.xz*vec2(2.1,.7));
            c *= .90+.10*runoff;
        } else c = texel * tint;
    }

    if (lit == 1) {
        vec3 n = (hasNormal == 1) ? normalize(vNormal)
                                  : normalize(cross(dFdx(worldPos), dFdy(worldPos)));
        if (splat == 3) n = gWolfN;
        if (splat >= 1) {
            // Two-scale micro-relief normal (clods/roots + fine grit/needles), faded
            // cleanly with distance so terrain catches low sunlight without shimmer.
            float nearMask = 1.0 - smoothstep(8.0, 38.0, camDist);
            if (splat == 2) nearMask *= smoothstep(-1.2, 0.0, trainingPavementEdge(worldPos.xz));
            if (nearMask > 0.01) {
                vec2 p1 = worldPos.xz * 3.5;
                vec2 p2 = worldPos.xz * 12.0;
                vec2 b1 = vec2(vnoise(p1 + vec2(.15, 0)) - vnoise(p1 - vec2(.15, 0)),
                               vnoise(p1 + vec2(0, .15)) - vnoise(p1 - vec2(0, .15)));
                vec2 b2 = vec2(vnoise(p2 + vec2(.12, 0)) - vnoise(p2 - vec2(.12, 0)),
                               vnoise(p2 + vec2(0, .12)) - vnoise(p2 - vec2(0, .12)));
                float fineFade = 1.0 - smoothstep(4.0, 18.0, camDist);
                vec2 bump = b1 * 0.24 + b2 * (0.16 * fineFade);
                n = normalize(n - vec3(bump.x, 0.0, bump.y) * nearMask);
            }
        }
        vec3 L = normalize(sunDir);

        // 3-term outdoor light: direct sun (shadowed + cloud-dimmed) + hemispheric
        // sky + bounce. Sun tint comes from the atmosphere preset.
        vec3 sun     = sunColor * max(dot(n, L), 0.0)
                     * sunVisibility(n, L) * cloudShadow(worldPos.xz, time);
        vec3 ambient = mix(groundAmbient, skyZenith, n.y * 0.5 + 0.5);
        ambient     += groundAmbient * 0.25 * max(-n.y, 0.0);   // upward bounce
        ambient     *= 1.0 - .25 * canopy;
        vec3 lit3    = c * (sun + ambient);

        float surfaceSpec = authoredMaterial == 1 ? (vMaterial.a>=2.0 ? .015 : abs(vMaterial.a)) : specular;
        if (terrainWet > 0.01) surfaceSpec = max(surfaceSpec, terrainWet * 0.28);
        if (surfaceSpec > 0.0) {
            vec3 V = normalize(eyePos - worldPos);
            vec3 H = normalize(L + V);
            float spec = pow(max(dot(n, H), 0.0), 48.0) * surfaceSpec * sunVisibility(n, L);
            lit3 += vec3(spec);
        }

        // Distance fog, denser at low altitude so valleys fill with haze while
        // hilltops poke out (DayZ morning). Height term uses the fragment's y.
        float dens = 1.0 + fogHeightAmt * exp(-max(worldPos.y, 0.0) / 12.0);
        float fog  = clamp(length(worldPos - eyePos) * dens / fogDist, 0.0, 1.0);
        // Authored albedo is linear; legacy textures use display values. Encode
        // authored lighting, then converge to the same legacy fog color at distance.
        if (authoredMaterial == 1) {
            vec3 encoded = pow(max(grade(lit3), vec3(0.0)), vec3(1.0 / 2.2));
            c = mix(encoded, grade(fogColor(worldPos - eyePos)), fog * fog);
        } else c = grade(mix(lit3, fogColor(worldPos - eyePos), fog * fog));
    }
    float outAlpha = alpha;
    if (lit == 1 && useFacade == 1) outAlpha *= texture(diffuseMap, vUV).a;
    fragColor = vec4(c, outAlpha);
}
