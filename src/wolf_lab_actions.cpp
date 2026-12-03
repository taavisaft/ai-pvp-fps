#include "wolf_lab.h"
#include <cmath>

// Attack moves: the angry stance eases in and out; strikes and leaps start every
// 4 s and move the root along their clip's measured travel and turn.
void WolfLab::stepAction(float dt, GaitInput& in) {
    if (move == Pounce) {
        action = -1;
        if (jumpTime < 0.f && body.state == QuadrupedBody::Standing && moveTime >= .8f && fmodf(moveTime - .8f, 3.5f) < dt)
            jumpTime = 0.f;
        if (jumpTime >= 0.f) {
            jumpTime += dt / .78f;
            if (jumpTime >= 1.f) { jumpTime = -1.f; return; }
            const float a = glm::radians(heading);
            const glm::vec3 f(cosf(a), 0, sinf(a));
            const float boost = sinf(glm::clamp((jumpTime - .18f) / .66f, 0.f, 1.f) * 3.14159265f);
            const float v = speed * (.5f + 1.15f * boost);
            root += f * (v - speed) * dt;    // extra ballistic surge over the treadmill speed
            in.root = root;
            in.velocity = f * v;
            in.jump = jumpTime;
            in.jumpHeight = .65f;
        }
        return;
    }
    using A = ActionProfile;
    const bool stance = move == Angry || move == StrikeLow || move == StrikeHigh;
    const float goal = move == Angry ? (fmodf(moveTime, 6.f) < 3.f ? 1.f : 0.f) : stance ? 1.f : 0.f;
    angry += glm::clamp(goal - angry, -dt * 2.f, dt * 2.f);
    in.angry = angry;
    const int kind = move == StrikeLow ? A::StrikeLow : move == StrikeHigh ? A::StrikeHigh : move == LeapAhead ? A::LeapAhead
                   : move == LeapLeft ? A::LeapLeft : move == LeapRight ? A::LeapRight : move == Glance ? A::Glance
                   : move == Scent ? A::Scent : move == Eat ? A::Eat : move == HitLeft ? A::HitLeft
                   : move == HitRight ? A::HitRight : move == DieLeft ? A::DieLeft : move == DieRight ? A::DieRight
                   : move == StartRun ? A::StartRun : move == StartSprint ? A::StartSprint : move == TurnAbout ? A::TurnAbout : -1;
    const bool start = kind == A::StartRun || kind == A::StartSprint;
    if (start && action < 0 && pace > .3f) return;    // bursts only from a standstill
    const bool die = kind == A::DieLeft || kind == A::DieRight;
    if (die && moveTime > 6.f) { selectMove(move); return; }    // lie dead a while, then stand up again
    if (kind < 0) { action = -1; return; }
    const A& profile = species.actions[kind];
    const bool loop = kind >= A::Glance && kind <= A::Eat;    // idles and eating repeat back to back
    if (action < 0 && body.state == QuadrupedBody::Standing && moveTime > 1.f &&
        (die ? moveTime < 1.5f : loop || fmodf(moveTime, 4.f) < dt)) {
        action = kind;
        actionTime = 0;
        actionStart = root;
        actionHeading = heading;
        // From a gallop the leap keeps its pace: stretch the clip's travel to match.
        const float clipPace = gait.actionChannel(kind, A::Forward, 1.f) / profile.duration;
        actionReach = start ? 1.f : fmaxf(1.f, pace / fmaxf(clipPace, .1f));
        mirror = kind == A::TurnAbout && fmodf(moveTime, 8.f) < 2.f;    // first turn right (as the clip), then left
    }
    if (action < 0) return;
    actionTime += dt / profile.duration;
    if (actionTime >= 1.f && die) {
        actionTime = 1.f;    // the final frame stays the pose the body holds
        if (body.state != QuadrupedBody::Dead) body.kill(.35f);    // collapsed: lies as it fell
    } else if (actionTime >= 1.f) {
        action = -1;
        return;
    }
    const float a = glm::radians(actionHeading);
    const glm::vec3 f(cosf(a), 0, sinf(a)), r(-sinf(a), 0, cosf(a));
    const glm::vec3 next = actionStart + f * (actionReach * gait.actionChannel(kind, A::Forward, actionTime))
                         + r * gait.actionChannel(kind, A::Side, actionTime, mirror);
    in.velocity = dt > 0 ? (next - root) / dt : glm::vec3(0);
    root = next;
    heading = remainderf(actionHeading + gait.actionChannel(kind, A::Turn, actionTime, mirror), 360.f);
    in.root = root;
    in.heading = heading;
    in.action = action;
    in.actionTime = actionTime;
    in.actionMirror = mirror;
}

// Shot while resting: sit (or lie) down, then every 5 s the measured flinch; or once,
// the measured death, held as it fell, then up again after a while.
void WolfLab::stepRestHit(float dt, GaitInput& in) {
    if (move == LieDirect) {    // the clips' direct stand <-> lie, no sitting stage
        const bool down = fmodf(moveTime, 12.f) > 1.f && fmodf(moveTime, 12.f) < 8.f;
        sit = lie = down ? fminf(1.f, lie + dt / 1.87f) : fmaxf(0.f, lie - dt / 2.3f);
        in.sit = sit;
        in.lie = lie;
        in.lieDirect = true;
        return;
    }
    const bool die = move == DieSitting || move == DieLying, lying = lie > .5f;
    if (move != HitSitting && move != HitLying && !die) return;
    if (restHit < 0 && body.state == QuadrupedBody::Standing && moveTime > 5.f &&
        (die ? moveTime < 5.5f : fmodf(moveTime, 5.f) < dt)) {
        restHit = die ? 1 : 0;
        restHitTime = 0;
    }
    if (restHit >= 0) {
        const float length = die ? (lying ? 1.27f : 1.63f) : (lying ? 1.f : 1.27f);
        restHitTime = fminf(1.f, restHitTime + dt / length);
        if (restHitTime >= 1.f) {
            if (die && body.state == QuadrupedBody::Standing) body.kill(.35f);
            else if (!die) restHit = -1;
        }
    }
    if (die && moveTime > 12.f) { selectMove(move); return; }
    in.sit = sit;
    in.lie = lie;
    in.restHit = restHit;
    in.restHitTime = restHitTime;
}
