#include "wolf_lab.h"
#include "renderer.h"
#include "wolf_render.h"
#include <cstdio>
#include <cstring>

namespace {
using J = QuadrupedGait;

glm::mat4 span(glm::vec3 a, glm::vec3 b, float width) {
    glm::vec3 z = b - a;
    float length = glm::length(z);
    z = length > 1e-5f ? z / length : glm::vec3(0, 1, 0);
    glm::vec3 x = fabsf(z.y) < .95f ? glm::normalize(glm::cross(glm::vec3(0, 1, 0), z)) : glm::vec3(1, 0, 0);
    glm::vec3 y = glm::cross(z, x);
    return glm::mat4(glm::vec4(x * width, 0), glm::vec4(y * width, 0), glm::vec4(z * length, 0),
                     glm::vec4((a + b) * .5f, 1));
}

// Reference ranges: Souza et al. 2021 (forelimb), Fischer et al. 2018 (stifle, hip).
struct Reference { float scapula, elbow[2], carpus[2], stifle[2], hip; };
const Reference walkRef = {19, {114, 153}, {111, 210}, {107, 134}, 49};
const Reference trotRef = {24, {114, 153}, {97, 220}, {86, 134}, 52};
}

void WolfLab::draw(Renderer& r, const Frustum&) const {
    if (!active) return;
    const bool shadow = r.active == &r.depthShader;
    r.drawCube({stage.x, stage.y - .25f, stage.z}, {60.f, .5f, 12.f}, {.36f, .38f, .35f});
    if (showMesh) drawWolfBody(r, body.p.data(), jaw, ears);
    if (clip >= 0) drawWolfBody(r, clipJoints.data(), .1f, .3f);    // reference clip, beside ours
    if (shadow) return;
    // Stage markings: a line every metre (brighter every 5 m) to judge stride.
    for (int x = -30; x <= 30; ++x) {
        const bool five = x % 5 == 0;
        r.drawCube({stage.x + x, stage.y + .003f, stage.z}, {five ? .05f : .02f, .004f, 12.f},
                   five ? glm::vec3(.62f, .64f, .6f) : glm::vec3(.46f, .48f, .45f));
    }
    r.drawCube({stage.x, stage.y + .004f, stage.z}, {60.f, .005f, .02f}, {.55f, .57f, .53f});
    if (showBody) {
        for (int i = 0; i < body.boneCount; ++i)
            r.drawCubeModel(span(body.p[body.links[i].a], body.p[body.links[i].b], .018f), {.2f, .85f, .95f});
        for (const glm::vec3& p : body.p) r.drawCube(p, glm::vec3(.03f), {.1f, .5f, 1.f});
    }
    if (showBody && clip >= 0)
        for (int i = 0; i < body.boneCount; ++i)
            r.drawCubeModel(span(clipJoints[body.links[i].a], clipJoints[body.links[i].b], .018f), {.95f, .3f, .85f});
    if (showPose)
        for (int i = 0; i < body.boneCount; ++i)
            r.drawCubeModel(span(gait.joints[body.links[i].a], gait.joints[body.links[i].b], .012f),
                            {1.f, .55f, .1f});
    if (showFeet)
        for (const auto& f : gait.feet)
            r.drawCube(f.planted ? f.pos : f.goal, glm::vec3(.04f),
                       f.planted ? glm::vec3(.2f, .9f, .3f) : glm::vec3(.95f, .25f, .15f));
}

void WolfLab::drawHud(Renderer& r) const {
    if (!active) return;
    r.beginHUD();
    r.drawRect({-.2f, .53f}, {1.6f, .94f}, {.04f, .05f, .05f}, .62f);    // keeps text readable on sky
    char line[160];
    float y = .92f;
    const glm::vec3 title(1.f, .9f, .6f), text(.92f, .94f, .9f), dim(.75f, .8f, .78f);
    auto put = [&](const char* s, glm::vec3 c, float h = .03f) { r.drawText(s, -.98f, y, h, c, .95f); y -= h * 1.45f; };

    snprintf(line, sizeof(line), "WOLF LAB   %s (Z/X)", moveName(move));
    put(line, title, .036f);
    snprintf(line, sizeof(line), "speed %.1f m/s now %.1f (Up/Down, Shift x10)   time %.2gx (brackets)   %s", speed, pace, timeScale,
             paused ? "PAUSED (Space, . = step)" : "Space pause, . step");
    put(line, text);
    const float withers = body.p[J::ScapulaLeft].y - stage.y;
    const float strideLength = gait.frequency > 0 ? pace / gait.frequency : 0.f;
    static const char* states[] = {"standing", "fallen", "rising", "dead"};
    snprintf(line, sizeof(line), "gait %s   Froude %.2f   %.2f strides/s   duty %.2f   stride %.2f m = %.2f withers   body %s %.2f",
             species.gaits[gait.gait].name, gait.fr, gait.frequency, gait.duty, strideLength,
             withers > 0 ? strideLength / withers : 0.f, states[body.state], body.strength);
    put(line, text);

    const Reference* ref = gait.gait == 0 ? &walkRef : gait.gait == 1 ? &trotRef : nullptr;
    if (clip >= 0) {
        const Clip& c = clips[clip];
        const int f = int(fmodf(clipTime * c.fps, float(c.frames)));
        char name[32];
        for (int i = 0; i < 32; ++i) name[i] = c.name[i] == '_' ? ' ' : c.name[i];    // the HUD font has no '_'
        name[31] = 0;
        snprintf(line, sizeof(line), "CLIP (ahead) %s  frame %d/%u  %.2f m/s  (G next, Shift+G back)  B match speed and phase %s",
                 name, f + 1, c.frames, c.speed, syncSpeed ? "ON" : "off");
        put(line, {.95f, .6f, .9f});
    } else if (clipCount) {
        snprintf(line, sizeof(line), "G: show a reference clip beside this wolf (%d clips)", clipCount);
        put(line, dim, .026f);
    }
    put(clip >= 0 ? "ANGLES (left legs)   now     last stride      reference      clip now"
                  : "ANGLES (left legs)   now     last stride      reference", title);
    // Last full stride; while standing (no stride ends) the running range instead.
    char clipBuf[16];
    auto clipText = [&](int a) -> const char* {
        if (clip < 0) return "";
        snprintf(clipBuf, sizeof(clipBuf), "%.0f", clipAngles[a]);
        return clipBuf;
    };
    auto seen = [&](int a) -> const Range& { return shown[a].lo <= shown[a].hi ? shown[a] : stride[a]; };
    auto range = [&](const char* name, int a, const float* refRange) {
        char refText[32] = "-";
        if (refRange) snprintf(refText, sizeof(refText), "%.0f..%.0f", refRange[0], refRange[1]);
        snprintf(line, sizeof(line), "  %-8s          %5.0f   %5.0f..%-5.0f     %-14s %s", name, current[a],
                 seen(a).lo, seen(a).hi, refText, clipText(a));
        put(line, text);
    };
    auto rom = [&](const char* name, int a, float refRom) {
        char refText[32] = "-";
        if (ref) snprintf(refText, sizeof(refText), "range %.0f", refRom);
        snprintf(line, sizeof(line), "  %-8s          %5.0f   range %-5.0f     %-14s %s", name, current[a],
                 seen(a).hi - seen(a).lo, refText, clipText(a));
        put(line, text);
    };
    rom("scapula", Scapula, ref ? ref->scapula : 0);
    range("elbow", Elbow, ref ? ref->elbow : nullptr);
    range("carpus", Carpus, ref ? ref->carpus : nullptr);
    range("stifle", Stifle, ref ? ref->stifle : nullptr);
    rom("hip", Hip, ref ? ref->hip : 0);

    put("FOOTFALL (planted #, newest right)", title);
    static const char* legs[4] = {"LF", "RF", "LH", "RH"};
    for (int l = 0; l < 4; ++l) {
        char bar[80];
        int n = 0;
        for (uint8_t bits : footfall) bar[n++] = bits & (1 << l) ? '#' : '.';
        bar[n] = 0;
        snprintf(line, sizeof(line), "  %s %s", legs[l], bar);
        put(line, text, .024f);
    }
    y -= .01f;
    put("7 side  8 front  9 top  0 three-quarter  mouse orbit  -/= zoom", dim, .026f);
    snprintf(line, sizeof(line), "N mesh %s  U physics body %s  I planned pose %s  O feet %s   Y snapshot   R reload tuning",
             showMesh ? "on" : "off", showBody ? "on" : "off", showPose ? "on" : "off", showFeet ? "on" : "off");
    put(line, dim, .026f);
    if (status[0]) put(status, title, .026f);
    if (!menuOpen) put("Tab: menu of movements and clips (mouse)", {.6f, .85f, 1.f}, .026f);
    drawMenu(r);
    r.endHUD();
}
