#pragma once
// MAP_WOLF: northern wilderness (Altai / Yukon). Shared by rendering & physics.
// Compass north is +z, east is -x. One broad, rounded mountain range rises east of the
// river and is walkable to its snowy summits (slopes mostly under 25 deg). The river runs
// north along its foot through open flats into a lake. West of the river is open steppe with low swells.
// Water is the single y = 0 plane.

constexpr float WOLF_HALF       = 3072.0f;   // 6x6 km playable area
constexpr float WOLF_VISTA_HALF = 10240.0f;  // 20x20 km mountain vista
constexpr float WOLF_TREELINE   = 250.0f;

inline float wolfSmooth(float a, float b, float x) {
    return terrSmooth(terrClamp01((x - a) / (b - a)));
}

// Quintic value noise [0..1] with analytic derivatives.
inline float wolfNoiseD(float x, float z, float& dx, float& dz) {
    float xf = floorf(x), zf = floorf(z);
    int xi = (int)xf, zi = (int)zf;
    float fx = x - xf, fz = z - zf;
    float ux = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
    float uz = fz * fz * fz * (fz * (fz * 6.0f - 15.0f) + 10.0f);
    float dux = 30.0f * fx * fx * (fx * (fx - 2.0f) + 1.0f);
    float duz = 30.0f * fz * fz * (fz * (fz - 2.0f) + 1.0f);
    float a = terrHash(xi, zi), b = terrHash(xi + 1, zi);
    float c = terrHash(xi, zi + 1), d = terrHash(xi + 1, zi + 1);
    float k1 = b - a, k2 = c - a, k4 = a - b - c + d;
    dx = dux * (k1 + k4 * uz);
    dz = duz * (k2 + k4 * ux);
    return a + k1 * ux + k2 * uz + k4 * ux * uz;
}

inline float wolfNoise(float x, float z) {
    float dx, dz;
    return wolfNoiseD(x, z, dx, dz);
}
// Coarse terrain meshes drop the octaves their grid cannot carry (they alias into a hatch).
inline int gWolfCoarse = 0;
// Smooth fbm [0..1]: rounded shoulders, spurs and hollows.
inline float wolfFbm(float x, float z, int octaves) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * wolfNoise(x, z);
        norm += amp;
        amp *= 0.42f;
        float nx = (x * 0.80f - z * 0.60f) * 2.0f + 13.7f;
        z = (x * 0.60f + z * 0.80f) * 2.0f - 5.3f;
        x = nx;
    }
    return sum / norm;
}

inline float wolfPolyDist(float x, float z, const float (*p)[2], int n, float* tOut = nullptr) {
    float best = 1e18f, bestT = 0.0f;
    for (int i = 0; i + 1 < n; ++i) {
        float ax = p[i][0], az = p[i][1], abx = p[i + 1][0] - ax, abz = p[i + 1][1] - az;
        float t = terrClamp01(((x - ax) * abx + (z - az) * abz) / (abx * abx + abz * abz));
        float dx = x - (ax + abx * t), dz = z - (az + abz * t);
        float d = dx * dx + dz * dz;
        if (d < best) { best = d; bestT = (i + t) / float(n - 1); }
    }
    if (tOut) *tOut = bestT;
    return sqrtf(best);
}

// River centreline: Catmull-Rom through hand-placed meanders, sampled once.
struct WolfRiver {
    static constexpr int SUB = 6, KNOTS = 23, N = (KNOTS - 1) * SUB + 1;
    float p[N][2];
    WolfRiver() {
        static const float K[KNOTS][2] = {
            {1900, -9500}, {1500, -6800}, { 520, -4700}, { 440, -3300}, { 330, -2600},
            { 400, -2200}, { 240, -1850}, {  40, -1620}, { 120, -1300}, { 340, -1050},
            { 250,  -720}, { -60,  -560}, {-270,  -330}, {-190,   -20}, {  90,   150},
            { 250,   430}, {  80,   700}, {-220,   820}, {-380,  1080}, {-300,  1400},
            {-100,  1750}, {-330,  2100}, {-320,  2900}};
        for (int i = 0; i < N; ++i) {
            int s = i / SUB;
            float t = float(i % SUB) / SUB;
            if (s >= KNOTS - 1) { s = KNOTS - 2; t = 1.0f; }
            const float* a = K[s > 0 ? s - 1 : 0];
            const float* b = K[s];
            const float* c = K[s + 1];
            const float* d = K[s + 2 < KNOTS ? s + 2 : KNOTS - 1];
            for (int k = 0; k < 2; ++k)
                p[i][k] = 0.5f * (2 * b[k] + (c[k] - a[k]) * t
                        + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                        + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t * t * t);
        }
    }
};
inline float wolfRiverDist(float x, float z) {
    static const WolfRiver river;
    return wolfPolyDist(x, z, river.p, WolfRiver::N);
}

// Signed metres outside the lowland (valley floor + lake basin); negative inside.
inline float wolfLakeDist(float x, float z) {
    float dx = (x + 350.0f) / 2600.0f, dz = (z - 3700.0f) / 1500.0f;
    float shore = (terrValueNoise(x * 0.0021f + 3.0f, z * 0.0021f + 9.0f) - 0.5f) * 0.20f
                + (terrValueNoise(x * 0.0090f - 7.0f, z * 0.0090f + 2.0f) - 0.5f) * 0.05f;
    float d = (sqrtf(dx * dx + dz * dz) + shore - 1.0f) * 1500.0f;
    // Spruce headland from the north shore and a small island keep the lake from reading empty.
    float hx = (x + 980.0f) / 170.0f, hz = (z - 2450.0f) / 420.0f;
    d = fmaxf(d, (1.0f - sqrtf(hx * hx + hz * hz)) * 170.0f);
    float ix = (x - 420.0f) / 120.0f, iz = (z - 2560.0f) / 80.0f;
    d = fmaxf(d, (1.0f - sqrtf(ix * ix + iz * iz)) * 80.0f);
    return d;
}

inline float wolfValleyDist(float x, float z) {
    static const float A[][2] = {
        {1900, -9500}, {1500, -6800}, { 500, -4700}, { 380, -2600}, { 150, -1500},
        { -80,  -500}, { -40,   400}, {-300,  1300}, {-300,  3400}};
    // Narrow in the far north, opening to wide flats above the lake.
    float halfW = 110.0f + 270.0f * wolfSmooth(-3400.0f, -1700.0f, z)
                + 300.0f * wolfSmooth(-1500.0f, 100.0f, z) + 250.0f * wolfSmooth(200.0f, 1600.0f, z);
    halfW *= 0.82f + 0.36f * terrValueNoise(x * 0.0012f + 31.0f, z * 0.0012f - 12.0f);
    return wolfPolyDist(x, z, A, 9) - halfW;
}

struct WolfSite { float h, river, low, lake; };

// Wavy foot of the range: mountains lie east (-x) of this line.
inline float wolfFootX(float z) {
    return -620.0f + (wolfNoise(z * 0.0009f + 13.0f, 4.7f) - 0.5f) * 520.0f;
}

inline WolfSite wolfSite(float x, float z) {
    WolfSite s;
    s.lake = wolfLakeDist(x, z);
    float valley = wolfValleyDist(x, z);
    s.river = valley < 420.0f ? wolfRiverDist(x, z) : 1e6f;
    const int oct = gWolfCoarse ? 3 : 5;

    // Flats: low swells, a faint terrace away from the river, banks rising upstream.
    float north = wolfSmooth(600.0f, -3400.0f, z);
    float h = 3.4f + north * 7.0f
            + (terrValueNoise(x * 0.0016f + 5.0f, z * 0.0016f + 19.0f) - 0.5f) * 5.0f
            + (terrValueNoise(x * 0.0070f - 13.0f, z * 0.0070f + 7.0f) - 0.5f) * 2.2f
            + wolfSmooth(140.0f, 420.0f, s.river) * 3.0f;

    // Low swells away from the river corridor and the lake.
    float side = wolfSmooth(100.0f, 1500.0f, valley);
    float relief = side * (6.0f + 38.0f * wolfFbm(x * 0.0013f + 61.0f, z * 0.0013f - 27.0f, oct));

    // The range: height grows with distance east (-x) of the foot line and away from the
    // river flats and lake, on a near-linear profile so the climb stays even.
    float a = wolfFootX(z) - x, b = fminf(valley, s.lake) * 0.9f;
    float k = terrClamp01(0.5f + 0.5f * (b - a) / 500.0f);
    float inward = b + (a - b) * k - 500.0f * k * (1.0f - k);
    if (inward > 0.0f) {
        float u = terrClamp01(inward / 2300.0f);
        float profile = 0.5f * u + 0.5f * terrSmooth(u);
        // Separate rounded summits and saddles along the crest; spurs and side valleys below.
        float summit = 540.0f + 340.0f * wolfNoise(x * 0.00065f + 3.0f, z * 0.00065f + 8.0f);
        float back = 1.0f - 0.62f * wolfSmooth(-3300.0f, -4800.0f, x);   // highland behind the crest
        float body = summit * profile * back * (0.82f + 0.36f * wolfFbm(x * 0.0009f + 4.1f, z * 0.0009f - 2.3f, oct));
        // Benches and short steeper steps: rugged to look at, easy to walk around.
        body = terrTerrace(body, 85.0f, 0.10f);
        // Shallow gullies draining the slopes.
        float gully = fabsf(2.0f * wolfNoise(x * 0.0042f + 19.0f, z * 0.0042f - 7.0f) - 1.0f);
        body -= 7.0f * (1.0f - gully) * terrClamp01(inward / 400.0f);
        relief += fmaxf(body, 0.0f);
    }
    h += relief;
    s.low = relief * 6.0f - 30.0f;

    // Lake: gravel beach shelving to deep water.
    float beach = fmaxf(-11.0f, fminf(s.lake * 0.040f, 4.0f));
    if (s.lake < -30.0f) beach = fmaxf(-11.0f, -1.2f + (s.lake + 30.0f) * 0.022f);
    h += (beach - h) * (1.0f - wolfSmooth(-10.0f, 130.0f, s.lake));
    float hx = (x + 980.0f) / 170.0f, hz = (z - 2450.0f) / 420.0f;
    h += 11.0f * (1.0f - wolfSmooth(0.15f, 0.95f, sqrtf(hx * hx + hz * hz)));
    float ix = (x - 420.0f) / 120.0f, iz = (z - 2560.0f) / 80.0f;
    h += 13.0f * (1.0f - wolfSmooth(0.10f, 0.90f, sqrtf(ix * ix + iz * iz)));

    if (s.river < 400.0f) {
        float reach = wolfSmooth(-3600.0f, -2700.0f, z);
        float along = wolfSmooth(-2600.0f, 1400.0f, z);
        float halfW = 20.0f + along * 20.0f + (terrValueNoise(x * 0.006f, z * 0.006f) - 0.5f) * 14.0f;
        // Pale gravel bars flanking the channel, wide on one bank and narrow on the other.
        float barW = halfW + 16.0f + terrValueNoise(x * 0.0045f + 19.0f, z * 0.0045f) * 70.0f;
        float bar = wolfSmooth(halfW * 0.8f, barW, s.river);
        h += (0.15f + 2.3f * bar - h) * (1.0f - bar) * 0.9f * reach;
        // Channel with braided shoals that surface as gravel islands and fords.
        float shoal = wolfSmooth(0.60f, 0.78f, terrValueNoise(x * 0.011f + 71.0f, z * 0.011f + 13.0f));
        float bed = -1.9f + shoal * 2.25f;
        float chan = (1.0f - wolfSmooth(halfW * 0.35f, halfW * 1.05f, s.river)) * reach;
        h += (fminf(h, bed) - h) * chan;
    }
    if (h > 0.5f && !gWolfCoarse) h += (terrValueNoise(x * 0.09f, z * 0.09f) - 0.5f) * 0.28f;
    s.h = h;
    return s;
}

inline float wolfHeight(float x, float z) { return wolfSite(x, z).h; }

// Forest density [0..1]: taiga on the hills, riparian strips, wooded headland and island;
// open steppe on the flats; trees thin out at the treeline.
inline float wolfForest(float x, float z) {
    WolfSite s = wolfSite(x, z);
    if (s.h < 1.9f || s.h > WOLF_TREELINE + 45.0f) return 0.0f;
    float warp = terrValueNoise(x * 0.004f + 17.0f, z * 0.004f - 11.0f) - 0.5f;
    float macro = terrValueNoise(x * 0.0014f + 23.0f + warp * 0.4f, z * 0.0014f + 41.0f + warp * 0.4f);
    float clump = terrValueNoise(x * 0.0055f - 9.0f, z * 0.0055f + 31.0f);
    float patch = wolfSmooth(0.40f, 0.62f, macro * 0.65f + clump * 0.35f);

    float hills = wolfSmooth(-60.0f, 220.0f, s.low);
    // Flats: mostly open, copses toward the valley edges; hills: closed taiga with glades.
    float grove = wolfSmooth(0.60f, 0.72f, macro * 0.45f + clump * 0.55f) * 0.85f;
    grove *= 1.0f - 0.9f * wolfSmooth(200.0f, 700.0f, x);   // open steppe west (+x) of the river
    float d = grove * (1.0f - hills) + (0.50f + 0.50f * patch) * hills;
    float riparian = wolfSmooth(60.0f, 90.0f, s.river) * (1.0f - wolfSmooth(110.0f, 190.0f, s.river))
                   * wolfSmooth(0.42f, 0.60f, clump);
    d = fmaxf(d, riparian * 0.75f);
    float hx = (x + 980.0f) / 170.0f, hz = (z - 2450.0f) / 420.0f;
    d = fmaxf(d, 0.95f * (1.0f - wolfSmooth(0.45f, 0.95f, sqrtf(hx * hx + hz * hz))));
    float ix = (x - 420.0f) / 120.0f, iz = (z - 2560.0f) / 80.0f;
    d = fmaxf(d, 0.90f * (1.0f - wolfSmooth(0.40f, 0.85f, sqrtf(ix * ix + iz * iz))));

    float treeline = WOLF_TREELINE + (terrValueNoise(x * 0.005f, z * 0.005f) - 0.5f) * 60.0f;
    d *= 1.0f - wolfSmooth(treeline - 45.0f, treeline + 15.0f, s.h);
    d *= wolfSmooth(1.9f, 3.2f, s.h);
    return terrClamp01(d);
}

// Lobby tree set: imported spruces (8, 9) in boreal/subalpine forest; elms (10-16) along water and edges.
inline int wolfTreeType(float x, float z, float forest) {
    unsigned n = unsigned(int(floorf(x * 8.0f))) * 374761393u + unsigned(int(floorf(z * 8.0f))) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    n ^= n >> 16;
    float r = float(n % 1000u) * 0.001f;
    WolfSite s = wolfSite(x, z);
    float stand = terrValueNoise(x * 0.0085f + 77.0f, z * 0.0085f - 41.0f);
    bool riparian = s.river < 175.0f || s.lake < 85.0f;
    float leaf = (riparian ? 0.42f : 0.08f) + 0.48f * (1.0f - forest) * wolfSmooth(0.38f, 0.68f, stand);
    if (s.h > WOLF_TREELINE - 65.0f) leaf *= 0.15f;
    if (r < leaf) return 10 + int((n >> 10) % 7u);
    return 8 + int((n >> 10) % 2u);
}
