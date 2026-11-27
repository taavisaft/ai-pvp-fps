#include "practice_deer.h"
#include "map.h"
#include "tree_scatter.h"
#include <cmath>

namespace {
constexpr float FollowStart = 8.f;
constexpr float FollowStop = 6.f;
constexpr float RetreatStart = 3.5f;
constexpr float RetreatStop = 5.f;
constexpr float Footprint = .60f;

glm::vec2 xz(glm::vec3 p) { return {p.x, p.z}; }

bool clearPath(glm::vec3 from, glm::vec3 to) {
    glm::vec2 start = xz(from), delta = xz(to) - start;
    float length2 = glm::dot(delta, delta);
    if (length2 < .000001f) return true;

    if (fabsf(to.x) > gArenaHalf - Footprint || fabsf(to.z) > gArenaHalf - Footprint)
        return false;

    float length = sqrtf(length2);
    int samples = int(length / 1.5f) + 1;
    for (int i = 1; i <= samples; ++i) {
        glm::vec2 p = start + delta * (float(i) / samples);
        if (trainingPondRadius(p.x, p.y) < 1.15f &&
            terrainHeight(p.x, p.y) < TRAINING_POND_Y - .2f)
            return false;
    }

    // Sweep a footprint covering the torso and lower body against the same
    // boxes and trunk cylinders that block the player.
    from.y = terrainHeight(from.x, from.z);
    to.y = terrainHeight(to.x, to.z);
    for (int i = 0; i < gMapBoxCount; ++i) {
        const Box& box = gMapBoxes[i];
        float t;
        if (segmentAabb(from + glm::vec3(0, .6f, 0), to + glm::vec3(0, .6f, 0),
                        box.center, box.half + glm::vec3(Footprint, .47f, Footprint), t))
            return false;
    }

    glm::vec2 center = start + delta * .5f;
    float range = .5f * fmaxf(fabsf(delta.x), fabsf(delta.y));
    bool blocked = false;
    gTreeColGrid.forEachNear(center.x, center.y, range + Footprint + gTreeTrunkMaxRadius, [&](int i) {
        const TreeCol& tree = gTreeCols[i];
        glm::vec2 offset = glm::vec2(tree.x, tree.z) - start;
        float fraction = glm::clamp(glm::dot(offset, delta) / length2, 0.f, 1.f);
        glm::vec2 gap = offset - delta * fraction;
        float width = Footprint + tree.r;
        blocked |= glm::dot(gap, gap) < width * width;
    });
    return !blocked;
}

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
