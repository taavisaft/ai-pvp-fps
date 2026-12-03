#include "practice_wolf.h"
#include "animal_path.h"
#include "terrain.h"
#include <cmath>
#include <cstdio>

// Hunt tactics: how the wolf closes on the deer before the chase, chosen per hunt
// from the situation and chance, and re-chosen when a plan fails.
//   Stalk:  creep in low from behind the deer, using trees as cover; freeze while it looks up.
//   Flank:  trot wide round one side, then creep or burst in from there.
//   Ambush: get ahead of a grazing deer's path, lie low, burst out when it comes close.
//   Rush:   charge straight in.
namespace {
constexpr float Footprint = .35f;
glm::vec3 onGround(glm::vec3 p) { return {p.x, terrainHeight(p.x, p.z), p.z}; }
float flatDistance(glm::vec3 a, glm::vec3 b) { return glm::length(glm::vec2(a.x - b.x, a.z - b.z)); }
const char* names[] = {"stalk", "flank", "ambush", "rush"};
}

void PracticeWolf::planHunt() {
    const float d = flatDistance(prey->position(), root);
    const float roll = random();
    if (prey->fleeing() || prey->wary()) tactic = roll < .6f ? Rushing : Flanking;    // seen already: go hard or go round
    else if (d < 15.f) tactic = roll < .55f ? Sneaking : roll < .8f ? Rushing : Flanking;
    else tactic = roll < .4f ? Sneaking : roll < .65f ? Flanking : roll < .85f ? Ambushing : Rushing;
    tacticTime = 0;
    waypointTime = 0;
    flankSide = random() < .5f ? -1.f : 1.f;
    leadScale = .6f + .8f * random();       // how far ahead of the deer the chase aims
    pounceAt = 2.4f + 1.2f * random();      // and how close it gets before it springs
    burstAt = 6.f + 5.f * random();         // a stalk breaks into the chase from here
    if (log) printf("[wolf] hunt: %s\n", names[tactic]);
}

// A stalking spot near the deer: behind it, hidden from it by trees, reachable from here.
glm::vec3 PracticeWolf::coverSpot(float radius) {
    const glm::vec3 at = prey->position(), v = prey->velocity();
    const float h = glm::length(glm::vec2(v.x, v.z)) > .1f ? atan2f(v.z, v.x) : atan2f(root.z - at.z, root.x - at.x) + 3.1416f;
    glm::vec3 best = at;
    float score = -1e9f;
    for (int k = 0; k < 12; ++k) {
        const float a = h + k * .5236f;
        const glm::vec3 p = onGround(at + glm::vec3(cosf(a), 0, sinf(a)) * radius);
        if (!animalClearPath(root, p, Footprint) && flatDistance(p, root) > 2.f) continue;
        const float behind = -.5f * cosf(a - h);                            // straight behind the deer
        const float hidden = animalClearPath(p, at, .15f) ? 0.f : 1.5f;      // a trunk between us
        const float near = -.12f * flatDistance(p, root);
        const float s = behind + hidden + near + .3f * random();
        if (s > score) { score = s; best = p; }
    }
    return best;
}

// Sets the hunt's target and pace; returns true when it is time to chase.
bool PracticeWolf::closeIn(float dt, float d) {
    tacticTime += dt;
    waypointTime -= dt;
    const glm::vec3 at = prey->position();
    if (prey->fleeing()) return true;                         // spotted: run it down
    switch (tactic) {
    case Rushing:
        target = at;
        huntPace = 4.f;
        return d < 20.f;
    case Flanking: {
        // Out wide to one side of the line to the deer, then in.
        const glm::vec3 line = glm::normalize(glm::vec3(at.x - root.x, 0, at.z - root.z) + glm::vec3(1e-4f, 0, 0));
        const glm::vec3 side(-line.z * flankSide, 0, line.x * flankSide);
        if (waypointTime <= 0) { waypoint = onGround(at + side * 12.f - line * 4.f); waypointTime = 2.f; }
        target = waypoint;
        huntPace = 2.7f;
        if (flatDistance(waypoint, root) < 4.f || d < 13.f || tacticTime > 25.f) { tactic = Sneaking; tacticTime = 0; }
        return false;
    }
    case Ambushing:
        // Ahead of where the deer is grazing toward: get there low, then wait still.
        if (waypointTime <= 0 && flatDistance(waypoint, root) > 1.5f) {
            const glm::vec3 v = prey->velocity();
            const glm::vec3 ahead = glm::length(glm::vec2(v.x, v.z)) > .05f ? glm::normalize(glm::vec3(v.x, 0, v.z)) : glm::normalize(glm::vec3(root.x - at.x, 0, root.z - at.z) + glm::vec3(1e-4f, 0, 0));
            waypoint = onGround(at + ahead * 9.f);
            waypointTime = 4.f;
        }
        target = waypoint;
        huntPace = flatDistance(waypoint, root) > 1.f ? .9f : 0.f;
        if (d < 7.f) return true;                                         // it walked into reach
        if (tacticTime > 30.f) { tactic = Sneaking; tacticTime = 0; }        // it is not coming: go to it
        return false;
    default:    // Sneaking
        if (d > 30.f) {    // still far out of its senses: trot straight in, the creep starts near
            target = at;
            huntPace = 2.7f;
            tacticTime = frozen = 0;
            return false;
        }
        if (waypointTime <= 0) { waypoint = coverSpot(glm::clamp(d - 6.f, burstAt, 20.f)); waypointTime = 2.5f; }
        target = flatDistance(waypoint, root) > 1.5f ? waypoint : at;
        huntPace = prey->wary() ? 0.f : .9f;                              // freeze while it looks up
        frozen = prey->wary() ? frozen + dt : 0.f;
        if (frozen > 5.f || tacticTime > 40.f) {                          // it keeps watching: charge instead
            tactic = Rushing;
            tacticTime = frozen = 0;
            if (log) printf("[wolf] hunt: rush (stalk broke down)\n");
        }
        return d < burstAt;
    }
}
