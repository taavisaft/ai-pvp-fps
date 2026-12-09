// Wolf game: roam the offline world as a wolf. WASD move, mouse look, Shift sprint,
// Ctrl sneak, Space leap.
#include <SDL.h>
#include <cstdio>
#include <cstdlib>
#include "renderer.h"
#include "camera.h"
#include "input.h"
#include "map.h"
#include "perf.h"
#include "app_resources.h"
#include "tree_scatter.h"
#include "wolf_render.h"
#include "player_wolf.h"

static void drawWorld(Renderer& r, const Frustum& fr, const glm::vec3& eye, const PlayerWolf& wolf) {
    r.drawTerrain(fr, eye);
    // Everything the lobby map collides with: range boxes, stand, building, fence.
    for (int i = 0; i < gMapBoxCount; i++) {
        if (i >= gNatureFenceFirst && i < gNatureFenceFirst + gNatureFenceCount) continue;
        if (i >= gStandBoxFirst && i < gStandBoxFirst + gStandBoxCount) continue;
        if (i >= gKhrushBoxFirst && i < gKhrushBoxFirst + gKhrushBoxCount) continue;
        const Box& b = gMapBoxes[i];
        if (fr.aabbVisible(b.center, b.half)) r.drawCube(b.center, b.half * 2.0f, glm::vec3(0.5f, 0.5f, 0.48f));
    }
    r.drawMesh(r.stand, {LOBBY_STAND_X, terrainHeight(LOBBY_STAND_X, LOBBY_STAND_Z), LOBBY_STAND_Z}, MAT_WOOD);
    r.building.draw(r, fr, eye);
    r.drawNatureFence(fr);
    r.drawVegetation(fr, eye);
    wolf.draw(r);
}

// Chase camera: boom from the target back along the view, cut short by ground and trunks.
static glm::vec3 boomEye(glm::vec3 target, glm::vec3 front, float length) {
    glm::vec3 eye = target;
    for (int i = 1; i <= 12; ++i) {
        const glm::vec3 p = target - front * (length * i / 12.f);
        bool blocked = p.y < terrainHeight(p.x, p.z) + .25f;
        gTreeColGrid.forEachNear(p.x, p.z, .2f + gTreeTrunkMaxRadius, [&](int t) {
            const float dx = gTreeCols[t].x - p.x, dz = gTreeCols[t].z - p.z, r = gTreeCols[t].r + .2f;
            blocked |= dx * dx + dz * dz < r * r;
        });
        if (blocked) break;
        eye = p;
    }
    return eye;
}

// Debug: FPS_SHOT=<path.ppm> runs forward on its own, dumps frame FPS_SHOT_FRAME (240) and quits.
static void dumpFrame(const Renderer& r, const char* path) {
    int w = 0, h = 0;
    SDL_GL_GetDrawableSize(r.window, &w, &h);
    unsigned char* px = (unsigned char*)malloc((size_t)w * h * 3);
    if (!px) return;
    glReadBuffer(GL_FRONT);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    glReadBuffer(GL_BACK);
    if (FILE* f = fopen(path, "wb")) {
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--) fwrite(&px[(size_t)y * w * 3], 1, (size_t)w * 3, f);
        fclose(f);
    }
    free(px);
}

int main() {
    if (!prepareAppResources()) return 1;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    setMap(MAP_PALDISKI);   // terrain mesh bake needs the pads before renderer init
    Renderer renderer;
    if (!renderer.init("wolf", 1280, 720)) { SDL_Quit(); return 1; }
    applyQuality(renderer, qualityFromEnv());
    SDL_SetRelativeMouseMode(SDL_TRUE);
    setMap(MAP_LOBBY);
    gWolfModel.init("wolf");

    PlayerWolf wolf;
    wolf.reset(gMapSpawnCount > 0 ? gMapSpawns[0] : glm::vec3(0.0f), -90.0f);
    Camera cam;
    cam.pitch = -12.0f;
    FrameInput input;
    glm::vec3 target = wolf.focus();
    const char* shot = getenv("FPS_SHOT");
    const int shotFrame = getenv("FPS_SHOT_FRAME") ? atoi(getenv("FPS_SHOT_FRAME")) : 240;
    int frame = 0;

    const float FIXED_DT = 1.0f / PHYS_HZ;
    float accumulator = 0.0f, gameTime = 0.0f;
    Uint64 last = SDL_GetPerformanceCounter();
    while (!input.quit) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)(now - last) / SDL_GetPerformanceFrequency();
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        if (shot) dt = FIXED_DT;

        pollInput(input, cam);
        if (shot) { cam.yaw = -60.0f; cam.pitch = -12.0f; input.state.w = true; input.state.sprint = frame > 120; }
        cam.pitch = glm::clamp(cam.pitch, -70.0f, 30.0f);
        renderer.refreshWindowSize();

        const float yaw = glm::radians(cam.yaw);
        const glm::vec3 ahead(cosf(yaw), 0, sinf(yaw)), right(-sinf(yaw), 0, cosf(yaw));
        WolfControl control;
        control.wish = ahead * float(input.state.w - input.state.s) + right * float(input.state.d - input.state.a);
        control.look = cam.front();
        control.sprint = input.state.sprint;
        control.sneak = input.state.crouch;
        control.jump = input.state.jump;
        for (accumulator += dt; accumulator >= FIXED_DT; accumulator -= FIXED_DT)
            wolf.tick(FIXED_DT, control);

        target += (wolf.focus() + glm::vec3(0, .35f, 0) - target) * fminf(1.0f, dt * 12.0f);   // smooth out body bob
        cam.eye = boomEye(target, cam.front(), 3.6f);
        renderer.setTime(gameTime += dt);

        const glm::mat4 view = cam.view(), proj = cam.proj(renderer.aspect());
        renderer.invalidateWorldOnMapChange();
        renderer.beginShadowPass(cam.eye);
        drawWorld(renderer, Frustum::fromVP(renderer.lightSpace), cam.eye, wolf);
        renderer.endShadowPass();
        renderer.drawPondReflection(view, proj, cam.eye);
        renderer.beginFrame(view, proj, cam.eye);
        renderer.drawSky(view, proj, cam.eye);
        drawWorld(renderer, Frustum::fromVP(proj * view), cam.eye, wolf);
        renderer.drawWater();
        char line[64];
        snprintf(line, sizeof(line), "%s  %.1f m/s", wolf.gaitName(), wolf.pace());
        renderer.beginHUD();
        renderer.drawText(line, -0.98f, -0.94f, 0.035f, glm::vec3(0.92f, 0.94f, 0.9f), 0.9f);
        renderer.endHUD();
        renderer.endFrame();
        if (shot && ++frame == shotFrame) { dumpFrame(renderer, shot); break; }
    }
    gWolfModel.destroy();
    renderer.shutdown();
    SDL_Quit();
    return 0;
}
