#include "practice_wolf.h"
#include "animal_path.h"
#include "terrain.h"
#include <cmath>
#include <cstdio>

namespace {
using J = QuadrupedGait;
float flatDistance(glm::vec3 a, glm::vec3 b) { return glm::length(glm::vec2(a.x - b.x, a.z - b.z)); }
}

// Straight at the target when the way is clear; otherwise toward the first clear
// point to either side (re-checked four times a second).
glm::vec3 PracticeWolf::route(float dt) {
    detourTime -= dt;
    if (detourTime > 0) return detour;
    detourTime = .25f;
    detour = target;
    const float distance = flatDistance(target, root);
    if (distance < 2.f || animalClearPath(root, target, .35f)) return detour;
    const float toward = atan2f(target.z - root.z, target.x - root.x), reach = fminf(6.f, distance);
    for (float off : {.5f, -.5f, 1.f, -1.f, 1.5f, -1.5f}) {
        const glm::vec3 p(root.x + cosf(toward + off) * reach, root.y, root.z + sinf(toward + off) * reach);
        if (animalClearPath(root, glm::vec3(p.x, terrainHeight(p.x, p.z), p.z), .35f)) { detour = p; break; }
    }
    return detour;
}

void PracticeWolf::release(const char* why) {
    if (bite >= 0 && log) printf("[wolf] let go: %s\n", why);
    if (bite >= 0 && prey) prey->released();
    body.limp[J::Head] = body.limp[J::Muzzle] = false;
    bite = -1;
    if (mode == Hold) mode = Idle;
}

// Hunt cycle: stalk low, chase to an intercept point, lunge, bite whatever is in
// reach, hold until the prey dies, feed, then rest before hunting again.
void PracticeWolf::hunt(float dt, PracticePrey* p) {
    prey = p;
    if (!prey || treadmill > 0) return;
    prey->threatHiding = mode == Hunt && crouch > .5f && speed < 1.5f ? crouch : 0.f;    // low and slow: hard to see
    huntCooldown -= dt;
    const Mode before = mode;
    const glm::vec3 at = prey->position();
    const float d = flatDistance(at, root);
    switch (mode) {
    case Hunt:
        timer = 1;
        if (!prey->alive()) mode = Idle;
        else if (closeIn(dt, d)) { mode = Chase; chaseTime = 0; lost = 0; }
        break;
    case Chase: {
        chaseTime += dt;
        target = at + prey->velocity() * glm::clamp(d / 12.f, 0.f, 1.2f) * leadScale;
        timer = 1;
        lost = d > 35.f ? lost + dt : 0.f;    // it is getting away: regroup and try again later
        if (!prey->alive() || chaseTime > 30.f || lost > 4.f) {
            mode = Idle;
            huntCooldown = prey->alive() ? 6.f + 8.f * random() : 30.f;
            if (log && prey->alive()) printf("[wolf] lost it\n");
        }
        else if (d < pounceAt && chaseTime > .5f) {
            mode = Lunge;
            holdTime = 0;
            // Dynamic procedural pounce toward the prey's predicted intercept.
            startJump(at + prey->velocity() * .25f);
        }
        break;
    }
    case Lunge: {
        holdTime += dt;
        target = at + prey->velocity() * .2f;
        timer = 1;
        int grip = prey->biteable(body.p[J::Muzzle], .45f);
        if (grip >= 0) {
            bite = grip;
            biteRest = glm::length(prey->body.p[grip] - body.p[J::Muzzle]);
            prey->bitten(grip);
            body.limp[J::Head] = body.limp[J::Muzzle] = true;
            mode = Hold;
            holdTime = 0;
            action = -1;    // jaws closed on it: the leap ends
            jumping = false;
        } else if (action < 0 && !jumping) {    // missed: back to the chase, a new angle and timing
            mode = Chase;
            leadScale = .6f + .8f * random();
            pounceAt = 2.4f + 1.2f * random();
        }
        break;
    }
    case Hold:
        timer = 1;
        if (bite < 0) { mode = Chase; break; }
        if (!prey->alive() && (holdTime += dt) > 2.f) {
            release("prey dead");
            mode = Feed;
            timer = 12.f;
        }
        break;
    case Feed:
        target = prey->body.p[J::Chest];
        if (timer <= dt) {    // full: lie down to rest
            mode = Rest;
            lieDown = true;
            timer = 20.f;
            huntCooldown = 25;
        }
        break;
    default:
        if (huntCooldown <= 0 && prey->alive() && d < 120.f && mode != Flee) {
            mode = Hunt;
            timer = 1;
            planHunt();
        }
        break;
    }
    if (log && mode != before) printf("[wolf] %s\n", modeName(mode));
}
