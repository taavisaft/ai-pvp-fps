#include "practice_wolf.h"
#include <cmath>
#include <cstdio>

namespace {
using J = QuadrupedGait;
float approach(float v, float to, float rate) { return v + glm::clamp(to - v, -rate, rate); }
}

const char* PracticeWolf::modeName(Mode m) {
    static const char* names[ModeCount] = {"idle", "sniff", "walk", "trot", "run", "stalk", "watch", "flee",
                                           "hunt", "chase", "lunge", "hold", "feed", "rest", "threat"};
    return names[m];
}

float PracticeWolf::random() {
    seed = seed * 1664525u + 1013904223u;
    return float(seed >> 8) / 16777216.f;
}

// Rest settles by way of sitting; any other mode first stands up (quickly when
// fleeing or hunting). Hurt legs heal over about two minutes and slow the wolf.
void PracticeWolf::settle(float dt, float& desired) {
    if (restHit >= 0) {    // the measured flinch or fall from the rest pose; nothing else moves
        const float length = restHit == 1 ? (lie > .5f ? 1.27f : 1.63f) : (lie > .5f ? 1.f : 1.27f);
        restHitTime = fminf(1.f, restHitTime + dt / length);
        desired = 0;
        if (restHitTime >= 1.f) {
            if (restHit == 1) body.kill(.35f);    // lies as it fell
            else restHit = -1;
        }
        return;
    }
    const bool resting = mode == Rest;
    const float up = mode == Flee || (mode >= Hunt && mode <= Feed) ? 2.5f : 1.f;
    const float lieGoal = resting && lieDown ? 1.f : 0.f;
    // Direct stand <-> lie folds smoothly without sitting upright first unless perched.
    lie = lieGoal > lie ? fminf(lieGoal, lie + dt / 2.0f) : fmaxf(lieGoal, lie - dt * up / 2.0f);
    const float upGoal = resting && perch && sit > .97f ? 1.f : 0.f;
    upright = upGoal > upright ? fminf(1.f, upright + dt) : fmaxf(0.f, upright - dt * up);
    const float sitGoal = resting || lie > .02f || upright > .02f ? 1.f : 0.f;
    sit = sitGoal > sit ? fminf(sitGoal, sit + dt / 1.8f) : fmaxf(sitGoal, sit - dt * up / 1.8f);
    if (lieDown) {    // the clips' direct stand <-> lie: down in 1.87 s, up in 2.3 s, sit and lie together
        sit = lie = lieGoal > lie ? fminf(1.f, lie + dt / 1.87f) : fmaxf(0.f, lie - dt * up / 2.3f);
        upright = 0;
    }
    if (resting || sit > .05f) desired = 0;
    float worst = 0;
    for (float& h : hurt) { h = fmaxf(0.f, h - dt / 120.f); worst = fmaxf(worst, h); }
    desired *= 1.f - .45f * worst;
    // Fear tucks the tail and lowers the head: in flight, and while a wound hurts.
    fear = approach(fear, fmaxf(mode == Flee ? 1.f : 0.f, .8f * worst), dt * 2.f);
}

// Head, neck and torso hits kill; three leg or tail wounds kill. Every hit
// shoves the struck bone and knocks the motor strength down.
void PracticeWolf::hit(int bone, glm::vec3 direction) {
    if (body.state == QuadrupedBody::Dead) return;
    const QuadrupedBody::Link& link = body.links[bone];
    const bool lethal = QuadrupedBody::vital(bone) || ++wounds >= 3;
    const bool head = bone == 2 || bone == 3 || bone == 24 || bone == 25;    // neck and skull: drops at once
    const bool dying = action == ActionProfile::DieLeft || action == ActionProfile::DieRight || restHit == 1;
    const float shove = lethal ? 4.f : 2.5f;
    for (int i : {link.a, link.b}) body.push(i, direction * shove, 1.f / 60.f);
    // Struck from the left (the shot travels rightward) or the right: the measured
    // flinch, or the collapse that ends in the ragdoll.
    const float yaw = glm::radians(heading);
    const bool fromLeft = glm::dot(direction, glm::vec3(-sinf(yaw), 0, cosf(yaw))) > 0;
    const bool standing = body.state == QuadrupedBody::Standing && sit < .01f;
    const bool resting = body.state == QuadrupedBody::Standing && sit >= .01f;
    if (lethal && resting && !head && !dying) { restHit = 1; restHitTime = 0; }    // dies where it rests
    else if (lethal && (head || dying || !standing)) body.kill();
    else if (lethal) startAction(fromLeft ? ActionProfile::DieLeft : ActionProfile::DieRight);
    else {
        if (standing) startAction(fromLeft ? ActionProfile::HitLeft : ActionProfile::HitRight);
        if (resting && restHit < 0) { restHit = 0; restHitTime = 0; }    // flinches, then gets up and runs
        const int j = link.b;    // a leg bone: that leg limps
        if (j >= J::FrontLeft && j < J::Tail) {
            float& h = hurt[(j - J::FrontLeft) / 4];
            h = fminf(1.f, h + .7f);
        }
        body.stagger(.15f);
        mode = Flee;
        timer = 0;
    }
    if (log) printf("[wolf] hit bone %d -> %s\n", bone, lethal ? "dead" : "wounded");
}

PracticeBulletTarget PracticeWolf::bulletTarget() {
    return {this,
        [](const void* context, const glm::vec3& a, const glm::vec3& b, float& best) {
            return static_cast<const PracticeWolf*>(context)->body.sweep(a, b, best);
        },
        [](void* context, int bone, const glm::vec3& direction) {
            static_cast<PracticeWolf*>(context)->hit(bone, glm::normalize(direction));
        }};
}

// Jaw: wide on the lunge, gripping in the hold, chewing while feeding, panting
// at speed. Ears: pricked while hunting or watching, laid back in flight or down.
void PracticeWolf::express(float dt) {
    clock = fmodf(clock + dt, 600.f);
    const bool down = body.state != QuadrupedBody::Standing;
    float jawGoal = mode == Lunge || jumping || striking ? 1.f : mode == Hold ? .3f
                  : mode == Feed ? .35f + .25f * sinf(clock * 9.f) : speed > 4.f ? .3f : 0.f;
    if (action >= 0 && action < ActionProfile::Glance) jawGoal = .9f;    // strikes and leaps: jaws wide
    else if (mode == Threat) jawGoal = .15f;    // snarl
    float earGoal = mode == Flee || down ? -1.f : mode == Hold ? .1f
                  : mode == Hunt || mode == Chase || mode == Lunge || mode == Watch || mode == Stalk || mode == Threat ? 1.f : .4f;
    if (body.state == QuadrupedBody::Dead) jawGoal = .2f;
    earGoal = glm::mix(earGoal, -1.f, fear);    // laid back when afraid
    jaw = approach(jaw, jawGoal, dt * 6.f);
    ears = approach(ears, earGoal, dt * 4.f);
}
