// Wolf game: roam the offline world as a wolf. WASD move, mouse look, Shift sprint,
// Ctrl sneak, Space leap. ESC settings, M map, K weather, T teleport, J HUD, I engine info, F wireframe.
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
#include "offline_teleport.h"
#include "wolf_render.h"
#include "player_wolf.h"
#include "hud.h"
#include "settings_menu.h"
#include "audio.h"
#include "wolf_music.h"

static void drawWorld(Renderer& r, const Frustum& fr, const glm::vec3& eye, const PlayerWolf& wolf) {
    r.drawTerrain(fr, eye);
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
    setMap(MAP_WOLF);
    Renderer renderer;
    if (!renderer.init("wolf", 1280, 720)) { SDL_Quit(); return 1; }
    applyQuality(renderer, qualityFromEnv());
    renderer.setAtmosphere(Renderer::ATMO_GOLDEN);
    SDL_SetRelativeMouseMode(SDL_TRUE);
    gWolfModel.init("wolf");

    Audio audio;
    audio.init();
    WolfMusic music;
    music.init();

    PlayerWolf wolf;
    wolf.reset(gMapSpawnCount > 0 ? gMapSpawns[0] : glm::vec3(0.0f), -105.0f);
    Camera cam;
    cam.yaw = -105.0f;
    cam.pitch = -8.0f;
    FrameInput input;
    SettingsMenu settings;
    settings.load(cam);
    HudState hud;
    bool fullMap = getenv("FPS_FULLMAP") != nullptr, showHud = getenv("FPS_NOHUD") == nullptr;
    glm::vec3 target = wolf.focus();
    const char* shot = getenv("FPS_SHOT");
    const int shotFrame = getenv("FPS_SHOT_FRAME") ? atoi(getenv("FPS_SHOT_FRAME")) : 240;
    // Debug: FPS_POS="x,z,above" with FPS_YAW/FPS_PITCH pins a free camera for FPS_SHOT.
    float shotX = 0, shotZ = 0, shotUp = 2;
    const bool shotCam = shot && getenv("FPS_POS") && sscanf(getenv("FPS_POS"), "%f,%f,%f", &shotX, &shotZ, &shotUp) >= 2;
    const float shotYaw = getenv("FPS_YAW") ? (float)atof(getenv("FPS_YAW")) : -60.0f;
    const float shotPitch = getenv("FPS_PITCH") ? (float)atof(getenv("FPS_PITCH")) : -12.0f;
    int frame = 0;

    const float FIXED_DT = 1.0f / PHYS_HZ;
    float accumulator = 0.0f, gameTime = 0.0f;
    uint32_t teleportRandom = uint32_t(SDL_GetPerformanceCounter()) | 1u;
    Uint64 last = SDL_GetPerformanceCounter();
    while (!input.quit) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)(now - last) / SDL_GetPerformanceFrequency();
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        if (shot) dt = FIXED_DT;
        hud.frameMs = hud.frameMs <= 0.0f ? dt * 1000.0f : hud.frameMs + (dt * 1000.0f - hud.frameMs) * 0.1f;
        hud.fps = 1000.0f / hud.frameMs;
        hud.processUsage.update(dt);

        pollInput(input, cam, nullptr, &settings);
        if (settings.open) { bool quit = input.quit; input = FrameInput{}; input.quit = quit; }
        if (input.fullscreenToggle) renderer.toggleFullscreen();
        if (input.wireframeToggle) renderer.toggleWireframe();
        if (input.mapToggle) fullMap = !fullMap;
        if (input.hudToggle) showHud = !showHud;
        if (input.engineInfoToggle) hud.engineInfo = !hud.engineInfo;
        if (input.atmoToggle) renderer.setAtmosphere(renderer.atmoPreset + 1);
        if (input.teleportRequested) {
            glm::vec3 dest;
            if (findOfflineTeleportSpot(wolf.focus(), teleportRandom, dest)) {
                wolf.reset(dest, cam.yaw);
                target = wolf.focus() + glm::vec3(0, .35f, 0);
                printf("[teleport] x=%.1f z=%.1f elevation=%.1f\n", dest.x, dest.z, dest.y);
            }
        }
        if (shot) { cam.yaw = shotYaw; cam.pitch = shotPitch; input.state.w = !shotCam; input.state.sprint = frame > 120; }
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
        if (shotCam) cam.eye = glm::vec3(shotX, terrainHeight(shotX, shotZ) + shotUp, shotZ);
        audioSetListener(cam.eye, cam.front(), glm::vec3(0, 1, 0));
        music.update(wolf.pace());
        renderer.setTime(gameTime += dt);

        const glm::mat4 view = cam.view(), proj = cam.proj(renderer.aspect(), 16000.0f);
        renderer.invalidateWorldOnMapChange();
        renderer.beginShadowPass(cam.eye);
        drawWorld(renderer, Frustum::fromVP(renderer.lightSpace), cam.eye, wolf);
        renderer.endShadowPass();
        renderer.drawWaterReflection(view, proj, cam.eye);
        renderer.beginFrame(view, proj, cam.eye);
        renderer.drawSky(view, proj, cam.eye);
        drawWorld(renderer, Frustum::fromVP(proj * view), cam.eye, wolf);
        renderer.drawWater();
        char line[96];
        snprintf(line, sizeof(line), "%s  %.1f m/s   alt %.0f m", wolf.gaitName(), wolf.pace(), wolf.focus().y);
        if (hud.engineInfo && !settings.open) drawEngineInfo(renderer, hud, true);
        else if (showHud) {
            drawExploreHUD(renderer, wolf.focus(), cam.yaw, hud, fullMap);
            renderer.beginHUD();
            renderer.drawText(line, -0.98f, -0.94f, 0.035f, glm::vec3(0.92f, 0.94f, 0.9f), 0.9f);
            renderer.endHUD();
        }
        settings.draw(renderer, cam);
        renderer.endFrame();
        if (shot && ++frame == shotFrame) { dumpFrame(renderer, shot); break; }
    }
    audio.shutdown();
    gWolfModel.destroy();
    renderer.shutdown();
    SDL_Quit();
    return 0;
}
