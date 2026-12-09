#include "wolf_lab.h"
#include "camera.h"
#include "terrain.h"
#include <SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using J = QuadrupedGait;
float gStageY = 0;
float stageGround(float, float) { return gStageY; }

// Lab keys, read straight from SDL so the game's input map stays untouched.
enum Key { MovePrev, MoveNext, Faster, Slower, Pause, Step, SlowerTime, FasterTime,
           ViewSide, ViewFront, ViewTop, ViewQuarter, ZoomOut, ZoomIn,
           ToggleMesh, ToggleBody, TogglePose, ToggleFeet, Snapshot, Reload, NextClip, SyncSpeed, Menu, KeyCount };
const SDL_Scancode keyCodes[KeyCount] = {
    SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_SPACE,
    SDL_SCANCODE_PERIOD, SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET,
    SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0, SDL_SCANCODE_MINUS,
    SDL_SCANCODE_EQUALS, SDL_SCANCODE_N, SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O,
    SDL_SCANCODE_Y, SDL_SCANCODE_R, SDL_SCANCODE_G, SDL_SCANCODE_B, SDL_SCANCODE_TAB};
const float timeScales[] = {1.f, .5f, .25f, .1f};
const float defaultSpeed[WolfLab::MoveCount] = {0, 1.4f, 2.5f, 8.f, 0, 2.5f, 2.5f, .3f, .6f, 0, 0, 0,
                                                0, 0, 0, 0, 1.4f, 1.4f, 3.f, 0, 0, 1.4f, 1.4f, 0, 1.4f,
                                                0, 0, 0, 8.f, 8.f, 8.f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8.f, 12.f, 7.f, 4.5f, 0};
}

const char* WolfLab::moveName(int m) {
    static const char* names[MoveCount] = {"stand", "walk", "trot", "gallop", "speed ramp 0-10-0",
        "trot circle", "stop and go", "sniff", "stalk", "alert", "shove (every 4 s)", "fall and rise (every 7 s)",
        "stand to walk", "walk to trot", "trot to gallop", "gallop to stop", "turn left 90 (walk)",
        "turn right 90 (walk)", "u-turn (trot)", "sit and stand (every 10 s)", "lie down and rise (every 14 s)",
        "limp: front left hurt", "limp: hind right hurt", "look around (target circles, 8 s)", "afraid (tail tucked)",
        "angry stance (in and out, 6 s)", "standing attack, low (every 4 s)", "standing attack, high (every 4 s)",
        "running attack, ahead (every 4 s)", "running attack, left (every 4 s)", "running attack, right (every 4 s)",
        "idle: glance aside", "idle: scent the air", "eating", "sit up on the haunches (every 10 s)",
        "hit from the left (every 4 s)", "hit from the right (every 4 s)", "dying, falls left (every 6 s)",
        "dying, falls right (every 6 s)", "hit while sitting (every 5 s)", "hit while lying (every 5 s)",
        "dying while sitting", "dying while lying", "burst start to a run (every 4 s)",
        "burst start to a sprint (every 4 s)", "turn about at a run (every 4 s, left and right)",
        "dynamic pounce (every 4 s, clip-free)", "lie down from standing and get up (every 12 s)"};
    return names[m];
}

void WolfLab::init(glm::vec3 near) {
    stage = {near.x, 0, near.z};
    float top = -1e9f;
    for (int x = -30; x <= 30; x += 3)
        for (int z = -6; z <= 6; z += 3) top = fmaxf(top, terrainHeight(stage.x + x, stage.z + z));
    stage.y = gStageY = top + 40.f;    // above the trees: a clean backdrop
    species = wolfSpecies();
    for (int i = 0; i < 3; ++i) gaits[i] = species.gaits[i];
    species.gaits = gaits.data();
    loadTuning(true);
    loadClips();
    if (const char* start = getenv("FPS_WOLF_LAB")) move = glm::clamp(atoi(start), 0, MoveCount - 1);
    if (move == 0 && !(getenv("FPS_WOLF_LAB") && getenv("FPS_WOLF_LAB")[0] == '0')) move = Trot;
    speed = defaultSpeed[move];
    if (const char* shown = getenv("FPS_WOLF_CLIP"))    // start with a clip, speeds matched
        if (clipCount) { clip = glm::clamp(atoi(shown), 0, clipCount - 1); syncSpeed = true; speed = clips[clip].speed; }
    root = stage - glm::vec3(8, 0, 0);
    heading = 0;
    restart();
    stepClip(0);
    if (getenv("FPS_WOLF_MENU")) { menuOpen = true; SDL_SetRelativeMouseMode(SDL_FALSE); }
}

void WolfLab::restart() {
    gait.reset(species, root, heading, stageGround);
    body.reset(gait, stageGround, nullptr);
    lastState = body.state;
}

void WolfLab::shift(glm::vec3 by) {
    root += by;
    actionStart += by;
    for (glm::vec3& p : gait.joints) p += by;
    for (auto& f : gait.feet) { f.pos += by; f.start += by; f.goal += by; }
    for (int i = 0; i < QuadrupedBody::N; ++i) { body.p[i] += by; body.prev[i] += by; }
}

void WolfLab::keys(Camera& cam) {
    const Uint8* state = SDL_GetKeyboardState(nullptr);
    bool hit[KeyCount];
    for (int k = 0; k < KeyCount; ++k) {
        hit[k] = state[keyCodes[k]] && !watched[k];
        watched[k] = state[keyCodes[k]];
    }
    const bool shiftHeld = state[SDL_SCANCODE_LSHIFT] || state[SDL_SCANCODE_RSHIFT];
    if (hit[MovePrev] || hit[MoveNext]) selectMove((move + (hit[MoveNext] ? 1 : MoveCount - 1)) % MoveCount);
    if (hit[Menu]) {
        menuOpen = !menuOpen;
        SDL_SetRelativeMouseMode(menuOpen ? SDL_FALSE : SDL_TRUE);    // free the cursor to click
        menuYaw = cam.yaw;
        menuPitch = cam.pitch;
    }
    if (hit[Faster]) speed = fminf(14.f, speed + (shiftHeld ? 1.f : .1f));
    if (hit[Slower]) speed = fmaxf(0.f, speed - (shiftHeld ? 1.f : .1f));
    if (hit[Pause]) paused = !paused;
    if (hit[Step]) { paused = true; stepOnce = true; }
    int scale = 0;
    while (scale < 3 && timeScales[scale] != timeScale) ++scale;
    if (hit[SlowerTime]) timeScale = timeScales[scale < 3 ? scale + 1 : 3];
    if (hit[FasterTime]) timeScale = timeScales[scale > 0 ? scale - 1 : 0];
    const float views[4][2] = {{-90.f, -8.f}, {180.f, -8.f}, {-90.f, -85.f}, {-135.f, -18.f}};
    for (int v = 0; v < 4; ++v)
        if (hit[ViewSide + v]) { view = v; cam.yaw = views[v][0]; cam.pitch = views[v][1]; }
    if (hit[ZoomOut]) distance = fminf(12.f, distance * 1.2f);
    if (hit[ZoomIn]) distance = fmaxf(1.2f, distance / 1.2f);
    if (hit[ToggleMesh]) showMesh = !showMesh;
    if (hit[ToggleBody]) showBody = !showBody;
    if (hit[TogglePose]) showPose = !showPose;
    if (hit[ToggleFeet]) showFeet = !showFeet;
    if (hit[Snapshot]) saveSnapshot();
    if (hit[Reload]) loadTuning(true);
    if (hit[NextClip] && clipCount)
        selectClip(shiftHeld ? (clip < 0 ? clipCount - 1 : clip - 1) : (clip + 1 < clipCount ? clip + 1 : -1));
    if (hit[SyncSpeed]) {
        syncSpeed = !syncSpeed;
        if (syncSpeed && clip >= 0) speed = clips[clip].speed;
    }
}

void WolfLab::update(float dt, Camera& cam) {
    if (!active) return;
    static const bool scripted = getenv("FPS_SHOT") != nullptr;    // captures ignore stray mouse motion
    if (scripted) dt = 1.f / 60.f;    // captures: frame N is N/60 s in, whatever the frame rate
    if (frame == 0 || scripted) {    // FPS_WOLF_VIEW=<yaw>,<pitch> sets the starting view
        cam.yaw = -90.f;
        cam.pitch = -8.f;
        if (const char* v = getenv("FPS_WOLF_VIEW")) sscanf(v, "%f,%f", &cam.yaw, &cam.pitch);
    }
    keys(cam);
    if (menuOpen) {
        menu();
        cam.yaw = menuYaw;    // the cursor is for the menu, not the camera
        cam.pitch = menuPitch;
    }
    tuningCheck += dt;
    if (tuningCheck > .5f) { tuningCheck = 0; loadTuning(false); }
    const float step = 1.f / 60.f;
    if (!paused) acc = fminf(acc + dt * timeScale, 4 * step);
    if (stepOnce) { acc = step; stepOnce = false; }
    while (acc >= step) { tick(step); acc -= step; }

    // Orbit the wolf: the mouse turns the view, the camera stays aimed at the body.
    glm::vec3 target = (body.p[J::Pelvis] + body.p[J::Chest]) * .5f + glm::vec3(0, .05f, 0);
    float away = distance;
    if (clip >= 0) {    // frame both wolves
        target = (target + (clipJoints[J::Pelvis] + clipJoints[J::Chest]) * .5f + glm::vec3(0, .05f, 0)) * .5f;
        away = distance * 1.3f;
    }
    cam.tpDist = 0;
    cam.lean = 0;
    cam.eye = target - cam.front() * away;
}

void WolfLab::tick(float dt) {
    ++frame;
    moveTime += dt;
    clock = fmodf(clock + dt, 600.f);
    float v = speed, yawRate = 0;
    GaitInput in;
    switch (move) {
    case Stand: case Alert: case Shove: case Fall: case Sit: case Lie: case LookAround: v = 0; break;
    case LimpFront: in.hurt[0] = .7f; break;
    case LimpHind: in.hurt[3] = .7f; break;
    case Afraid: in.fear = 1; in.crouch = .3f; break;
    case Ramp: { float t = fmodf(moveTime, 16.f) / 8.f; v = 10.f * (t < 1 ? t : 2 - t); break; }
    case Circle: yawRate = glm::degrees(v / 3.f); break;
    case StopGo: v = fmodf(moveTime, 5.f) < 2.5f ? speed : 0.f; break;
    case Sniff: in.sniff = 1; break;
    case Stalk: in.crouch = 1; break;
    default: break;
    }
    // Transitions loop between two speeds with a realistic acceleration limit;
    // turns walk or trot straight, then swing the heading through the angle.
    const float cycle = fmodf(moveTime, 6.f);
    float want = -1, turnRate = 0;
    switch (move) {
    case StandWalk: want = cycle < 2.f ? 0.f : 1.4f; break;
    case WalkTrot: want = cycle < 3.f ? 1.4f : 3.f; break;
    case TrotGallop: want = cycle < 3.f ? 3.f : 8.f; break;
    case GallopStop: want = cycle < 3.f ? 8.f : 0.f; break;
    case StartRun: case StartSprint: want = fmodf(moveTime, 4.f) < 2.5f ? speed : 0.f; break;    // run, stop, burst
    case TurnLeft: case TurnRight: turnRate = cycle > 3.f && cycle < 4.5f ? 60.f : 0.f; break;
    case UTurn: turnRate = cycle > 3.f && cycle < 5.f ? 90.f : 0.f; break;
    default: break;
    }
    if (want >= 0) v = pace + glm::clamp(want - pace, -7.f * dt, 4.f * dt);
    // Rest: settle by way of sitting, hold, then rise the same way.
    const float restCycle = fmodf(moveTime, move == Lie ? 14.f : 10.f);
    const bool down = restCycle > 1.f && restCycle < (move == Lie ? 10.f : 7.f);
    const bool shotResting = move >= HitSitting && move <= DieLying;    // these sit (or lie) and stay down
    const float lieGoal = ((move == Lie && down) || move == HitLying || move == DieLying) && sit > .97f ? 1.f : 0.f;
    if (move != LieDirect) lie += glm::clamp(lieGoal - lie, -dt / 2.17f, dt / 2.17f);    // clip durations
    upright += glm::clamp((move == SitUp && down && sit > .97f ? 1.f : 0.f) - upright, -dt, dt);
    const float sitGoal = shotResting || ((move == Sit || move == Lie || move == SitUp) && (down || lie > .02f || upright > .02f)) ? 1.f : 0.f;
    if (move != LieDirect) sit += glm::clamp(sitGoal - sit, -dt / 1.57f, dt / 1.57f);
    in.sit = sit;
    in.lie = lie;
    in.sitUp = upright;
    stepRestHit(dt, in);
    if (move == Sit || move == Lie) {    // something to watch, sweeping side to side
        const float a = 1.2f * sinf(moveTime * .9f);
        in.hasGaze = true;
        in.gaze = root + glm::vec3(3.f * cosf(a), .8f, 3.f * sinf(a));
    }
    if (turnRate > 0) yawRate = move == TurnLeft ? -turnRate : turnRate;
    if (move == Alert) { in.alert = 1; in.hasGaze = true; in.gaze = root + glm::vec3(0, .6f, 3.f); }
    if (move == LookAround) {    // a point 3 m away circling the wolf every 8 s
        const float a = moveTime * .785f;
        in.hasGaze = true;
        in.gaze = root + glm::vec3(3.f * cosf(a), .5f, 3.f * sinf(a));
    }
    const glm::vec3 right(-sinf(glm::radians(heading)), 0, cosf(glm::radians(heading)));
    const float period = move == Shove ? 4.f : 7.f;
    if ((move == Shove || move == Fall) && fmodf(moveTime, period) < dt && moveTime > 1.f) {
        body.stagger(move == Shove ? .5f : .1f);
        for (int i : {int(J::Pelvis), int(J::Chest), int(J::SpineA), int(J::SpineB)})
            body.push(i, right * (move == Shove ? 1.2f : 6.f), dt);
    }

    // A fallen wolf lies still; on rising, the gait restarts where the body is.
    if (body.state == QuadrupedBody::Rising && lastState == QuadrupedBody::Fallen) {
        root = body.centre();
        root.y = gStageY;
        heading = body.heading();
        gait.reset(species, root, heading, stageGround);
    }
    lastState = body.state;
    if (body.state == QuadrupedBody::Fallen || body.state == QuadrupedBody::Rising) v = 0;
    if (body.state != QuadrupedBody::Fallen && body.state != QuadrupedBody::Dead) {
        heading = remainderf(heading + yawRate * dt, 360.f);
        const glm::vec3 forward(cosf(glm::radians(heading)), 0, sinf(glm::radians(heading)));
        root += forward * v * dt;
        in.root = root;
        in.velocity = forward * v;
        in.heading = heading;
        in.yawRate = yawRate;
        stepAction(dt, in);
        gait.update(dt, in);
    }
    body.step(dt, gait, in.velocity);
    pace = action >= 0 ? glm::length(in.velocity) : v;    // a burst start hands its speed on
    stepClip(dt);
    if (root.x - stage.x > 12.f) shift(glm::vec3(-24.f, 0, 0));    // treadmill wrap

    const float jawGoal = jumpTime >= 0.f ? .9f : v > 4.f ? .3f : 0.f, earGoal = move == Alert ? 1.f : move == Sniff ? .4f : .3f;
    jaw += glm::clamp(jawGoal - jaw, -dt * 6.f, dt * 6.f);
    ears += glm::clamp(earGoal - ears, -dt * 4.f, dt * 4.f);
    for (size_t i = 0; i + 1 < footfall.size(); ++i) footfall[i] = footfall[i + 1];
    uint8_t bits = 0;
    for (int l = 0; l < 4; ++l) bits |= uint8_t(gait.feet[l].planted) << l;
    footfall.back() = bits;
    measure();
}

void WolfLab::selectMove(int m) {
    move = m;
    speed = defaultSpeed[move];
    if (syncSpeed && clip >= 0 && speed > 0) speed = clips[clip].speed;
    moveTime = 0;
    pace = 0;
    sit = lie = angry = upright = 0;
    restHit = -1;
    action = -1;
    jumpTime = -1.f;
    stride = {};
    shown = {};
    root = stage - glm::vec3(8, 0, 0);
    heading = 0;
    restart();
}

void WolfLab::selectClip(int c) {
    clip = c;
    clipTime = 0;
    if (syncSpeed && clip >= 0) speed = clips[clip].speed;
    stepClip(0);
}

const char* WolfLab::takeSnapshot() {
    if (!shotPending) return nullptr;
    shotPending = false;
    return shotPath;
}
