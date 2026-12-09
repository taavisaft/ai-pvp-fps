# AI PvP FPS

[![Download for macOS](https://img.shields.io/badge/Download_for_macOS-Apple_Silicon-2d4938?style=for-the-badge&logo=apple&logoColor=white)](https://github.com/taavisaft/ai-pvp-fps/releases/download/v0.1.1/ai-pvp-fps-0.1.1-macos-arm64.zip)

**v0.1.1 · Apple Silicon Macs only.** Extract the ZIP and open **AI PvP FPS.app**. If macOS blocks this unnotarized build, use **System Settings → Privacy & Security → Open Anyway** after attempting to open it. [Release notes](https://github.com/taavisaft/ai-pvp-fps/releases/tag/v0.1.1).

An online first-person shooter built from scratch in **C++17**, using SDL2, OpenGL and raw UDP. No game engine.

**16-player free-for-all** across Paldiski, a 2×2 km Baltic landscape. Fight with the Uzi, Glock 19, and scoped Kar98k, projectile ballistics, and an authoritative dedicated server. Players have **100 HP** and respawn after **3 seconds**. Practice offline or join an online match.

![Golden hour in the training landscape](screenshot.jpg)

[50-second in-game preview](docs/assets/gameplay-preview.mp4) · Silent, scripted capture from the game.

## Build and play

Requires CMake 3.20+, a C++17 compiler, SDL2 and OpenGL. On macOS: `brew install cmake sdl2`.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/game                         # test lobby
```

The game always starts in the offline test lobby: an 8×8 km training landscape
with roughly 40% mixed woodland, a shooting range, fields and a pond. All new practice features
are available here without launch flags.

The textured practice deer starts about 9 m ahead and left of the default spawn. Walk away
to lure it. It follows from beyond 8 m, stops around 6 m, and backs away if you
get too close. Press H for its bullet hitboxes. One hit drops it into a ragdoll,
and it respawns at the test spot after 12 seconds. Use `FPS_DEER_SKELETON=1` to
show the debug skeleton or `FPS_NODEER=1` to remove the deer for a benchmark.
The model and textures can be re-exported from the licensed animated FBX with
`python3 tools/deer/export_deer.py "_RESOURCES/Deer/Deer Animated.fbx" models/textures/deer`.

A skinned wolf roams about 10 m right of the spawn: walk, trot, rotary gallop, sniff,
stalk, watch, sit or lie down to rest (and after feeding, still watching the player), and flee
inside 3.5 m with tail tucked and ears back. Approached while feeding (or sometimes when
watching), it faces the player in an angry stance and strikes if they come within 3 m, then flees.
Its lunge at the deer is a leap that homes on the deer and bites the nearest part. Idle, it
glances aside or scents the air; on a kill it eats with the meal's measured head and paw moves;
some sitting rests rise onto the haunches. Standing still it takes the clips' resting stance. Starts dip the nose, braking sits back on the haunches,
turns lean and bend the spine as in the wolf's curve clips, with the paws and head following
the curve. Stalking is the clip's slow sneak: crouched at the front, one high step at a time. From a
standstill into a chase or flight it bursts off as in the start clips; at speed with its
target behind it turns about on its haunches (mirrored for left turns). All motion is procedural (`src/quadruped_gait.*`).
H shows planted (green) and swinging (red) feet and the gait marker (white walk, yellow
trot, red gallop). `FPS_WOLF_LOG=1` prints mode and gait changes; `FPS_NOWOLF=1` removes it.
The mesh is skinned from 26 bones driven only by the physics joints: a three-part flexing
spine, sliding shoulder blades, two-part neck, plus jaw and ears that follow its behaviour.
`FPS_WOLF_BOXES=1` draws the old box body. To re-export the mesh:
`python3 tools/wolf/export_wolf.py _RESOURCES/Animals/Wolf/Meshes/Wolf.fbx _RESOURCES/Animals/Wolf/Textures models/textures/wolf`.
`FPS_WOLF_SPEED=<m/s>` runs it in a 5 m circle at a fixed speed for gait review
(walk below 1.7, trot to 4.8, gallop above).
**Wolf lab** (`FPS_WOLF_LAB=1 ./build/game`, or `=<number>` to start on a movement): one
wolf on a treadmill on a flat stage above the lobby, no behaviour. Z/X movement (stand,
walk, trot, gallop, speed ramp, circle, stop-and-go, sniff, stalk, alert, shove, fall,
sit, lie down (both watch a moving target), front and hind limp, look around, afraid,
angry stance, standing attacks low and high, running attacks ahead, left and right, idle glance,
idle scent, eating, sit up, hit from left/right, dying left/right, hit and dying while sitting or lying, burst starts to a run and sprint, turn about at a run),
Up/Down speed (Shift x10), Space pause, `.` single step, brackets slow motion down to 0.1x,
mouse orbit, 7/8/9/0 side/front/top/three-quarter, `-`/`=` zoom, N mesh, U physics body,
I planned pose, O feet. The HUD shows gait, stride, footfall and joint angles against the
reference dog data. `wolf-tuning.txt` (written on first run) holds every wolf number and
reloads when saved (or R). Y saves `wolf-lab/lab-NNN.ppm` plus a `.txt` with the full state.
`FPS_WOLF_VIEW=<yaw>,<pitch>` sets the starting camera. Tab opens a menu of all movements (including transitions and turns) and clips to pick
with the mouse.
G plays the wolf's reference clips as a second wolf just ahead of ours (Shift+G back;
`FPS_WOLF_CLIP=<n>` starts with one); B matches our speed and locks the clip to our stride
so both front-left paws land together; the HUD shows the clip's angles next to ours. Clips
are baked by `python3 tools/wolf/export_clips.py _RESOURCES/Animals/Wolf models/textures/wolf`.
Gait timing, duty, paw lift, stride and joint ranges are calibrated against the rigged
wolf's locomotion clips, measured (never played) with
`python3 tools/wolf/clip_reference.py _RESOURCES/Animals/Wolf/Animations`. Sit and lie poses, and each joint's
timing and path in the sit, stand-up, lie-down and get-up clips:
`python3 tools/wolf/rest_poses.py models/textures/wolf/clips.bin > src/wolf_rest.cpp`.
Angry stance, attacks, idles, eating, hits and deaths: `python3 tools/wolf/action_profiles.py models/textures/wolf/clips.bin > src/wolf_actions.cpp`.
`./build/wolf_coverage [clips.bin] [name filter] [joints]` runs our wolf through every clip's
behaviour and prints how far its body is from the clip (good under 5 cm, fair under 9 cm).
It also checks each leg joint's bend against the range the clips use (`LIMITS=1` lists which
behaviours break them); the leg IK keeps knees, elbows, wrists and hocks inside those ranges.

Its body is an active ragdoll (`src/quadruped_ragdoll.*`, `src/quadruped_contact.cpp`):
force-limited motors track the gait pose, legs have hinge limits, and animals bump into
each other. A bite is a physical tug: the deer drags the braced wolf.
Leg or tail hits stagger it and make that leg limp (short stance, body lifts off it, paw held
up when standing; heals in about two minutes); it takes quick recovery steps under its capture point and only
falls if a step cannot save it, then gets up and flees.
Hits flinch it toward the struck side (measured). Head, neck or torso hits, or a third wound,
kill it: a head shot drops it, a body shot plays the measured collapse (from standing, sitting or
lying) and it lies as it fell; it
respawns after 12 s. With H, the bar
above the neck shows motor strength (green standing, red fallen, yellow rising).

A second deer (`games/pvp/practice/practice_prey.*`) grazes 30-50 m from the spawn on the same gait engine
and active body, drawn with the skinned deer mesh. It flees the nearer of wolf and player.
The deer notices threats gradually: nearness, movement (stillness hides), open sight lines
(trees block), whether it is facing them, and whether it is grazing head-down or scanning.
Each hunt the wolf picks a tactic from the situation and chance: stalk from behind using
trees as cover and freezing when the deer looks up, flank wide, lie in ambush ahead of a
grazing deer, or rush; chase lead and pounce distance vary, and it regroups if the deer gets
away. Runs differ each time (`FPS_WOLF_SEED=<n>` repeats one).
About 15 s in, the wolf hunts it: stalk, chase, lunge, bite the nearest reachable part
(throat, trunk or leg), hold on while the deer drags it, feed after the kill. The deer
respawns after 25 s. With H, the deer's bar shows health (red while bitten).
`FPS_NOPREY=1` removes it.

Preview: `FPS_REF=countryside FPS_ATMO=clear ./build/game` (`cloudy` for evening).
Hilltop start: `FPS_REF=overlook ./build/game`.
Experimental tree occlusion: `FPS_TREE_OCCLUSION=1 ./build/game` (offline, off by default; [measurements](docs/tree-occlusion-2026-11-02.md)).
Experimental tree impostors: `FPS_TREE_IMPOSTORS=1 FPS_REF=woodland ./build/game`.
The first imported spruce uses a sun-facing shadow proxy beyond roughly 38–54 m in the lobby.
Use `FPS_SPRUCE_SHADOW_PROXY=0` to compare against the original shadow mesh.
The 8× scope gives large trees in the offline lens priority for 3D meshes. Use `FPS_NOSCOPE_TREE_LOD=1` for comparison.
macOS Metal forest benchmark: `cmake --build build --target metal_forest && ./build/metal_forest` from the repo root.
It compares CPU and GPU culling with the lobby's tree placements and simplified billboards.
On unified-memory Macs, Metal bakes lobby canopy cover and distant shadows when ready.
Use `FPS_METAL_CANOPY=0` for CPU, `FPS_METAL_CANOPY=verify` to compare atlas pixels, and `FPS_CANOPY_PROFILE=1` for bake timings.
The offline test uses 24 views and coverage-aware filtering for imported spruce and elm-002.
Set `FPS_TREE_IMPOSTORS=early` to move those trees' normal-FOV mesh handoff from 70 m to 52.5 m at medium quality.
Elm collection: [Jagobo, CC BY 4.0](models/textures/elm/ATTRIBUTION.md).

The training map also has a five-storey, 113.6 m Khrushchevka exterior at
`(0, -110)`, south of the range. Eight entrances open into an empty shell;
apartment interiors and stairs are not finished. Start at its exterior review
view with `FPS_REF=building ./build/game`. See the
[building record](docs/khrushchevka-exterior-2026-10-09.md) for assets and checks.

To play Paldiski online, start the dedicated server:

```sh
./build/server                       # Paldiski, UDP port 7777
```

In the game, press **C**, confirm the pre-filled `127.0.0.1` for a local server
(or enter another host), then select the server and connect. Disconnecting returns
you to the test lobby. These are the game's two maps: the lobby and Paldiski.
Multi-config builds place binaries under `build/Release/`.

On macOS, the game starts in desktop fullscreen at the display's native Retina
resolution. Press **Option+Return** to switch to a window, or use the settings menu.
Press **F6** in the lobby to toggle 15 bots spread across the map (16 players
including you). They alternate standing, walking and running, and respawn after
being shot. Use **T** to explore their areas and **M** to find them on the map.

## Controls

| Key | Action |
| --- | --- |
| WASD / Mouse | Move / look |
| Shift / Space | Sprint / jump |
| Left Ctrl | Crouch |
| Q / E | Lean left / right |
| Left / right click | Fire / aim down sights |
| 1 / 2 / 3 | Uzi / Glock 19 / Kar98k (8× scope on right click) |
| Scroll wheel | Cycle weapon |
| R | Reload |
| B | Cycle fire mode (Uzi: semi/burst/auto) |
| Tab (hold) | Scoreboard |
| C | Find and join a server |
| M / J | Toggle map / HUD |
| I | Toggle engine info, system specs, and live rendering stats |
| Y | Play a directional wolf howl (offline lobby, near spawn) |
| Shift+Y | Compare the same howl in front, behind, above, and below (offline lobby) |
| Option+Return | Toggle fullscreen |
| K | Cycle weather: Clear Day / Overcast / Golden Hour / Cloudy Evening / Dark Sunset |
| V | Toggle third-person view |
| G | Clear bullet marks (offline) |
| T | Teleport to a random safe map location (offline only) |
| H / F | Toggle hitboxes / wireframe (debug) |
| F6 | Toggle 15 bots across the map: standing, walking and running (offline only) |
| F7 | Cycle movement review: unarmed walk, rifle walk, rifle aim, crouch walk, off |
| Esc | Settings / resume (mouse and ADS sensitivity, invert Y, fullscreen, quit) |

Binaural stereo follows your view and works best with headphones. Let each howl finish before pressing Shift+Y again. Nearby practice runners and online players have positional footsteps. Other players' shots are positional online.

[Roadmap](TODO.md) · [Development notes](docs/development.md) · [Contributing](AGENTS.md)

Aim settings are saved locally when you close the settings menu. Use arrow keys or click the rows; the match continues while the menu is open.

Footsteps use free CC0 grass and gravel sample banks, with distance-based local
playback. The lobby range/trail use the gravel bank; meadow uses grass. Asset
sources, rebuilding and current limits: [sounds/footsteps/README.md](sounds/footsteps/README.md).

The top-left stats show game CPU usage (100% = one CPU core) and resident RAM
in MiB, refreshed once per second, alongside FPS and frame/render timings.

### Paldiski wilderness

The online map is a nature-only 2×2 km coastal landscape: no shelter, timber
cover or building pads. It uses the lobby's seven tree meshes, stable leafy
canopies, moss/litter/soil forest floor, and streamed meadow. Forest edges mix
birch, ash and oak into the spruce stands. Juniper, hazel, wild rose, daisies,
buttercups and fireweed grow among the existing bushes; foliage is pass-through,
while tree trunks keep shared movement and projectile collision. Spawn pockets
stay clear of trunks. Online grass retains its 50 m range; detailed shrubs fade
at 45–60 m and flowers at 18–28 m. Preview with `FPS_REF=forest ./build/game`.

The minimap and M-key map share a cached satellite-style image baked from the
active heightfield and actual tree scatter. Coastlines, rivers, the lobby pond,
meadow, woodland floor, exposed slopes, shaded relief and individual tree crowns
follow the playable landscape. The 1024×1024 image covers the full map at 2 m per
pixel and is generated once per map; it adds no recurring scene pass. Use
`FPS_REF=forest FPS_FULLMAP=1 ./build/game` to preview the full Paldiski map.

### Nature preview

The offline lobby uses a patchy woodland floor in forest interiors: moss, needle litter,
weathered leaves and exposed sandy soil share one material atlas. The ground
blend and streamed grass share the forest boundary, with sparse short tufts
inside and taller grass returning through the edges into meadow. The four
materials use the existing terrain draw and texture binding. The forest-floor
swatch below also previews this blend.

In the offline lobby, turn right (east) from the default spawn at `(0,136)`.
The small clearing at `x=6–70, z=92–148` contains one 10 m example of each
existing tree: full, narrow, drooping and high-crown spruce in the southern
row; ash, birch and oak in the northern row. A single berry bush and a mixed
meadow clump (green blades, straw, seed heads and broad leaves) sit by the
entrance. Four ground patches at `z=100`, west to east, show meadow, dirt,
exposed rock and forest floor. Rock is an existing terrain surface; there is
currently no standalone boulder asset. The pond and its taller shore grass
remain just north of spawn.

Use `FPS_REF=nature ./build/game` for a fixed preview view. Preview tree trunks
use the same movement and projectile collision as the surrounding forest.

The entrance now also has one juniper, hazel and flowering wild rose at
`(8,132)`, `(12,132)` and `(16,132)`. The flower row at the same X coordinates,
`z=140`, shows oxeye daisy, buttercup and fireweed. Each sample is a single
clump at its authored size, with pass-through foliage like the berry bush.
These six plants have curved stems, attached side shoots, folded leaves
and cupped petals. Juniper combines short geometric needles with the existing
needle photo texture; hazel has broad leaves and curved coppice stems; wild
rose has arching canes and seven-leaflet compound foliage. The flowers use
smaller heads with distinct petals and outward-facing fireweed blossoms.
No new textures are loaded. Flowers fade at 18–28 m; shrubs at 45–60 m. Use `FPS_REF=flowers ./build/game` for the entrance view.

A weathered two-rail timber fence encloses the nature catalogue (`x=4–70`,
`z=92–148`), with an eight-metre opening in its west side (`z=132–140`)
facing the default spawn. Walk straight east through it; no vaulting is needed.
The rails are continuous round logs between posts, sloping with the terrain.
Shots collide with their rendered twelve-sided surfaces; movement uses close
conservative slices along the logs. The posts use shared solid boxes. The fence includes grain, checks, lichen,
uneven caps and rusty fasteners, rendered as one static mesh per world pass.
