#include "anatomy_mesh.h"
#include "renderer.h"
#include <vector>
#include <cmath>

namespace {
struct Builder {
    std::vector<float> v;
    std::vector<unsigned> idx;
    int sides, rings;

    // Smooth contoured limb/torso tube with rounded caps (replaces blocky prisms).
    void tube(glm::vec2 bot, glm::vec2 mid, glm::vec2 top, float h,
              glm::vec3 color, float spec = 0.06f) {
        const int segs = 4;
        const float ys[5] = {-0.5f, -0.25f, 0.0f, 0.25f, 0.5f};
        const glm::vec2 rs[5] = {
            bot * 0.92f,
            glm::mix(bot, mid, 0.55f),
            mid,
            glm::mix(mid, top, 0.55f),
            top * 0.92f
        };
        unsigned first = (unsigned)(v.size() / 10);
        for (int r = 0; r <= segs; ++r) {
            float y = ys[r] * h;
            glm::vec2 rad = rs[r];
            float dy = r == 0 ? -0.35f : (r == segs ? 0.35f : 0.0f);
            for (int s = 0; s <= sides; ++s) {
                float a = 6.2831853f * s / sides;
                float ca = cosf(a), sa = sinf(a);
                glm::vec3 p(ca * rad.x, y, sa * rad.y);
                glm::vec3 n = glm::normalize(glm::vec3(ca / fmaxf(rad.x, 0.05f), dy, sa / fmaxf(rad.y, 0.05f)));
                v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, color.r, color.g, color.b, spec});
            }
        }
        for (int r = 0; r < segs; ++r)
            for (int s = 0; s < sides; ++s) {
                unsigned a = first + r * (sides + 1) + s, b = a + sides + 1;
                idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
            }
    }

    void ellipsoid(glm::vec3 center, glm::vec3 radius, glm::vec3 color, float spec = 0.08f) {
        unsigned first = (unsigned)(v.size() / 10);
        for (int y = 0; y <= rings; ++y) {
            float lat = -1.5707963f + 3.14159265f * y / rings;
            for (int x = 0; x <= sides; ++x) {
                float a = 6.2831853f * x / sides;
                glm::vec3 unit(cosf(lat) * cosf(a), sinf(lat), cosf(lat) * sinf(a));
                glm::vec3 p = center + unit * radius;
                glm::vec3 n = glm::normalize(unit / radius);
                v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, color.r, color.g, color.b, spec});
            }
        }
        for (int y = 0; y < rings; ++y)
            for (int x = 0; x < sides; ++x) {
                unsigned a = first + y * (sides + 1) + x, b = a + sides + 1;
                idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
            }
    }
};
}

// Xbot-inspired articulated humanoid: matte dark-olive/slate tactical shell
// paired with high-contrast charcoal-metallic joint spheres so every bending
// shoulder, elbow, wrist, hip, knee, and ankle reads clearly in motion.
bool buildAnatomyMesh(Mesh& mesh, int part, bool low) {
    Builder b{{}, {}, low ? 10 : 18, low ? 8 : 12};
    const glm::vec3 shell(0.18f, 0.21f, 0.17f);    // matte tactical olive-slate plating
    const glm::vec3 trim(0.24f, 0.26f, 0.23f);     // lighter chest/limb armor accents
    const glm::vec3 joint(0.055f, 0.060f, 0.068f); // dark metallic mechanical joints
    const glm::vec3 visor(0.035f, 0.045f, 0.055f); // glossy dark helmet visor
    const glm::vec3 glove(0.075f, 0.080f, 0.075f); // tactical dark gloves/boots

    switch (part) {
    case Renderer::PART_TORSO:
        b.tube({0.40f, 0.34f}, {0.50f, 0.42f}, {0.58f, 0.44f}, 0.98f, shell, 0.05f);
        b.ellipsoid({0.0f, 0.14f, 0.12f}, {0.48f, 0.25f, 0.35f}, trim, 0.07f);    // chest plate
        b.ellipsoid({0.0f, 0.10f, -0.14f}, {0.42f, 0.25f, 0.28f}, trim, 0.06f);   // back plate
        for (float s : {-1.0f, 1.0f})
            b.ellipsoid({s * 0.56f, 0.36f, 0.0f}, {0.22f, 0.17f, 0.24f}, joint, 0.24f); // shoulder sockets
        b.ellipsoid({0.0f, -0.46f, 0.0f}, {0.38f, 0.15f, 0.32f}, joint, 0.24f);   // waist joint
        break;
    case Renderer::PART_PELVIS:
        b.tube({0.46f, 0.40f}, {0.48f, 0.42f}, {0.42f, 0.36f}, 1.15f, shell * 0.90f, 0.05f);
        b.ellipsoid({0.0f, 0.05f, 0.0f}, {0.49f, 0.24f, 0.42f}, joint, 0.20f);    // tactical belt
        for (float s : {-1.0f, 1.0f})
            b.ellipsoid({s * 0.32f, -0.42f, 0.0f}, {0.25f, 0.24f, 0.26f}, joint, 0.26f); // hip joints
        break;
    case Renderer::PART_HEAD:
        b.ellipsoid({0.0f, 0.04f, 0.0f}, {0.39f, 0.44f, 0.42f}, trim, 0.09f);     // helmet cranium
        b.ellipsoid({0.0f, -0.22f, 0.06f}, {0.30f, 0.24f, 0.34f}, shell, 0.06f);  // jaw guard
        b.ellipsoid({0.0f, 0.06f, 0.30f}, {0.30f, 0.14f, 0.16f}, visor, 0.45f);   // dark visor
        for (float s : {-1.0f, 1.0f})
            b.ellipsoid({s * 0.39f, 0.0f, -0.02f}, {0.08f, 0.14f, 0.12f}, joint, 0.22f); // ear cups
        break;
    case Renderer::PART_NECK:
        b.tube({0.34f, 0.34f}, {0.32f, 0.32f}, {0.34f, 0.34f}, 1.0f, joint, 0.22f);
        break;
    case Renderer::PART_ARM:
        b.ellipsoid({0.0f, -0.44f, 0.0f}, {0.44f, 0.16f, 0.44f}, joint, 0.28f);   // shoulder joint
        b.tube({0.42f, 0.40f}, {0.39f, 0.38f}, {0.32f, 0.32f}, 0.88f, shell, 0.05f);
        b.ellipsoid({0.0f, 0.44f, 0.0f}, {0.34f, 0.14f, 0.34f}, joint, 0.28f);    // elbow joint
        break;
    case Renderer::PART_FOREARM:
        b.tube({0.36f, 0.35f}, {0.33f, 0.32f}, {0.24f, 0.24f}, 0.88f, trim, 0.06f);
        b.ellipsoid({0.0f, 0.44f, 0.0f}, {0.25f, 0.11f, 0.25f}, joint, 0.26f);    // wrist joint
        break;
    case Renderer::PART_LEG:
        b.tube({0.46f, 0.46f}, {0.43f, 0.44f}, {0.33f, 0.34f}, 0.90f, shell, 0.05f);
        b.ellipsoid({0.0f, 0.44f, 0.04f}, {0.34f, 0.14f, 0.34f}, joint, 0.28f);   // knee joint
        break;
    case Renderer::PART_SHIN:
        b.tube({0.34f, 0.35f}, {0.36f, 0.38f}, {0.24f, 0.25f}, 0.90f, trim, 0.06f);
        b.ellipsoid({0.0f, 0.44f, 0.0f}, {0.25f, 0.11f, 0.25f}, joint, 0.26f);    // ankle joint
        break;
    case Renderer::PART_FOOT:
        b.tube({0.38f, 0.24f}, {0.40f, 0.26f}, {0.34f, 0.20f}, 0.95f, glove, 0.10f);
        b.ellipsoid({0.0f, 0.34f, 0.02f}, {0.34f, 0.22f, 0.20f}, glove, 0.12f);   // boot toe
        break;
    case Renderer::PART_HAND:
        b.ellipsoid({0.0f, 0.0f, -0.06f}, {0.34f, 0.42f, 0.26f}, glove, 0.10f);
        for (int finger = 0; finger < 4; ++finger)
            b.ellipsoid({-0.26f + finger * 0.17f, -0.10f, 0.18f}, {0.10f, 0.28f, 0.18f}, glove * 1.15f, 0.12f);
        b.ellipsoid({-0.35f, 0.15f, 0.06f}, {0.13f, 0.20f, 0.15f}, glove * 1.15f, 0.12f);
        break;
    default:
        return false;
    }
    return mesh.create(b.v.data(), b.v.size(), b.idx.data(), b.idx.size(), true, false, true);
}
