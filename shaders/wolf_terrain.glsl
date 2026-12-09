// MAP_WOLF ground (splat == 3): steppe meadow, taiga floor, tundra, scree, rock, snow, river gravel.
vec3 gWolfN = vec3(0.0, 1.0, 0.0);   // detail normal handed to the lighting

float gWolfPx = 1.0;                 // world metres per pixel at this fragment
// Value noise that fades to its mean before it can alias.
float wolfN(vec2 xz, float freq) {
    float keep = 1.0 - smoothstep(0.18, 0.42, freq * gWolfPx);
    return keep > 0.0 ? mix(0.5, vnoise(xz * freq), keep) : 0.5;
}
float wolfFbm3(vec2 xz, float freq) {
    return wolfN(xz, freq) * 0.57 + wolfN(xz + 31.7, freq * 2.03) * 0.29 + wolfN(xz - 17.3, freq * 4.11) * 0.14;
}
// Creased crag field for the detail normal.
float wolfCrag(vec2 xz) {
    float a = abs(2.0 * wolfN(xz, 1.0 / 190.0) - 1.0);
    float b = abs(2.0 * wolfN(xz + 53.0, 1.0 / 83.0) - 1.0);
    float c = abs(2.0 * wolfN(xz - 71.0, 1.0 / 37.0) - 1.0);
    return a * 38.0 + b * 26.0 + c * 12.0;   // metres of implied relief
}

vec3 wolfTerrain(vec3 p, vec3 an, vec4 cover) {
    float dist = length(p - eyePos);
    gWolfPx = max(length(dFdx(p.xz)), length(dFdy(p.xz)));
    vec3 n = normalize(vNormal);
    // Crags and gullies the coarse far mesh cannot carry.
    float alpine = smoothstep(150.0, 340.0, p.y);
    if (alpine > 0.0) {
        float e = max(4.0, gWolfPx);
        vec2 g = vec2(wolfCrag(p.xz + vec2(e, 0.0)) - wolfCrag(p.xz - vec2(e, 0.0)),
                      wolfCrag(p.xz + vec2(0.0, e)) - wolfCrag(p.xz - vec2(0.0, e))) / (2.0 * e);
        n = normalize(n - vec3(g.x, 0.0, g.y) * 0.50 * alpine);
    }
    gWolfN = n;
    float slope = 1.0 - n.y;
    float jitter = wolfN(p.xz, 0.05) - 0.5;
    float rock = smoothstep(0.17, 0.30, slope + jitter * 0.10);
    float scree = smoothstep(430.0, 700.0, p.y + jitter * 300.0) * (1.0 - rock);

    // Grass: lush near water, golden steppe on dry flats, olive tundra above the treeline.
    vec3 farGrass = fieldColor(p.xz, 0.72) * 0.98;
    vec3 grassC = dist < 700.0 ? mix(meadowLayer(p), farGrass, smoothstep(350.0, 700.0, dist)) : farGrass;
    float dry = smoothstep(0.30, 0.66, wolfN(p.xz + vec2(2000.0, 857.0), 0.0035) * 0.65 + wolfN(p.xz, 0.021) * 0.35);
    dry = max(dry, smoothstep(40.0, 150.0, p.y) * 0.6);   // hillsides dry out
    grassC = mix(grassC, vec3(dot(grassC, vec3(0.3, 0.6, 0.1))), 0.18);
    // Up close the blades carry the colour; the tint grows in with distance.
    grassC *= mix(vec3(1.0), mix(vec3(0.82, 0.96, 0.80), vec3(1.50, 1.22, 0.70), dry), 0.35 + 0.65 * smoothstep(25.0, 140.0, dist));
    float tundra = smoothstep(190.0, 300.0, p.y + (wolfN(p.xz, 0.011) - 0.5) * 90.0);
    vec3 tundraC = mix(vec3(0.24, 0.27, 0.11), vec3(0.35, 0.31, 0.15), wolfN(p.xz + 5.0, 0.027));
    grassC = mix(grassC, tundraC * (0.84 + 0.32 * wolfFbm3(p.xz, 0.03)),
                 tundra * (0.30 + 0.50 * smoothstep(25.0, 140.0, dist)));

    // Rock: texture up close, banded procedural tone far away (no tiling on distant faces).
    float rockFar = smoothstep(120.0, 480.0, dist);
    vec3 rockC = vec3(0.335, 0.315, 0.295);
    if (rock + scree > 0.001 && rockFar < 1.0)
        rockC = mix(antiTile(rockMap, p, rockTile, an) * 0.80, rockC, rockFar);
    float band = p.y * 0.07 + wolfFbm3(p.xz, 0.004) * 16.0;
    float strata = sin(band) * (1.0 - smoothstep(0.6, 1.6, fwidth(band)));
    rockC *= (0.96 + 0.05 * strata) * (0.74 + 0.52 * wolfFbm3(p.xz + 300.0, 0.0017));
    rockC *= mix(vec3(1.06, 0.99, 0.90), vec3(0.90, 0.95, 1.04), wolfN(p.xz + 1100.0, 0.0006));
    rockC *= mix(1.0, 0.76, smoothstep(0.45, 0.80, slope));
    vec3 screeC = vec3(0.43, 0.41, 0.375) * (0.86 + 0.28 * wolfN(p.xz, 0.045));

    vec3 col = mix(grassC, screeC, scree);
    col = mix(col, rockC, rock);

    // Forest: litter under the crowns up close, closed dark canopy from afar. Outside the
    // baked play area the same taiga band is drawn by rule.
    vec3 canopyC = mix(vec3(0.085, 0.150, 0.060), vec3(0.150, 0.215, 0.080), wolfN(p.xz, 0.021));
    canopyC *= 0.68 + 0.26 * wolfN(p.xz, 0.11);
    float litter = smoothstep(0.08, 0.62, cover.r + (wolfN(p.xz, 0.35) - 0.5) * 0.25) * (1.0 - rock);
    if (litter > 0.001) {
        float far = smoothstep(90.0, 260.0, dist);
        vec3 floorC = far < 1.0 ? mix(woodlandFloor(p, cover.b, cover.a), canopyC, far) : canopyC;
        col = mix(col, floorC, litter);
    }
    if (any(greaterThan(abs(p.xz), vec2(landscapeHalf - 1.0)))) {
        float patch = smoothstep(0.30, 0.52, wolfFbm3(p.xz + vec2(230.0, 410.0), 0.0019));
        float tree = smoothstep(3.0, 12.0, p.y)
                   * (1.0 - smoothstep(205.0, 290.0, p.y + (wolfN(p.xz, 0.005) - 0.5) * 70.0));
        col = mix(col, canopyC, tree * (0.55 + 0.45 * patch) * (1.0 - rock) * 0.94);
    }

    // Snow: lower on north faces, sheds off steep rock, blankets the high summits.
    float line = 600.0 + (wolfFbm3(p.xz, 0.0035) - 0.5) * 300.0 + n.z * 110.0;
    float snow = smoothstep(line, line + 130.0, p.y);
    float hold = smoothstep(0.34, 0.60, n.y + (wolfN(p.xz, 0.03) - 0.5) * 0.14);
    snow *= mix(hold, 1.0, smoothstep(1500.0, 2400.0, p.y) * 0.5);
    col = mix(col, vec3(0.90, 0.93, 0.97), snow);

    // River gravel and lake beach; dark and glossy at the waterline, teal with depth.
    float gravel = 1.0 - smoothstep(0.9, 2.2, p.y + (wolfFbm3(p.xz, 0.05) - 0.5) * 1.0);
    if (gravel > 0.001) {
        vec3 gravelC = mix(vec3(0.50, 0.48, 0.44), vec3(0.37, 0.36, 0.34), wolfN(p.xz, 0.55));
        gravelC *= 0.78 + 0.44 * wolfN(p.xz, 4.5);
        float wet = 1.0 - smoothstep(0.0, 0.5, p.y);
        terrainWet = max(terrainWet, gravel * wet * 0.7);
        col = mix(col, gravelC * mix(1.0, 0.52, wet), gravel);
        float depth = max(-p.y, 0.0);
        col = mix(col, vec3(0.040, 0.200, 0.210), 1.0 - exp(-depth * 0.45));
    }
    return col * (0.92 + 0.16 * wolfFbm3(p.xz, 0.03));
}
