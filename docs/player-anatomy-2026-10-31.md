# Procedural pose review

F7 cycles unarmed walk, rifle walk, rifle aim, crouch walk and off. The practice actor travels on a clear loop instead of copying the player's stride in place. `FPS_POSE_STUDY=1..4` selects a review at launch.

Boxy body with fixed limb lengths, free arm swing and speed-based walk/run cadence. Each foot retains its world position and heading through stance; swing steps predict touchdown, and the pelvis follows leg reach and terrain. No game-loop allocation in the foot planner.

Kar98 stock contact is on the front shoulder pocket. Hand targets follow the rifle; the right eye follows its iron-sight axis within a 10 cm neck adjustment limit.

Checks cover planted-foot slip and ankle reach at 1.5/3/5 m/s, slopes, turns, strafing and backward travel; sight alignment, stock contact, limb lengths and review-route clearance. Still a rigid prototype: articulated fingers, continuous skin deformation and reload/bolt motion remain.
