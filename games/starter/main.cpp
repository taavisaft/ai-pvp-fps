// Starter game: walk the offline world. Copy this folder to games/<name>/ to start a game.
#include <SDL.h>
#include <cstdio>
#include "renderer.h"
#include "camera.h"
#include "input.h"
#include "physics.h"
#include "map.h"
#include "perf.h"
#include "app_resources.h"

static void drawWorld(Renderer& r, const Frustum& fr, const glm::vec3& eye) {
    r.drawTerrain(fr, eye);
    r.drawVegetation(fr, eye);
}

int main() {
    if (!prepareAppResources()) return 1;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    setMap(MAP_PALDISKI);   // terrain mesh bake needs the pads before renderer init
    Renderer renderer;
    if (!renderer.init("starter", 1280, 720)) { SDL_Quit(); return 1; }
    applyQuality(renderer, qualityFromEnv());
    SDL_SetRelativeMouseMode(SDL_TRUE);
    setMap(MAP_LOBBY);

    Player player{};
    player.pos = gMapSpawnCount > 0 ? gMapSpawns[0] : glm::vec3(0.0f);
    player.pos.y = terrainHeight(player.pos.x, player.pos.z);
    Camera cam;
    FrameInput input;

    const float FIXED_DT = 1.0f / PHYS_HZ;
    float accumulator = 0.0f, gameTime = 0.0f;
    Uint64 last = SDL_GetPerformanceCounter();
    while (!input.quit) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)(now - last) / SDL_GetPerformanceFrequency();
        last = now;
        if (dt > 0.05f) dt = 0.05f;

        pollInput(input, cam);
        renderer.refreshWindowSize();
        for (accumulator += dt; accumulator >= FIXED_DT; accumulator -= FIXED_DT)
            movePlayer(player, input.state, FIXED_DT);
        cam.eye = player.pos + glm::vec3(0, EYE_HEIGHT, 0);
        renderer.setTime(gameTime += dt);

        const glm::mat4 view = cam.view(), proj = cam.proj(renderer.aspect());
        renderer.invalidateWorldOnMapChange();
        renderer.beginShadowPass(cam.eye);
        drawWorld(renderer, Frustum::fromVP(renderer.lightSpace), cam.eye);
        renderer.endShadowPass();
        renderer.drawPondReflection(view, proj, cam.eye);
        renderer.beginFrame(view, proj, cam.eye);
        renderer.drawSky(view, proj, cam.eye);
        drawWorld(renderer, Frustum::fromVP(proj * view), cam.eye);
        renderer.drawWater();
        renderer.endFrame();
    }
    renderer.shutdown();
    SDL_Quit();
    return 0;
}
