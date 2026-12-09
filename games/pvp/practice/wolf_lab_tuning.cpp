#include "wolf_lab.h"
#include <sys/stat.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <direct.h>
#endif

namespace {
using J = QuadrupedGait;
constexpr const char* TuningFile = "wolf-tuning.txt";

struct Field { const char* name; float* value; int count; };

int fields(QuadrupedSpecies& s, Gait* g, Field* out) {
    const Field list[] = {
        {"frontLeg", s.frontLeg, 3}, {"hindLeg", s.hindLeg, 3},
        {"frontHeight", &s.frontHeight, 1}, {"hindHeight", &s.hindHeight, 1},
        {"bodyHalf", &s.bodyHalf, 1}, {"hipHalfWidth", &s.hipHalfWidth, 1},
        {"neckBase", s.neckBase, 2}, {"neck", &s.neck, 1}, {"head", &s.head, 1}, {"muzzle", &s.muzzle, 1},
        {"tailSegment", &s.tailSegment, 1}, {"frontPastern", &s.frontPastern, 1},
        {"hindPastern", &s.hindPastern, 1}, {"neckPitch", s.neckPitch, 3}, {"neckBaseLow", s.neckBaseLow, 2},
        {"mass", &s.mass, 1}, {"tailBase", s.tailBase, 2}, {"spineAt", s.spineAt, 2},
        {"spineArch", &s.spineArch, 1}, {"scapula", s.scapula, 3}, {"scapulaSwing", &s.scapulaSwing, 1},
        {"swingCurl", s.swingCurl, 2}, {"pasternReach", s.pasternReach, 2}, {"maxExtend", s.maxExtend, 2},
        {"swingLift", s.swingLift, 2}, {"pasternLoad", s.pasternLoad, 2}, {"strideScale", &s.strideScale, 1},
        {"trackWidth", s.trackWidth, 2}, {"headPitch", &s.headPitch, 1}, {"tailAngle", &s.tailAngle, 1}, {"tailRun", &s.tailRun, 1}, {"kneeOut", s.kneeOut, 2},
        {"walkPhase", g[0].phase, 4}, {"walkDuty", &g[0].duty, 1}, {"walkDutyHind", &g[0].dutyHind, 1}, {"walkLift", &g[0].lift, 1}, {"walkLiftHind", &g[0].liftHind, 1}, {"walkDrop", &g[0].drop, 1}, {"walkToTrot", &g[0].froudeUp, 1},
        {"trotPhase", g[1].phase, 4}, {"trotDuty", &g[1].duty, 1}, {"trotDutyHind", &g[1].dutyHind, 1}, {"trotLift", &g[1].lift, 1}, {"trotLiftHind", &g[1].liftHind, 1}, {"trotDrop", &g[1].drop, 1}, {"trotToGallop", &g[1].froudeUp, 1},
        {"trotToWalk", &g[1].froudeDown, 1}, {"gallopPhase", g[2].phase, 4}, {"gallopDuty", &g[2].duty, 1}, {"gallopDutyHind", &g[2].dutyHind, 1}, {"gallopLift", &g[2].lift, 1}, {"gallopLiftHind", &g[2].liftHind, 1}, {"gallopDrop", &g[2].drop, 1},
        {"gallopToTrot", &g[2].froudeDown, 1}};
    int n = int(sizeof(list) / sizeof(list[0]));
    for (int i = 0; i < n; ++i) out[i] = list[i];
    return n;
}

long long stamp(const char* path) {
    struct stat info;
    return stat(path, &info) == 0 ? (long long)info.st_mtime : 0;
}

float angle(glm::vec3 a, glm::vec3 b, glm::vec3 c) {
    glm::vec3 u = glm::normalize(a - b), v = glm::normalize(c - b);
    return glm::degrees(acosf(glm::clamp(glm::dot(u, v), -1.f, 1.f)));
}
}

void WolfLab::writeTuning() const {
    FILE* f = fopen(TuningFile, "w");
    if (!f) return;
    fprintf(f, "# Wolf lab tuning. Edit, save, and the lab reloads it (or press R).\n"
               "# Lengths in metres, angles in degrees. Phases: FL FR HL HR. Delete to reset.\n");
    Field list[64];
    QuadrupedSpecies s = species;
    std::array<Gait, 3> g = gaits;
    const int n = fields(s, g.data(), list);
    for (int i = 0; i < n; ++i) {
        fprintf(f, "%-14s", list[i].name);
        for (int k = 0; k < list[i].count; ++k) fprintf(f, " %g", list[i].value[k]);
        fprintf(f, "\n");
    }
    fclose(f);
}

// Reads wolf_tuning.txt when it changed (or `force`); writes it first if missing.
bool WolfLab::loadTuning(bool force) {
    long long now = stamp(TuningFile);
    if (!now) { writeTuning(); now = stamp(TuningFile); force = true; }
    if (!force && now == tuningStamp) return true;
    tuningStamp = now;
    FILE* f = fopen(TuningFile, "r");
    if (!f) { snprintf(status, sizeof(status), "tuning: cannot open %s", TuningFile); return false; }
    Field list[64];
    const int n = fields(species, gaits.data(), list);
    char line[256];
    int number = 0;
    tuningError = 0;
    while (fgets(line, sizeof(line), f)) {
        ++number;
        char name[32];
        int used = 0;
        if (line[0] == '#' || sscanf(line, "%31s%n", name, &used) != 1) continue;
        int i = 0;
        while (i < n && strcmp(list[i].name, name) != 0) ++i;
        float v[4];
        int got = i < n ? sscanf(line + used, "%f %f %f %f", v, v + 1, v + 2, v + 3) : 0;
        if (i == n || got != list[i].count) { if (!tuningError) tuningError = number; continue; }
        for (int k = 0; k < got; ++k) list[i].value[k] = v[k];
    }
    fclose(f);
    if (tuningError) snprintf(status, sizeof(status), "tuning: line %d not understood, rest applied", tuningError);
    else snprintf(status, sizeof(status), "tuning: %s loaded", TuningFile);
    if (frame > 0) restart();
    return tuningError == 0;
}

// Joint angles of the left legs, the way the reference papers measure them.
void WolfLab::angles(const glm::vec3* q, float heading, float* out) {
    const glm::vec3 f(cosf(glm::radians(heading)), 0, sinf(glm::radians(heading)));
    const glm::vec3 side(-f.z, 0, f.x);
    const glm::vec3 blade = q[J::FrontLeft] - q[J::ScapulaLeft];
    const glm::vec3 el = q[J::FrontLeft + 1], ca = q[J::FrontLeft + 2], paw = q[J::FrontLeft + 3];
    const float fold = glm::dot(glm::cross(glm::normalize(ca - el), glm::normalize(paw - ca)), side);
    const glm::vec3 trunk = glm::normalize(q[J::SpineA] - q[J::Pelvis]);
    const glm::vec3 femur = glm::normalize(q[J::HindLeft + 1] - q[J::HindLeft]);
    out[Scapula] = glm::degrees(atan2f(-blade.y, -glm::dot(blade, f)));
    out[Elbow] = angle(q[J::FrontLeft], el, ca);
    out[Carpus] = 180.f + (fold < 0 ? -1.f : 1.f) * (180.f - angle(el, ca, paw));
    out[Stifle] = angle(q[J::HindLeft], q[J::HindLeft + 1], q[J::HindLeft + 2]);
    out[Hip] = glm::degrees(atan2f(glm::dot(glm::cross(trunk, femur), side), glm::dot(trunk, femur)));
}

// Ranges collect over one stride of the physics body, then show.
void WolfLab::measure() {
    angles(body.p.data(), heading, current);
    if (gait.stride < prevStride) { shown = stride; stride = {}; }
    prevStride = gait.stride;
    for (int a = 0; a < AngleCount; ++a) stride[a].add(current[a]);
}

void WolfLab::saveSnapshot() {
#ifdef _WIN32
    _mkdir("wolf-lab");
#else
    mkdir("wolf-lab", 0755);
#endif
    ++snapshot;
    snprintf(shotPath, sizeof(shotPath), "wolf-lab/lab-%03d.ppm", snapshot);
    char text[64];
    snprintf(text, sizeof(text), "wolf-lab/lab-%03d.txt", snapshot);
    FILE* f = fopen(text, "w");
    if (!f) { snprintf(status, sizeof(status), "snapshot: cannot write wolf-lab/"); return; }
    fprintf(f, "move %s\nspeed %.2f\nframe %d\nmove_time %.3f\ntime_scale %.2f\nview %d\n",
            moveName(move), speed, frame, moveTime, timeScale, view);
    fprintf(f, "gait %s\nfroude %.3f\nstride_phase %.3f\nduty %.3f\nbody_state %d\nstrength %.2f\n",
            species.gaits[gait.gait].name, gait.fr, gait.stride, gait.duty, int(body.state), body.strength);
    const char* names[AngleCount] = {"scapula", "elbow", "carpus", "stifle", "hip"};
    for (int a = 0; a < AngleCount; ++a)
        fprintf(f, "%s %.1f (last stride %.1f..%.1f)\n", names[a], current[a], shown[a].lo, shown[a].hi);
    for (int l = 0; l < 4; ++l) fprintf(f, "foot%d planted %d\n", l, int(gait.feet[l].planted));
    fprintf(f, "# tuning at this moment\n");
    fclose(f);
    // Append the live tuning values so the snapshot reproduces exactly.
    FILE* t = fopen(TuningFile, "r");
    FILE* out = fopen(text, "a");
    if (t && out) { char line[256]; while (fgets(line, sizeof(line), t)) fputs(line, out); }
    if (t) fclose(t);
    if (out) fclose(out);
    shotPending = true;
    snprintf(status, sizeof(status), "snapshot: wolf-lab/lab-%03d (.ppm + .txt)", snapshot);
}

// Baked reference clips (tools/wolf/export_clips.py): 30 joints per frame.
bool WolfLab::loadClips() {
    FILE* f = fopen("models/textures/wolf/clips.bin", "rb");
    if (!f) f = fopen("textures/wolf/clips.bin", "rb");
    if (!f) return false;
    struct Header { char magic[4]; uint32_t clips, joints; } header{};
    bool valid = fread(&header, sizeof(header), 1, f) == 1 && memcmp(header.magic, "WCL1", 4) == 0 &&
                 header.joints == uint32_t(QuadrupedBody::N) && header.clips <= uint32_t(MaxClips);
    uint32_t total = 0;
    for (uint32_t c = 0; valid && c < header.clips; ++c) {
        Clip& clip = clips[c];
        valid = fread(clip.name, 32, 1, f) == 1 && fread(&clip.frames, 4, 1, f) == 1 &&
                fread(&clip.fps, 4, 1, f) == 1 && fread(&clip.speed, 4, 1, f) == 1 &&
                clip.frames > 0 && clip.frames < 2000;
        clip.name[31] = 0;
        clip.offset = total;
        total += clip.frames * header.joints;
        clipFrames.resize(total);
        valid = valid && fread(&clipFrames[clip.offset], sizeof(glm::vec3), clip.frames * header.joints, f) ==
                         clip.frames * header.joints;
        // Centre each clip on its average body centre so it walks beside the lab wolf.
        float centre = 0;
        for (uint32_t i = 0; valid && i < clip.frames; ++i) {
            const glm::vec3* q = &clipFrames[clip.offset + i * header.joints];
            centre += (q[J::Pelvis].x + q[J::Chest].x) * .5f;
        }
        centre /= float(clip.frames);
        for (uint32_t i = clip.offset; valid && i < total; ++i) clipFrames[i].x -= centre;
        // Front-left touchdown frame: the paw comes down to within 1.2 cm of the floor.
        clip.touchdown = 0;
        for (uint32_t i = 0; valid && i < clip.frames; ++i) {
            const float now = clipFrames[clip.offset + i * header.joints + J::FrontLeft + 3].y;
            const float before = clipFrames[clip.offset + ((i + clip.frames - 1) % clip.frames) * header.joints + J::FrontLeft + 3].y;
            if (now < .037f && before >= .037f) { clip.touchdown = i; break; }
        }
    }
    fclose(f);
    clipCount = valid ? int(header.clips) : 0;
    if (!valid) clipFrames.clear();
    return valid;
}

void WolfLab::stepClip(float dt) {
    if (clip < 0) return;
    const Clip& c = clips[clip];
    clipTime += dt;
    float t = fmodf(clipTime * c.fps, float(c.frames));
    if (action >= 0) t = actionTime * float(c.frames - 1);    // an action: the clip follows its progress
    else if (syncSpeed && gait.frequency > 0)    // lock to our stride: front-left paws land together
        t = fmodf(float(c.touchdown) + QuadrupedGait::legPhase(gait.stride, gait.offsets[0]) * float(c.frames),
                  float(c.frames));
    const uint32_t a = uint32_t(t) % c.frames, b = (a + 1) % c.frames;
    const float w = t - floorf(t);
    const glm::vec3 place(root.x + 1.6f, stage.y, root.z);    // walking just ahead of the lab wolf
    for (int i = 0; i < QuadrupedBody::N; ++i)
        clipJoints[i] = glm::mix(clipFrames[c.offset + a * QuadrupedBody::N + i],
                                 clipFrames[c.offset + b * QuadrupedBody::N + i], w) + place;
    angles(clipJoints.data(), 0.f, clipAngles);
}
