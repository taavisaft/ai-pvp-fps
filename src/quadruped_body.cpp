#include "quadruped_gait.h"
#include <cmath>

namespace {
constexpr float Pi = 3.14159265f;

float smooth(float a, float b, float v) {
    float t = fminf(1.f, fmaxf(0.f, (v - a) / (b - a)));
    return t * t * (3.f - 2.f * t);
}

glm::vec3 turn(glm::vec3 v, float a) {
    return {v.x * cosf(a) - v.z * sinf(a), v.y, v.z * cosf(a) + v.x * sinf(a)};
}

void spring(float& value, float& velocity, float target, float dt, float k, float zeta) {
    if (dt <= 0) { value = target; velocity = 0; return; }
    velocity += (k * (target - value) - 2.f * zeta * sqrtf(k) * velocity) * dt;
    value += velocity * dt;
}
}

// Chest and pelvis ride separate spring-dampers loaded by their stance legs:
// bob, landing absorption, brake/accel pitch, lean and spine bend in turns.
void QuadrupedGait::stepBody(float dt, const GaitInput& in, glm::vec3 forward, glm::vec3 right,
                             float speed) {
    const QuadrupedSpecies& s = *species;
    const glm::vec3 up(0, 1, 0);
    glm::vec3 n[4];
    for (int i = 0; i < 4; ++i) n[i] = neutral(i, in.root, forward, right);
    const float frontG = .5f * (n[0].y + n[1].y), hindG = .5f * (n[2].y + n[3].y);
    const float sideRise = .5f * (n[1].y + n[3].y - n[0].y - n[2].y);

    float load[4] = {};
    for (int i = 0; i < 4; ++i) {
        float phase = legPhase(stride, offsets[i]);
        if (frequency > 0 && phase < legDuty(i)) load[i] = sinf(phase / legDuty(i) * Pi);
    }
    // Built-in gallop bounce and spine flex, faded out where measured trunk motion
    // (which already contains them) drives the body.
    const float gallop = smooth(2.5f, 6.f, fr) * (1.f - profileShare());
    const float squash = legLength * (.05f + .05f * gallop) * (.3f + .7f * fminf(fr / 3.f, 1.f)) * smooth(0.f, .5f, speed);
    const float accel = dt > 0 ? glm::clamp((speed - lastSpeed) / dt, -10.f, 10.f) : 0.f;
    lastSpeed = speed;
    // Crouch (sneak clip): the front sinks far more than the hips.
    const float low = 1.f - .22f * in.crouch - drop, lowHind = 1.f - .08f * in.crouch - drop;
    breathClock = fmodf(breathClock + dt, 600.f);    // standing: chest rises 3 cm and breathes
    const float breath = .004f * sinf(breathClock * 2.f * Pi * .45f);
    // Limp: that end of the body rises off a hurt leg while it bears weight (head nod, hip hike).
    const float nod[2] = {hurt[0] * load[0] + hurt[1] * load[1], hurt[2] * load[2] + hurt[3] * load[3]};
    // Speeding up: chest dips into the push (nose down). Braking: haunches drop and the
    // chest rises (sits back). Shapes from the wolf's start and 180-turn clips.
    const float push = fmaxf(accel, 0.f), brake = fmaxf(-accel, 0.f);
    const float sprintAir = smooth(15.f, 32.f, fr);    // aerial sprint carries trunk higher
    spring(chestY, chestVel, frontG + s.frontHeight * low - squash * (load[0] + load[1])
           - .012f * push + .006f * brake + .05f * nod[0] + (.03f + breath) * still + .025f * sprintAir, dt, 160.f, .55f);
    spring(pelvisY, pelvisVel, hindG + s.hindHeight * lowHind - squash * (load[2] + load[3])
           - .004f * push - .007f * brake + .04f * nod[1] + .055f * sprintAir, dt, 160.f, .55f);

    const float yawRate = glm::radians(in.yawRate);
    const float follow = dt > 0 ? fminf(1.f, dt * 6.f) : 1.f;
    // Turns: lean grows with turn rate (faster speeds bank further); spine bends
    // gently into slow turns and straightens at speed, with extra bend while stalking.
    const float bank = yawRate * .077f * smooth(0.f, 1.f, speed);
    lean += (glm::clamp(bank, -.6f, .6f) - lean) * follow;
    const float slowTurn = (1.f - smooth(.35f, 1.2f, speed)) * smooth(0.f, .2f, speed);
    const float bendRate = (glm::mix(.16f, .30f, crouchNow) + .18f * slowTurn) * (1.f - smooth(1.2f, 4.f, speed));
    const float lookBend = .25f * lookYaw * (1.f - smooth(.5f, 3.f, speed));    // shoulders follow the head
    bend += (glm::clamp(yawRate * bendRate + lookBend, -.45f, .45f) - bend) * follow;
    const float half = s.bodyHalf * (1.f + .12f * gallop * cosf(stride * 2.f * Pi));
    // Measured whole-body motion over the stride: yaw, pitch, bob, sway and surge.
    using T = GaitProfile;
    const float yaw = glm::radians(trunkMotion(T::Yaw)), pitch = glm::radians(trunkMotion(T::Pitch));
    const glm::vec3 drift = up * trunkMotion(T::Bob) + right * trunkMotion(T::Sway) + forward * trunkMotion(T::Surge);
    glm::vec3 chest = in.root + turn(forward, bend + yaw) * half + drift;
    glm::vec3 pelvis = in.root - turn(forward, yaw - bend) * half + drift;
    chest.y = chestY + drift.y + sinf(pitch) * half;
    pelvis.y = pelvisY + drift.y - sinf(pitch) * half;
    joints[Chest] = chest;
    joints[Pelvis] = pelvis;

    // Roll: terrain and turn lean, plus the measured shoulder and hip roll of the stride.
    const float roll = atan2f(sideRise, 2.f * s.hipHalfWidth) * .7f - lean;
    const float rolls[2] = {roll + glm::radians(trunkMotion(T::ShoulderRoll)), roll + glm::radians(trunkMotion(T::HipRoll))};
    for (int i = 0; i < 4; ++i) {
        const glm::vec3 axis = right * cosf(rolls[i >= 2]) + up * sinf(rolls[i >= 2]);
        joints[FrontLeft + 4 * i] = (i < 2 ? chest : pelvis)
                                    + axis * ((i % 2 ? 1.f : -1.f) * (s.hipHalfWidth + (i < 2 ? .04f * in.crouch : 0.f))) - up * .02f;    // crouched shoulders spread
    }

    // Spine: a curve from hip to shoulder joint through the body centre, raised
    // by the resting arch and the gallop's flexion (arched while gathered).
    const float arch = s.spineArch - .05f * gallop * cosf(stride * 2.f * Pi);
    const glm::vec3 centre(in.root.x + drift.x, .5f * (chest.y + pelvis.y) + arch, in.root.z + drift.z);
    const glm::vec3 control = centre * 2.f - (pelvis + chest) * .5f;
    for (int k = 0; k < 2; ++k) {
        const float f = s.spineAt[k];
        joints[SpineA + k] = pelvis * ((1 - f) * (1 - f)) + control * (2 * f * (1 - f)) + chest * (f * f);
    }

    // Shoulder blades: each pivots at its top, so the shoulder joint slides
    // forward as its paw reaches ahead and back as it pushes off.
    const glm::vec3 spine = glm::normalize(chest - joints[SpineB]);
    const glm::vec3 axis = right * cosf(rolls[0]) + up * sinf(rolls[0]);    // shoulder roll axis
    for (int i = 0; i < 2; ++i) {
        glm::vec3& shoulder = joints[FrontLeft + 4 * i];
        const glm::vec3 out = axis * (i % 2 ? 1.f : -1.f);
        const glm::vec3 top = shoulder - spine * s.scapula[0] + up * s.scapula[1] - out * s.scapula[2];
        const float reach = glm::dot(feet[i].pos - n[i], forward) / (.5f * legLength);
        const float a = glm::radians(s.scapulaSwing) * glm::clamp(reach, -1.f, 1.f);
        const glm::vec3 v = shoulder - top;
        shoulder = top + v * cosf(a) + glm::cross(axis, v) * sinf(a) + axis * glm::dot(axis, v) * (1 - cosf(a));
        joints[ScapulaLeft + i] = top;
    }
}

// Neck posture from gait/crouch/alert/sniff, gaze tracking, and head height
// filtered relative to the root so the stride bob does not reach the eyes.
void QuadrupedGait::stepHead(float dt, const GaitInput& in, glm::vec3 forward, float speed) {
    const QuadrupedSpecies& s = *species;
    const glm::vec3 up(0, 1, 0);
    glm::vec3 spine = glm::normalize(joints[Chest] - joints[Pelvis]);
    const float baseFwd = glm::mix(s.neckBase[0], s.neckBaseLow[0], in.sniff);
    const float baseUp = glm::mix(s.neckBase[1], s.neckBaseLow[1], in.sniff);
    joints[NeckBase] = joints[Chest] + spine * baseFwd + up * baseUp;

    // Gaze: the head turns at a limited rate and eases in and out. Wider while
    // standing; a target behind stays on the side the head already turned to,
    // so it cannot flip across the back.
    // With nothing to watch, the head leads into a turn (more strongly at slow moving speeds / stalking).
    const float omega = glm::radians(in.yawRate);
    const float slowTurn = (1.f - smooth(.35f, 1.3f, speed)) * smooth(0.f, .15f, speed);
    const float leadGain = .33f + (.55f + .35f * crouchNow) * slowTurn;
    float wantYaw = glm::clamp(omega * leadGain, -.75f, .75f), wantPitch = lookPitch;
    if (in.hasGaze) {
        glm::vec3 to = in.gaze - joints[NeckBase];
        float flat = glm::length(glm::vec2(to.x, to.z));
        float side = atan2f(forward.x * to.z - forward.z * to.x, forward.x * to.x + forward.z * to.z);
        if (fabsf(side) > glm::radians(150.f) && fabsf(lookYaw) > glm::radians(10.f)) side = copysignf(fabsf(side), lookYaw);
        const float reach = glm::radians(glm::mix(100.f, 35.f, smooth(.5f, 6.f, speed)));
        wantYaw = glm::clamp(side, -reach, reach) * (1.f - in.sniff);
        wantPitch = glm::clamp(atan2f(to.y, fmaxf(flat, .01f)), glm::radians(-45.f), glm::radians(45.f));
    }
    if (dt > 0) {
        const float ease = 1.f - expf(-dt * 7.f), most = glm::radians(260.f) * dt;
        lookYaw += glm::clamp((wantYaw - lookYaw) * ease, -most, most);
        lookPitch += glm::clamp((wantPitch - lookPitch) * ease, -most, most);
        looking += ((in.hasGaze ? 1.f : 0.f) - looking) * (1.f - expf(-dt * 4.f));
    } else {
        lookYaw = wantYaw;
        lookPitch = wantPitch;
        looking = in.hasGaze ? 1.f : 0.f;
    }
    const float yaw = lookYaw, gazePitch = lookPitch;
    float neckPitch = glm::mix(s.neckPitch[0], s.neckPitch[1], smooth(.05f, 1.2f, fr));
    neckPitch = glm::mix(neckPitch, s.neckPitch[2], smooth(2.5f, 8.f, fr));
    neckPitch += 22.f * still;    // standing: head carried higher (stand clips)
    neckPitch -= 25.f * slowNow;    // slow walk: head carried low (slow walk clip)
    neckPitch = fminf(neckPitch + 40.f * in.alert, 78.f) - 14.f * in.crouch - 22.f * in.fear;
    neckPitch = glm::mix(neckPitch, -62.f, in.sniff);
    const float pitch = glm::radians(neckPitch);
    // A turn bends the neck mostly near the head (wolf clips' biggest head turns): the
    // lower half points 12% of the way round, the upper half 57%, the head the rest.
    const glm::vec3 lower = (turn(forward, yaw * .12f) * cosf(pitch) + up * sinf(pitch)) * (.5f * s.neck);
    const glm::vec3 upper = (turn(forward, yaw * .57f) * cosf(pitch) + up * sinf(pitch)) * (.5f * s.neck);
    // Filter head height relative to the root so stride bob does not reach the eyes,
    // without lagging XZ behind turns.
    glm::vec3 rel = joints[NeckBase] + lower + upper - in.root;
    headRel = dt > 0 ? glm::vec3(rel.x, headRel.y + (rel.y - headRel.y) * (1.f - expf(-dt * 14.f)), rel.z) : rel;
    const glm::vec3 reach = in.root + headRel - joints[NeckBase];
    joints[Head] = joints[NeckBase] + glm::normalize(reach) * glm::length(lower + upper);
    joints[Head].y += .5f * trunkMotion(GaitProfile::HeadBob);    // measured head bob; half already arrives through the trunk
    // Mid-neck joint: half a neck from both ends, on the outside of the bend, arched a little.
    const glm::vec3 base = joints[NeckBase], span = joints[Head] - base;
    const float chord = glm::length(span), half = .5f * s.neck;
    const glm::vec3 out = glm::normalize(lower - span * (glm::dot(lower, span) / fmaxf(glm::dot(span, span), 1e-6f))
                                         + up * 1e-3f);
    joints[NeckMid] = base + span * .5f + out * sqrtf(fmaxf(half * half - .25f * chord * chord, 0.f))
                    + up * (.012f * (1.f - in.sniff));

    float headPitch = glm::radians(neckPitch * .35f + s.headPitch);
    headPitch = glm::mix(headPitch, gazePitch, .6f * looking * (1.f - in.sniff));
    headPitch = glm::mix(headPitch, glm::radians(-82.f), in.sniff);
    headPitch += in.sniff * .12f * sinf(stride * 40.f + speed);
    const glm::vec3 headDir = turn(forward, yaw);
    joints[Muzzle] = joints[Head] + (headDir * cosf(headPitch) + up * sinf(headPitch))
                                    * (s.head + s.muzzle);
}

// Damped tail chain: secondary motion only, carriage set by mood and speed. Each
// segment springs relative to its parent, so running fast does not stream it out.
void QuadrupedGait::stepTail(float dt, const GaitInput& in, float speed) {
    const QuadrupedSpecies& s = *species;
    const glm::vec3 up(0, 1, 0);
    glm::vec3 spine = glm::normalize(joints[Chest] - joints[Pelvis]);
    glm::vec3 back = -glm::normalize(glm::vec3(spine.x, 0, spine.z));
    joints[Tail] = joints[Pelvis] - spine * s.tailBase[0] + up * s.tailBase[1];
    float angle = glm::mix(s.tailAngle, s.tailRun, smooth(1.f, 6.f, speed));
    // Mood: raised when alert; afraid, it drops and curls forward between the hind legs.
    angle += 55.f * in.alert * (1.f - in.fear) - 15.f * in.crouch - 50.f * in.fear;
    angle = glm::mix(angle, -40.f, in.angry);    // angry: held low and straight back (fit to the clip)
    for (int i = 1; i < 4; ++i) {
        float a = glm::radians(angle - (9.f + 24.f * in.fear) * i);
        const glm::vec3 want = (back * cosf(a) + up * sinf(a)) * s.tailSegment;
        if (dt <= 0) {
            tailOff[i] = want;
            tailVel[i] = glm::vec3(0);
        } else {
            tailVel[i] += ((want - tailOff[i]) * 110.f - tailVel[i] * 13.f) * dt;
            tailOff[i] += tailVel[i] * dt;
            tailOff[i] = glm::normalize(tailOff[i]) * s.tailSegment;
        }
        joints[Tail + i] = joints[Tail + i - 1] + tailOff[i];
    }
}
