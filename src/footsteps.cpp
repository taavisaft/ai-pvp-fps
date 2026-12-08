#include "footsteps.h"
#include "audio.h"

void Footsteps::update(const Player& player, const InputState& input, const glm::vec3& before) {
    bool solid;
    float support = stepSupport(player.pos, solid);
    float height = player.pos.y-support;
    bool grounded = stepGrounded(height, player.velY);
    float dx = player.pos.x-before.x, dz = player.pos.z-before.z;
    if (!advance(sqrtf(dx*dx+dz*dz), grounded, player.alive, input.crouch, input.sprint)) return;
    float gain = input.crouch ? 0.35f : input.sprint ? 0.85f : 0.65f;
    StepSurface surface = solid ? StepSurface::Solid : stepSurface(player.pos.x, player.pos.z);
    audioPlayFootstep(surface, gain);
}

void RemoteFootsteps::update(const GameState& game, int localID, const glm::vec3& listener, float dt) {
    if (dt <= 0) return;
    for (int i=0; i<MAX_PLAYERS; ++i) {
        Track& track = tracks[i];
        const Player& player = game.players[i];
        glm::vec3 offset = player.pos-listener;
        if (i==localID || !(game.usedMask & (1u<<i)) || !player.alive ||
            glm::dot(offset, offset) > POSITIONAL_STEP_RANGE*POSITIONAL_STEP_RANGE) {
            track = {};
            continue;
        }
        glm::vec3 delta = player.pos-track.previous;
        track.previous = player.pos;
        if (!track.valid) { track.valid = true; continue; }
        float moved = hypotf(delta.x, delta.z);
        if (moved < .0001f || moved > 1.0f) {
            track.steps = {};
            continue;
        }
        bool solid;
        float support = stepSupport(player.pos, solid);
        bool grounded = stepGrounded(player.pos.y-support, player.velY);
        bool sprint = !player.crouched && moved/dt > (MOVE_SPEED+SPRINT_SPEED)*.5f;
        if (!track.steps.advance(moved, grounded, true, player.crouched, sprint)) continue;
        float volume = player.crouched ? .32f : sprint ? .78f : .58f;
        StepSurface surface = solid ? StepSurface::Solid : stepSurface(player.pos.x,player.pos.z);
        audioPlayFootstepAt(surface, {player.pos.x,support+.05f,player.pos.z}, volume);
    }
}
