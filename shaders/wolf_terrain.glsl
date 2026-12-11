// MAP_WOLF ground (splat == 3): 2K PBR terrain arrays (grass, forest, dirt, rock, gravel, snow)
// with stochastic hex-tile anti-tiling, triplanar cliffs, height-based blending, and real normals/roughness/AO.
vec3 gWolfN = vec3(0.0, 1.0, 0.0);
float gWolfPx = 1.0;

float wolfN(vec2 xz, float freq) {
    float keep = 1.0 - smoothstep(0.18, 0.42, freq * gWolfPx);
    return keep > 0.0 ? mix(0.5, vnoise(xz * freq), keep) : 0.5;
}
float wolfFbm3(vec2 xz, float freq) {
    return wolfN(xz, freq) * 0.57 + wolfN(xz + 31.7, freq * 2.03) * 0.29 + wolfN(xz - 17.3, freq * 4.11) * 0.14;
}
float wolfCrag(vec2 xz) {
    float a = abs(2.0 * wolfN(xz, 1.0 / 190.0) - 1.0);
    float b = abs(2.0 * wolfN(xz + 53.0, 1.0 / 83.0) - 1.0);
    float c = abs(2.0 * wolfN(xz - 71.0, 1.0 / 37.0) - 1.0);
    return a * 38.0 + b * 26.0 + c * 12.0;
}

struct WolfMat {
    vec3  alb;
    vec2  nxy;     // tangent-space normal XY (rotated to world XZ)
    float rough;
    float ao;
    float height;
};

// Stochastic rotated hex-tile sample from the 2K PBR arrays (zero grid repetition, mip-safe via textureGrad).
WolfMat wolfSamplePBR(vec2 xz, float tile, float layer) {
    vec2 uv = xz / tile;
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec2 sk = mat2(1.0, 0.0, -0.57735027, 1.15470054) * uv;
    vec2 ic = floor(sk), f = fract(sk);
    vec2 i0 = ic;
    vec2 i1 = ic + (f.x > f.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    vec2 i2 = ic + vec2(1.0, 1.0);
    vec3 w = f.x > f.y ? vec3(1.0 - f.x, f.x - f.y, f.y)
                       : vec3(1.0 - f.y, f.y - f.x, f.x);
    w = w * w * (3.0 - 2.0 * w);
    w /= (w.x + w.y + w.z);

    vec2 h0 = hash22(i0 + layer * 13.7), h1 = hash22(i1 + layer * 13.7), h2 = hash22(i2 + layer * 13.7);
    float a0 = h0.x * 6.2831853, a1 = h1.x * 6.2831853, a2 = h2.x * 6.2831853;
    mat2 r0 = mat2(cos(a0), -sin(a0), sin(a0), cos(a0));
    mat2 r1 = mat2(cos(a1), -sin(a1), sin(a1), cos(a1));
    mat2 r2 = mat2(cos(a2), -sin(a2), sin(a2), cos(a2));

    vec4 A0 = textureGrad(wolfAlbedoArray, vec3(r0 * uv + h0, layer), r0 * dx, r0 * dy);
    vec4 A1 = textureGrad(wolfAlbedoArray, vec3(r1 * uv + h1, layer), r1 * dx, r1 * dy);
    vec4 A2 = textureGrad(wolfAlbedoArray, vec3(r2 * uv + h2, layer), r2 * dx, r2 * dy);
    vec4 N0 = textureGrad(wolfNrmArray,    vec3(r0 * uv + h0, layer), r0 * dx, r0 * dy);
    vec4 N1 = textureGrad(wolfNrmArray,    vec3(r1 * uv + h1, layer), r1 * dx, r1 * dy);
    vec4 N2 = textureGrad(wolfNrmArray,    vec3(r2 * uv + h2, layer), r2 * dx, r2 * dy);

    // Rotate tangent normal XY back by transpose(r) so lighting aligns with world axes!
    vec2 n0 = transpose(r0) * (N0.xy * 2.0 - 1.0);
    vec2 n1 = transpose(r1) * (N1.xy * 2.0 - 1.0);
    vec2 n2 = transpose(r2) * (N2.xy * 2.0 - 1.0);

    WolfMat m;
    m.alb    = A0.rgb * w.x + A1.rgb * w.y + A2.rgb * w.z;
    m.height = A0.a   * w.x + A1.a   * w.y + A2.a   * w.z;
    m.nxy    = n0     * w.x + n1     * w.y + n2     * w.z;
    m.rough  = N0.b   * w.x + N1.b   * w.y + N2.b   * w.z;
    m.ao     = N0.a   * w.x + N1.a   * w.y + N2.a   * w.z;
    return m;
}

// Triplanar rock sample for steep cliffs so vertical granite never stretches.
WolfMat wolfSampleTriplanar(vec3 p, vec3 an, float tile, float layer) {
    vec4 ay = texture(wolfAlbedoArray, vec3(p.xz / tile, layer));
    vec4 ax = texture(wolfAlbedoArray, vec3(p.zy / tile, layer));
    vec4 az = texture(wolfAlbedoArray, vec3(p.xy / tile, layer));
    vec4 ny = texture(wolfNrmArray,    vec3(p.xz / tile, layer));
    vec4 nx = texture(wolfNrmArray,    vec3(p.zy / tile, layer));
    vec4 nz = texture(wolfNrmArray,    vec3(p.xy / tile, layer));
    WolfMat m;
    m.alb    = ax.rgb * an.x + ay.rgb * an.y + az.rgb * an.z;
    m.height = ax.a   * an.x + ay.a   * an.y + az.a   * an.z;
    m.nxy    = (nx.xy * 2.0 - 1.0) * an.x + (ny.xy * 2.0 - 1.0) * an.y + (nz.xy * 2.0 - 1.0) * an.z;
    m.rough  = nx.b   * an.x + ny.b   * an.y + nz.b   * an.z;
    m.ao     = nx.a   * an.x + ny.a   * an.y + nz.a   * an.z;
    return m;
}

// Sharp height-based material blend (rocks poke through dirt, snow settles in crevices).
WolfMat wolfBlend(WolfMat a, WolfMat b, float t, float sharpness) {
    float tc = clamp(t, 0.0, 1.0);
    if (tc <= 0.001) return a;
    if (tc >= 0.999) return b;
    float ha = a.height + (1.0 - tc);
    float hb = b.height + tc;
    float ma = max(ha, hb) - sharpness;
    float wa = max(ha - ma, 0.0), wb = max(hb - ma, 0.0);
    float f = wb / max(wa + wb, 1e-4);
    WolfMat o;
    o.alb    = mix(a.alb,    b.alb,    f);
    o.nxy    = mix(a.nxy,    b.nxy,    f);
    o.rough  = mix(a.rough,  b.rough,  f);
    o.ao     = mix(a.ao,     b.ao,     f);
    o.height = mix(a.height, b.height, f);
    return o;
}

vec3 wolfTerrain(vec3 p, vec3 an, vec4 cover) {
    float dist = length(p - eyePos);
    gWolfPx = max(length(dFdx(p.xz)), length(dFdy(p.xz)));
    vec3 n = normalize(vNormal);
    float alpine = smoothstep(150.0, 340.0, p.y);
    if (alpine > 0.0) {
        float e = max(4.0, gWolfPx);
        vec2 g = vec2(wolfCrag(p.xz + vec2(e, 0.0)) - wolfCrag(p.xz - vec2(e, 0.0)),
                      wolfCrag(p.xz + vec2(0.0, e)) - wolfCrag(p.xz - vec2(0.0, e))) / (2.0 * e);
        n = normalize(n - vec3(g.x, 0.0, g.y) * 0.50 * alpine);
    }
    gWolfN = n;
    gPbrRough = 0.86;
    gPbrAO = 1.0;
    gPbrSnow = 0.0;

    float slope = 1.0 - n.y;
    float jitter = wolfN(p.xz, 0.05) - 0.5;
    float rock = smoothstep(0.17, 0.30, slope + jitter * 0.10);
    float scree = smoothstep(430.0, 700.0, p.y + jitter * 300.0) * (1.0 - rock);
    float nearPbr = (hasWolfPBR == 1) ? (1.0 - smoothstep(150.0, 380.0, dist)) : 0.0;

    // --- Base Grass / Meadow ---
    vec3 farGrass = fieldColor(p.xz, 0.72) * 0.98;
    float dry = smoothstep(0.30, 0.66, wolfN(p.xz + vec2(2000.0, 857.0), 0.0035) * 0.65 + wolfN(p.xz, 0.021) * 0.35);
    dry = max(dry, smoothstep(40.0, 150.0, p.y) * 0.6);

    WolfMat cur;
    if (nearPbr > 0.01) {
        cur = wolfSamplePBR(p.xz, 3.2, 0.0);
        // Subtle macro biome tinting while preserving the 2K grass albedo richness.
        vec3 steppeTint = mix(vec3(0.88, 0.98, 0.82), vec3(1.24, 1.08, 0.74), dry);
        cur.alb *= mix(vec3(1.0), steppeTint, 0.42 + 0.45 * smoothstep(25.0, 140.0, dist));
        cur.alb = mix(farGrass * mix(vec3(0.84, 0.96, 0.80), vec3(1.38, 1.14, 0.70), dry), cur.alb, nearPbr);
    } else {
        vec3 grassC = dist < 700.0 ? mix(meadowLayer(p), farGrass, smoothstep(350.0, 700.0, dist)) : farGrass;
        grassC = mix(grassC, vec3(dot(grassC, vec3(0.3, 0.6, 0.1))), 0.18);
        grassC *= mix(vec3(1.0), mix(vec3(0.82, 0.96, 0.80), vec3(1.50, 1.22, 0.70), dry), 0.35 + 0.65 * smoothstep(25.0, 140.0, dist));
        cur = WolfMat(grassC, vec2(0.0), 0.88, 1.0, 0.5);
    }

    // --- Dry Steppe Dirt / Rocky Earth patches ---
    float dirtPatch = smoothstep(0.54, 0.75, wolfFbm3(p.xz + vec2(412.0, -731.0), 0.012)) * (0.45 + 0.55 * dry);
    if (dirtPatch > 0.01 && nearPbr > 0.01) {
        WolfMat dirtM = wolfSamplePBR(p.xz, 2.8, 2.0);
        dirtM.alb *= vec3(0.96, 0.92, 0.84);
        cur = wolfBlend(cur, dirtM, dirtPatch * 0.72 * nearPbr, 0.18);
    }

    // --- Damp Moss Hollows & Subalpine Tundra ---
    float mossMask = smoothstep(0.55, 0.76, wolfFbm3(p.xz + vec2(-910.0, 315.0), 0.018))
                   * (1.0 - smoothstep(4.0, 22.0, p.y)) * (1.0 - dry * 0.7);
    vec3 mossC = mix(vec3(0.11, 0.17, 0.07), vec3(0.18, 0.21, 0.09), wolfN(p.xz, 0.16));
    cur.alb = mix(cur.alb, mossC * (0.75 + 0.45 * cur.ao), mossMask * 0.52);

    float tundra = smoothstep(170.0, 290.0, p.y + (wolfN(p.xz, 0.011) - 0.5) * 90.0);
    if (tundra > 0.01) {
        float heather = smoothstep(0.48, 0.72, wolfFbm3(p.xz + vec2(71.0, -193.0), 0.016));
        float lichen  = smoothstep(0.62, 0.82, wolfFbm3(p.xz + vec2(-233.0, 88.0), 0.024));
        vec3 tundraC = mix(vec3(0.24, 0.27, 0.11), vec3(0.38, 0.21, 0.13), heather);
        tundraC = mix(tundraC, vec3(0.46, 0.49, 0.42), lichen * 0.65);
        cur.alb = mix(cur.alb, tundraC * (0.80 + 0.35 * cur.height), tundra * (0.45 + 0.45 * smoothstep(20.0, 140.0, dist)));
    }

    // --- Scree & Alpine Cliff Rock (Triplanar 2K PBR) ---
    if (scree > 0.01) {
        WolfMat screeM = (nearPbr > 0.01) ? wolfSamplePBR(p.xz, 2.4, 4.0)
                                          : WolfMat(vec3(0.43, 0.41, 0.375) * (0.86 + 0.28 * wolfN(p.xz, 0.045)), vec2(0.0), 0.86, 1.0, 0.5);
        screeM.alb *= vec3(0.92, 0.90, 0.86);
        cur = wolfBlend(cur, screeM, scree, 0.16);
    }
    if (rock > 0.001) {
        vec3 farRock = vec3(0.335, 0.315, 0.295);
        WolfMat rockM = (nearPbr > 0.01) ? wolfSampleTriplanar(p, an, 3.8, 3.0)
                                         : WolfMat(farRock, vec2(0.0), 0.78, 1.0, 0.5);
        rockM.alb = mix(farRock, rockM.alb * 0.88, nearPbr);
        float band = p.y * 0.07 + wolfFbm3(p.xz, 0.004) * 16.0;
        float strata = sin(band) * (1.0 - smoothstep(0.6, 1.6, fwidth(band)));
        rockM.alb *= (0.96 + 0.05 * strata) * (0.76 + 0.48 * wolfFbm3(p.xz + 300.0, 0.0017));
        rockM.alb *= mix(vec3(1.05, 0.99, 0.91), vec3(0.91, 0.95, 1.04), wolfN(p.xz + 1100.0, 0.0006));
        rockM.alb *= mix(1.0, 0.78, smoothstep(0.45, 0.80, slope));
        cur = wolfBlend(cur, rockM, rock, 0.14);
    }

    // --- Forest Floor (2K Needles/Humus/Moss PBR under crowns) ---
    vec3 canopyC = mix(vec3(0.085, 0.150, 0.060), vec3(0.150, 0.215, 0.080), wolfN(p.xz, 0.021));
    canopyC *= 0.68 + 0.26 * wolfN(p.xz, 0.11);
    float litter = smoothstep(0.08, 0.62, cover.r + (wolfN(p.xz, 0.35) - 0.5) * 0.25) * (1.0 - rock);
    if (litter > 0.001) {
        float far = smoothstep(90.0, 260.0, dist);
        if (far < 1.0 && nearPbr > 0.01) {
            WolfMat forM = wolfSamplePBR(p.xz, 2.6, 1.0);
            // Dark humus ring right around tree bases.
            forM.alb *= mix(vec3(1.04, 0.98, 0.90), vec3(0.68, 0.62, 0.54), cover.a * 0.75);
            forM.alb = mix(forM.alb, canopyC, far);
            forM.nxy *= (1.0 - far);
            cur = wolfBlend(cur, forM, litter, 0.18);
        } else {
            cur.alb = mix(cur.alb, canopyC, litter);
        }
    }
    if (any(greaterThan(abs(p.xz), vec2(landscapeHalf - 1.0)))) {
        float patchM = smoothstep(0.30, 0.52, wolfFbm3(p.xz + vec2(230.0, 410.0), 0.0019));
        float tree = smoothstep(3.0, 12.0, p.y)
                   * (1.0 - smoothstep(205.0, 290.0, p.y + (wolfN(p.xz, 0.005) - 0.5) * 70.0));
        cur.alb = mix(cur.alb, canopyC, tree * (0.55 + 0.45 * patchM) * (1.0 - rock) * 0.94);
    }

    // --- Alpine Snow (2K Wind-Crusted Sastrugi PBR) ---
    float line = 600.0 + (wolfFbm3(p.xz, 0.0035) - 0.5) * 300.0 + n.z * 110.0;
    float snow = smoothstep(line, line + 130.0, p.y);
    float hold = smoothstep(0.34, 0.60, n.y + (wolfN(p.xz, 0.03) - 0.5) * 0.14);
    snow *= mix(hold, 1.0, smoothstep(1500.0, 2400.0, p.y) * 0.5);
    if (snow > 0.001) {
        WolfMat snowM = (nearPbr > 0.01) ? wolfSamplePBR(p.xz, 4.0, 5.0)
                                         : WolfMat(vec3(0.90, 0.93, 0.97), vec2(0.0), 0.52, 1.0, 0.65);
        snowM.alb = mix(vec3(0.90, 0.93, 0.97), snowM.alb, nearPbr);
        cur = wolfBlend(cur, snowM, snow, 0.15);
        gPbrSnow = snow;
    }

    // --- River Gravel & Lake Beach (2K 4K-sourced Pebble PBR + Wetness) ---
    float gravel = 1.0 - smoothstep(0.9, 2.2, p.y + (wolfFbm3(p.xz, 0.05) - 0.5) * 1.0);
    if (gravel > 0.001) {
        WolfMat gravM = (nearPbr > 0.01) ? wolfSamplePBR(p.xz, 2.0, 4.0)
                                         : WolfMat(vec3(0.44, 0.42, 0.39), vec2(0.0), 0.72, 1.0, 0.5);
        float wet = 1.0 - smoothstep(0.0, 0.55, p.y);
        terrainWet = max(terrainWet, gravel * wet * 0.85);
        gravM.alb *= mix(1.0, 0.48, wet);
        gravM.rough = mix(gravM.rough, 0.12, wet);
        cur = wolfBlend(cur, gravM, gravel, 0.16);
        float depth = max(-p.y, 0.0);
        cur.alb = mix(cur.alb, vec3(0.040, 0.200, 0.210), 1.0 - exp(-depth * 0.45));
    }

    // Apply blended 2K tangent-space normal map onto terrain normal (smoothly faded at range).
    float nFade = nearPbr * (1.0 - smoothstep(45.0, 160.0, dist));
    if (nFade > 0.005) {
        // Construct orthonormal tangent frame on the heightfield normal n.
        vec3 T = normalize(vec3(n.y, -n.x, 0.0));
        vec3 B = cross(n, T);
        vec2 nxy = cur.nxy * (0.85 * nFade);
        float nz = sqrt(max(0.05, 1.0 - dot(nxy, nxy)));
        gWolfN = normalize(T * nxy.x + B * nxy.y + n * nz);
    }
    gPbrRough = mix(0.86, cur.rough, nearPbr);
    gPbrAO = mix(1.0, cur.ao, nearPbr);
    return cur.alb * (0.93 + 0.14 * wolfFbm3(p.xz, 0.03));
}
