#include "wolf_lab.h"
#include "renderer.h"
#include <SDL.h>
#include <cstdio>

namespace {
constexpr float RowHeight = .036f, TextHeight = .024f;
constexpr float MoveX = -.16f, MoveWidth = .27f, ClipX = .13f, ClipWidth = .285f, Top = .86f;
constexpr int ClipRows = 25;
}

// Left column: every movement. Then three columns of clips, starting with "no clip".
int WolfLab::menuItems(Item* out) const {
    int n = 0;
    for (int m = 0; m < MoveCount; ++m) out[n++] = {MoveX, Top - m * RowHeight, MoveWidth, m, -2};
    for (int c = -1; c < clipCount; ++c) {
        const int slot = c + 1;
        out[n++] = {ClipX + (slot / ClipRows) * ClipWidth, Top - (slot % ClipRows) * RowHeight, ClipWidth, -1, c};
    }
    return n;
}

void WolfLab::menu() {
    int px = 0, py = 0, w = 0, h = 0;
    const Uint32 buttons = SDL_GetMouseState(&px, &py);
    SDL_Window* window = SDL_GetMouseFocus();
    if (!window) { hover = -1; return; }
    SDL_GetWindowSize(window, &w, &h);
    if (w <= 0 || h <= 0) return;
    const float x = 2.f * px / w - 1.f, y = 1.f - 2.f * py / h;
    Item items[MoveCount + MaxClips + 1];
    const int n = menuItems(items);
    hover = -1;
    for (int i = 0; i < n; ++i)
        if (x >= items[i].x && x < items[i].x + items[i].w && y >= items[i].y - .008f && y < items[i].y - .008f + RowHeight)
            hover = i;
    const bool down = buttons & SDL_BUTTON(SDL_BUTTON_LEFT);
    if (down && !mouseWas && hover >= 0) {    // choose, then close like a dropdown
        if (items[hover].move >= 0) selectMove(items[hover].move);
        else selectClip(items[hover].clip);
        menuOpen = false;
        SDL_SetRelativeMouseMode(SDL_TRUE);
    }
    mouseWas = down;
}

void WolfLab::drawMenu(Renderer& r) const {
    if (!menuOpen) return;
    r.drawRect({.41f, .02f}, {1.18f, 1.9f}, {.03f, .04f, .04f}, .82f);
    r.drawText("MOVEMENTS", MoveX, Top + .05f, .028f, {1.f, .9f, .6f}, 1.f);
    r.drawText("REFERENCE CLIPS (shown beside our wolf)", ClipX, Top + .05f, .028f, {.95f, .6f, .9f}, 1.f);
    Item items[MoveCount + MaxClips + 1];
    const int n = menuItems(items);
    for (int i = 0; i < n; ++i) {
        const Item& it = items[i];
        const bool chosen = it.move >= 0 ? it.move == move : it.clip == clip;
        if (i == hover) r.drawRect({it.x + it.w * .5f - .005f, it.y + .007f}, {it.w - .01f, RowHeight - .004f}, {.25f, .35f, .45f}, .9f);
        else if (chosen) r.drawRect({it.x + it.w * .5f - .005f, it.y + .007f}, {it.w - .01f, RowHeight - .004f}, {.35f, .25f, .1f}, .8f);
        char name[40];
        if (it.move >= 0) snprintf(name, sizeof(name), "%s", moveName(it.move));
        else if (it.clip < 0) snprintf(name, sizeof(name), "(no clip)");
        else {
            int k = 0;
            for (; k < 26 && clips[it.clip].name[k]; ++k)    // the HUD font has no '_'
                name[k] = clips[it.clip].name[k] == '_' ? ' ' : clips[it.clip].name[k];
            name[k] = 0;
        }
        r.drawText(name, it.x + .005f, it.y, TextHeight, chosen ? glm::vec3(1.f, .85f, .4f) : glm::vec3(.9f, .92f, .9f), 1.f);
    }
    r.drawText("Click to choose (closes the menu).  Tab opens and closes.  B matches speed and phase to the clip.", MoveX, -.93f, .024f,
               {.75f, .8f, .78f}, 1.f);
}
