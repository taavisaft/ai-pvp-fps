# Gait engine and active ragdoll: plan (2026-11-29)

Direction agreed in a design chat on 2026-11-29. This is the starting brief for
building a fully dynamic, clip-free animal animation system on top of the existing
engine. Read together with `AGENTS.md` (constraints still apply: C++17, no physics
library, no heap allocation in the loop, `.cpp` under 300 lines, angles in degrees).

## Why

The long-term goal is a realistic, moody survival/exploration game in Estonian
nature (single-player, hobby, no deadline). Candidate concepts: a wolf life-sim
(hunt deer, avoid hunters, survive winter; inspired by Sanctuary Woods' *Wolf*, 1994),
or human survival (abandoned farmstead / bog). Both need believable animals.

Hard requirement from Taavi: **use premade animation clips as little as possible.**
Terrain, slopes, obstacles, prey and impacts create too many cases to cover with
clips, so motion must be generated: procedural gait + physics, later optionally
learned controllers. Real wolf/dog slow-motion video is used as *reference for
tuning numbers*, not as clips.

Target showcase moment: a wolf chases a deer and bites whatever body part it can
actually reach (throat, hind leg, flank), the deer keeps fighting/running while
being dragged, both bodies react physically. Never the same twice.

## What already exists (build on it, don't replace)

- `PracticeDeer` (`src/practice_deer*.cpp/.h`): procedural quadruped. Joint array
  (pelvis, chest, neck, poll, muzzle, 4 legs x 4 joints), stride phase with per-leg
  offsets (walk `{0,.5,.25,.75}`, run `{0,.20,.57,.75}`), speed-blended run factor,
  terrain pitch/roll from ground samples, planted/swinging `Foot` targets, airborne
  tuck, grazing head pose, follow/retreat behaviour.
- `practice_deer_ragdoll.cpp`: Verlet/PBD corpse with inverse masses, radii,
  min/max distance constraints, sphere contacts on collapse, OBB bullet hits.
- `PracticeDeerModel`: skinned deer mesh (4 weights/vertex) deformed from the joint
  rig (`Rig` = bone spans), face bones, LOD-free for now.
- `foot_plant.h`: biped foot planting with stance/swing timing and terrain heights.
- `ragdoll.h`: cosmetic PBD human ragdoll; `skeleton.h`: FK bone array for box-man.

So "skeleton + skinning first" is largely done for the deer. The next work is to
generalize the deer's ad-hoc pose code into a reusable **quadruped gait engine**,
then make the body physical.

## Architecture (three layers)

### Layer 1: procedural gait engine (kinematic)

Generic for any quadruped (deer, wolf, later boar, dog). Data-driven, no clips.

- **Species description** (const data): leg lengths per segment, hip/shoulder
  offsets, mass, neck/head chain, tail chain, joint limits, gait table.
- **Gait table**: each gait = per-leg phase offsets + duty factor (fraction of
  cycle a foot is planted) + preferred speed range.
  - walk: four-beat lateral sequence, duty ~0.6-0.75
  - trot: diagonal pairs (LF+RH, RF+LH), duty ~0.5
  - canter / transverse gallop / rotary gallop (wolf uses rotary at speed),
    duty ~0.2-0.35, suspension phase
  - stalk: walk with low body, short stride, long pauses
  Blend phase offsets and duty continuously by speed; hysteresis between gaits.
- **Stride from speed**: stride frequency and length from speed and leg length
  (use dimensionless Froude-number scaling so species share one model).
- **Foot placement**: at swing start predict landing = hip projection +
  velocity * stance_time/2 (Raibert-style), raycast terrain, reject steep/blocked
  spots (rocks, logs, tree collision), adjust. Swing arc height scales with speed
  and obstacle height.
- **Leg IK**: analytic 2-bone + ankle/pastern alignment per leg (digitigrade),
  with knee/hock bend-direction constraints. Pole vectors from species data.
- **Body as springs**: chest and pelvis as two masses on spring-dampers driven by
  the support legs: vertical bob, pitch on accel/brake, roll on turns, landing
  absorption. Spine bends laterally into turns (flex along heading curvature).
- **Head/neck**: gaze target (prey, scent source, threat); head stabilization
  while running (wolves keep the head steady); neck as a short chain with lag.
- **Tail**: damped chain, secondary motion only.
- **Behaviour inputs**: desired velocity, gaze target, posture (stalk/crouch,
  alert, injured leg -> reshuffle gait, fatigue -> shorter stride).

Output: the same joint/bone transforms `PracticeDeerModel` already deforms from.

### Layer 2: active ragdoll (physics-driven body)

Extend the existing PBD/Verlet system (no external physics library, per AGENTS.md).

- Body = rigid capsules/particles per bone with masses and joint limits.
- Layer 1 produces a *target pose*; per-joint PD motors (or PBD pose-matching
  constraints with stiffness) pull the physical body toward it.
- Balance: keep centre of mass over the support polygon of planted feet;
  when it cannot (hit, slope, dragged), lower motor stiffness -> stumble/fall,
  then get-up logic re-raises stiffness.
- Contacts: terrain, tree trunks (`tree_collision`), other animals.
- **Bite/grab**: at the end of a lunge, find the nearest reachable bone on the prey
  within jaw reach; IK head/jaw to that point; create a temporary distance/point
  constraint jaw<->prey bone. Prey keeps trying to execute its flee gait with its
  motors while the constraint drags/destabilizes it; predator body is pulled by
  prey mass too. Release on break force, prey death, or behaviour choice.
- Hits/death: bullets/impulses go straight into the physical body (replaces the
  current switch-to-corpse approach; corpse = motors off).

### Layer 3 (later, optional): learned controllers

Once layers 1-2 are solid: reinforcement-learned or motion-matched controllers.
- Locomotion: small network in the style of *Mode-Adaptive Neural Networks for
  Quadruped Motion Control* (Zhang et al., SIGGRAPH 2018), trained on dog mocap.
  Inference is a tiny MLP, fine to run in C++ per animal.
- Physics-based RL (DeepMimic/AMP-style) for balance and recovery on random
  terrain: research-level, needs GPU simulation for training. Only if the hobby
  wants to go there.

## Suggested milestones

1. Extract species-agnostic gait engine from `PracticeDeer::pose()`; deer must look
   at least as good as now. Add gait table + Froude scaling. Headless tests for
   phase/duty/foot-target math.
2. Debug view: draw footfall timeline, support polygon, CoM, foot targets.
3. Terrain-aware placement: slopes, steps, obstacle rejection, swing height.
4. Gait transitions walk -> trot -> gallop with hysteresis; turning spine bend,
   accel/brake pitch, head stabilization.
5. Wolf species: proportions, rotary gallop, stalk/pounce. Needs a rigged wolf
   mesh (no animations required) - reuse the deer skinning path.
6. Active ragdoll: motorized PBD body tracking the gait pose; stumble/fall/get-up.
7. Predator-prey: chase AI, lunge, bite constraint on nearest reachable bone,
   drag, kill.
8. (Optional) learned locomotion controller experiment.

## Performance notes

Budget per animal must stay small (target well under 0.1 ms CPU per animal at
60 Hz on the M-series Mac). PBD iterations fixed and pre-allocated. Measure with
the existing `FPS_BENCH` flow and report ms/% as AGENTS.md requires.
