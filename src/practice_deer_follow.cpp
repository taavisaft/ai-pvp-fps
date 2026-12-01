#include "practice_deer.h"
#include "animal_path.h"
#include "map.h"
#include <cmath>

namespace {
constexpr float FollowStart = 8.f;
constexpr float FollowStop = 6.f;
constexpr float RetreatStart = 3.5f;
constexpr float RetreatStop = 5.f;
constexpr float Footprint = .60f;

bool clearPath(glm::vec3 from, glm::vec3 to) { return animalClearPath(from, to, Footprint); }

glm::vec2 xz(glm::vec3 p) { return {p.x, p.z}; }

glm::vec3 horizontal(glm::vec3 p) { return {p.x, 0, p.z}; }
}

void PracticeDeer::follow(float dt, const Player& player) {
    const glm::vec3 target = player.pos;
    if (!trailCount || glm::distance(xz(target), xz(trail[trailCount % TrailSize])) >= 1.25f)
        trail[++trailCount % TrailSize] = target;

    const glm::vec3 separation = horizontal(target - root);
    const float distance = glm::length(separation);
    const bool wasFollowing = following, wasRetreating = retreating;
    following = distance > (following ? FollowStop : FollowStart);
    retreating = distance < (retreating ? RetreatStop : RetreatStart);
    if (wasFollowing != following || wasRetreating != retreating) repathIn = 0;
    if (!following && !retreating) {
        speed = 0;
        return;
    }

    const float remaining = following ? distance - FollowStop : RetreatStop - distance;
    const float yaw = glm::radians(heading);
    const glm::vec3 facing(cosf(yaw), 0, sinf(yaw));
    const glm::vec3 direction = distance > .001f ? separation / distance : -facing;

    // Favor the direct route. Where it is blocked, use the player's recent
    // footsteps to get around corners or through the practice fence opening.
    repathIn -= dt;
    if (waypointIndex && glm::distance(xz(root), xz(waypoint)) < .55f) {
        trailProgress = waypointIndex;
        repathIn = 0;
    }
    if (repathIn <= 0) {
        repathIn = .24f;
        waypointIndex = 0;
        waypoint = root + (following ? direction : -direction) * fminf(remaining, 13.f);
        if (!clearPath(root, waypoint)) {
            waypoint = root;
            const unsigned oldest = trailCount > TrailSize ? trailCount - TrailSize : 0;
            for (unsigned n = trailCount; following && n > oldest && n > trailProgress; --n) {
                const auto& point = trail[n % TrailSize];
                float reach = glm::distance(xz(root), xz(point));
                if (reach < .65f || reach > 15.f || !clearPath(root, point)) continue;
                waypoint = point;
                waypointIndex = n;
                break;
            }
        }
    }

    glm::vec3 toWaypoint = horizontal(waypoint - root);
    const float reach = glm::length(toWaypoint);
    if (reach < .035f) {
        speed = 0;
        return;
    }
    glm::vec3 wish = toWaypoint / reach;
    float targetHeading = glm::degrees(atan2f(wish.z, wish.x));
    float turn = remainderf(targetHeading - heading, 360.f);
    heading += glm::clamp(turn, -300.f * dt, 300.f * dt);
    heading = remainderf(heading, 360.f);

    const float topSpeed = following ? 8.f : 1.8f;
    float desired = fminf(topSpeed, remaining * 1.55f + .35f);
    desired *= lobbySmooth(.45f, .95f, glm::dot(wish, facing));
    speed += glm::clamp(desired - speed, -14.f * dt, 9.f * dt);

    // Travel towards the chosen point with a per-step clearance check. Facing
    // turns with a rate limit even when the deer has to wait at a tight corner.
    glm::vec3 next = root + wish * fminf(reach, fminf(remaining, speed * dt));
    if (clearPath(root, next)) root = next;
    else {
        speed = 0;
        repathIn = 0;
    }
}
