#include "hud.h"
#include "map.h"
#include "perf.h"
#include <SDL.h>
#include <algorithm>
#include <cstdio>

namespace {
struct EngineSpecs {
    const char* platform = SDL_GetPlatform();
    int cpuThreads = SDL_GetCPUCount();
    int ramMiB = SDL_GetSystemRAM();
    SDL_version sdl{};
    char gpu[96]{};
    char driver[96]{};

    EngineSpecs() {
        SDL_GetVersion(&sdl);
        readGL(gpu, sizeof(gpu), GL_RENDERER);
        readGL(driver, sizeof(driver), GL_VERSION);
    }

private:
    static void readGL(char* out, size_t size, GLenum field) {
        const auto* value = reinterpret_cast<const char*>(glGetString(field));
        snprintf(out, size, "%s", value ? value : "UNAVAILABLE");
    }
};
}

void drawEngineInfo(Renderer& r, const HudState& hud, bool online) {
    static const EngineSpecs specs;
    const bool narrow = r.aspect() < 1.35f;
    const float top = narrow ? .91f : .76f;
    const float bottom = -top;
    const float left = -.80f, right = .80f;
    const float column = narrow ? right - left : .76f;
    const float spacing = narrow ? .052f : .076f;
    const glm::vec3 text(.91f, .94f, .95f), muted(.58f, .66f, .70f), accent(.76f, .91f, .69f);
    r.beginHUD();
    r.drawRect({0, 0}, {2, 2}, {0, 0, 0}, .40f);
    r.drawRect({0, 0}, {1.76f, top - bottom}, {.046f, .060f, .071f}, .97f);
    r.drawRect({0, top-.013f}, {1.76f, .006f}, accent, .9f);
    r.drawText("ENGINE INFO", left, top-.15f, .077f, text, 1);
    const char* close = "I  CLOSE";
    r.drawText(close, right-r.textWidth(close, .036f), top-.145f, .036f, muted, 1);

    char line[128];
    snprintf(line, sizeof(line), "%s   %s   %.2G X %.2G KM", online ? "ONLINE" : "OFFLINE",
             gMapId == MAP_LOBBY ? "TRAINING LOBBY" : (gMapId == MAP_WOLF ? "WOLF WILDERNESS" : "PALDISKI"),
             gArenaHalf*.002, gArenaHalf*.002);
    r.drawText(line, left, top-.25f, .036f, muted, 1);
    r.drawRect({0, top-.29f}, {right-left, .003f}, muted, .5f);

    float x = left, y = 0;
    auto section = [&](int index, const char* label) {
        x = narrow || index % 2 == 0 ? left : .04f;
        y = top - .38f - (narrow ? index*.346f : (index/2)*.60f);
        r.drawText(label, x, y, .048f, accent, 1);
        y -= narrow ? .065f : .088f;
    };
    auto row = [&](const char* value) {
        const float height = narrow ? .032f : .043f;
        const float width = r.textWidth(value, height);
        r.drawText(value, x, y, width > column ? height * column / width : height, text, 1);
        y -= spacing;
    };

    section(0, "SYSTEM");
    snprintf(line, sizeof(line), "%s   %d LOGICAL CPU THREADS", specs.platform, specs.cpuThreads);
    row(line);
    snprintf(line, sizeof(line), "GPU  %s", specs.gpu);
    row(line);
    if (specs.ramMiB > 0) snprintf(line, sizeof(line), "SYSTEM RAM  %.1f GIB", specs.ramMiB / 1024.0);
    else snprintf(line, sizeof(line), "SYSTEM RAM  UNAVAILABLE");
    row(line);
    snprintf(line, sizeof(line), "DRAWABLE  %d X %d", r.fbW, r.fbH);
    row(line);
    snprintf(line, sizeof(line), "GL DRIVER  %s", specs.driver);
    row(line);

    section(1, "LIVE PERFORMANCE");
    snprintf(line, sizeof(line), "%.0f FPS   %.2f MS / FRAME", hud.fps, hud.frameMs);
    row(line);
    snprintf(line, sizeof(line), "CPU RENDER SUBMIT / WAIT  %.2f MS", hud.renderCpuMs);
    row(line);
    if (hud.processUsage.cpuPercent >= 0)
        snprintf(line, sizeof(line), "GAME CPU  %.1f%%  (100%% = 1 THREAD)", hud.processUsage.cpuPercent);
    else snprintf(line, sizeof(line), "GAME CPU  UNAVAILABLE");
    row(line);
    if (hud.processUsage.residentMiB >= 0)
        snprintf(line, sizeof(line), "GAME RAM  %.0f MIB RESIDENT", hud.processUsage.residentMiB);
    else snprintf(line, sizeof(line), "GAME RAM  UNAVAILABLE");
    row(line);
    snprintf(line, sizeof(line), "%s QUALITY   %d PX SHADOW MAP", gQuality.name, gQuality.shadowSize);
    row(line);

    section(2, "RENDERING");
    row("ACTIVE BACKEND  OPENGL   GLSL 330 SHADERS");
    row("CPU SELECTS VISIBLE TREES AND DETAIL");
    row("GPU DRAWS INSTANCED FOLIAGE AND SHADOWS");
    snprintf(line, sizeof(line), "MAIN VIEW TREES  %d NEAR / %d LOW / %d IMPOSTOR",
             gVegStats.treesL0, gVegStats.treesL1, gVegStats.treesImp);
    row(line);
    snprintf(line, sizeof(line), "CHUNKED TERRAIN   CANOPY BAKE  %s", r.veg.landscapeMetal ? "METAL" : "CPU");
    row(line);

    section(3, "SIMULATION AND PLATFORM");
    row("C++17   GLM FOR VECTOR AND MATRIX MATH");
    snprintf(line, sizeof(line), "SDL %u.%u.%u   WINDOW, INPUT, SPATIAL AUDIO",
             unsigned(specs.sdl.major), unsigned(specs.sdl.minor), unsigned(specs.sdl.patch));
    row(line);
    snprintf(line, sizeof(line), "CPU PHYSICS  %d HZ   SHARED WORLD", PHYS_HZ);
    row(line);
    snprintf(line, sizeof(line), "RAW UDP   %d HZ SERVER SNAPSHOTS", NET_HZ);
    row(line);
    row("DEDICATED SERVER   HEADLESS, AUTHORITATIVE");
    r.endHUD();
}
