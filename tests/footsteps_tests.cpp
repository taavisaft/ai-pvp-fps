#include "footsteps.h"
#include "footstep_sound.h"
#include "audio.h"
#include "audio_mixer.h"
#include "audio_spatial.h"
#include "physics.h"
#include <SDL.h>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (0)

static void checkDirectionalMixer() {
    SDL_PauseAudioDevice(audioMixer::device, 1);
    const glm::vec3 up(0,1,0), forward(0,0,-1);
    AudioListener listener;
    auto front = audioDirection(listener, {0,0,-8}, 60, 1);
    auto back = audioDirection(listener, {0,0,8}, 60, 1);
    auto above = audioDirection(listener, {0,8,0}, 60, 1);
    auto below = audioDirection(listener, {0,-8,0}, 60, 1);
    CHECK(front.delay[0] == 0 && front.delay[1] == 0);
    CHECK(back.damping[0] > front.damping[0] && above.notchMiddle[0] > below.notchMiddle[0]);
    CHECK(audioDirection(listener, {0,0,61}, 60, 1).gain[0] == 0);

    float buffer[512*2]{};
    auto mix = [&] { audioMixer::render(nullptr, reinterpret_cast<Uint8*>(buffer), sizeof(buffer)); };
    auto energy = [&](int ear) {
        float sum = 0;
        for (int i=256; i<512; ++i) sum += fabsf(buffer[2*i+ear]);
        return sum;
    };
    auto& testSound = audioMixer::sounds[SND_DRYFIRE];
    testSound.assign(2048, .25f);
    audioMixer::reset();
    audioSetListener({}, forward, up);
    audioPlay(SND_DRYFIRE);
    mix();
    CHECK(buffer[0] == .25f && buffer[0] == buffer[1]);

    audioMixer::reset();
    audioSetListener({}, forward, up);
    audioPlayAt(SND_DRYFIRE, {8,0,0});
    mix();
    CHECK(buffer[0] == 0 && buffer[1] > .1f && energy(1) > energy(0));
    audioSetListener({}, -forward, up);
    mix();
    CHECK(energy(0) > 1.2f*energy(1)); // A live voice follows listener rotation.

    audioMixer::reset();
    audioSetListener({}, forward, up);
    audioPlayAt(SND_WOLF_CALL, {12,0,0});
    for (int i=0; i<32; ++i) mix();
    CHECK(energy(1) > 1.2f*energy(0) && energy(1) > .01f);
    audioSetListener({}, -forward, up);
    mix();
    CHECK(energy(0) > 1.2f*energy(1));

    auto toneEnergy = [&](float hz, glm::vec3 position) {
        audioMixer::reset();
        audioSetListener({}, forward, up);
        for (size_t i = 0; i < testSound.size(); ++i)
            testSound[i] = .25f * sinf(6.283185307f * hz * i / AUDIO_SAMPLE_RATE);
        audioPlayAt(SND_DRYFIRE, position);
        mix();
        mix();
        return energy(0);
    };
    CHECK(toneEnergy(5400, {0,-8,0}) < .3f * toneEnergy(5400, {0,8,0}));
    CHECK(toneEnergy(10200, {0,8,0}) < .3f * toneEnergy(10200, {0,-8,0}));
    CHECK(toneEnergy(4300, {0,0,8}) < .75f * toneEnergy(4300, {0,0,-8}));

    audioMixer::reset();
    glm::vec3 eye(0, terrainHeight(0,45)+EYE_HEIGHT, 45);
    audioSetListener(eye, forward, up);
    GameState game{};
    game.usedMask=3;
    RemoteFootsteps steps;
    for (int frame=0; frame<8; ++frame) {
        float x=8+frame*.12f;
        game.players[1].pos={x,terrainHeight(x,45),45};
        steps.update(game, 0, eye, 1.0f/60);
    }
    mix();
    CHECK(energy(1) > energy(0) && energy(1) > .01f);
    audioMixer::reset();
}

int main() {
    setMap(MAP_LOBBY);
    CHECK(stepSurface(0,30) == StepSurface::Grass);
    CHECK(stepSurface(12,0) == StepSurface::Gravel);
    CHECK(stepSurface(0,19) == StepSurface::Gravel);
    CHECK(stepSurface(0,23) == StepSurface::Grass);
    bool solid;
    CHECK(stepSupport({0,terrainHeight(0,30),30},solid) == terrainHeight(0,30));
    CHECK(!solid);
    CHECK(fabsf(stepSupport({6,1.6f,8},solid)-1.6f) < .001f);
    CHECK(solid);
    setMap(MAP_PALDISKI);
    CHECK(stepSurface(0,0) == StepSurface::Grass);

    CHECK(stepGrounded(.08f,-.5f)); // downhill gravity gaps
    CHECK(!stepGrounded(.08f,2.0f)); // jump takeoff
    CHECK(!stepGrounded(.2f,-1.0f)); // falling above support
    // Actual physics on a sloping meadow must retain a useful footstep cadence.
    setMap(MAP_LOBBY);
    Player downhill;
    downhill.pos = {100,terrainHeight(100,100),100};
    InputState downhillInput{};
    downhillInput.w = true;
    downhillInput.yaw = terrainHeight(120,100) < terrainHeight(80,100) ? 0 : 180;
    Footsteps downhillSteps;
    int contacts = 0;
    for (int i=0; i<240; ++i) {
        glm::vec3 before = downhill.pos;
        movePlayer(downhill,downhillInput,1.0f/60.0f);
        float dx=downhill.pos.x-before.x, dz=downhill.pos.z-before.z;
        float floor=stepSupport(downhill.pos,solid);
        contacts += downhillSteps.advance(sqrtf(dx*dx+dz*dz),
            stepGrounded(downhill.pos.y-floor,downhill.velY),true,false,false);
    }
    CHECK(contacts >= 8 && contacts <= 12);

    // Equivalent simulation paths produce identical cadence at 30 and 120 Hz.
    for (bool sprint : {false,true}) {
        int counts[2]{};
        for (int i = 0; i < 2; ++i) {
            Footsteps steps;
            int hz = i ? 120 : 30;
            for (int tick = 0; tick < hz*4; ++tick)
                counts[i] += steps.advance((sprint ? 8.0f : 5.0f)/hz,true,true,false,sprint);
        }
        CHECK(counts[0] == counts[1]);
        CHECK(counts[0] > 9 && counts[0] < 16);
    }
    Footsteps steps;
    CHECK(!steps.advance(.1f,true,true,false,false)); // no immediate key-triggered step
    CHECK(steps.advance(.16f,true,true,false,false));
    for (int i = 0; i < 100; ++i) CHECK(!steps.advance(0,true,true,false,false)); // blocked
    CHECK(!steps.advance(.3f,false,true,false,false)); // airborne
    CHECK(!steps.advance(.3f,true,false,false,false)); // dead
    CHECK(!steps.advance(10,true,true,false,false)); // teleport
    CHECK(!steps.advance(.1f,true,true,true,true));
    CHECK(steps.advance(.16f,true,true,true,true));
    int crouchSteps = 0;
    for (int i = 0; i < 300; ++i) crouchSteps += steps.advance(.025f,true,true,true,true);
    CHECK(crouchSteps == 6); // crouch takes precedence over sprint

    // Fallbacks have bounded, finite samples and genuinely different banks/takes.
    std::vector<float> grass, gravel, alternate;
    buildFootstepFallback(grass,false,0);
    buildFootstepFallback(gravel,true,0);
    buildFootstepFallback(alternate,false,1);
    CHECK(grass != alternate && grass.size() != gravel.size());
    for (const auto* bank : {&grass,&gravel,&alternate}) {
        float peak = 0;
        for (float v : *bank) { CHECK(std::isfinite(v) && fabsf(v) < 1); peak = fmaxf(peak,fabsf(v)); }
        CHECK(peak > .01f && fabsf(bank->back()) < .001f);
    }
    // Exercise actual startup, bank playback and shutdown without hardware audio.
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    CHECK(SDL_Init(SDL_INIT_AUDIO) == 0);
    Audio audio;
    bool initialized = audio.init();
    CHECK(initialized);
    if (initialized) {
        for (int i = 0; i < 32; ++i) {
            audioPlayFootstep(StepSurface::Grass,.65f);
            audioPlayFootstep(StepSurface::Gravel,.85f);
        }
        SDL_Delay(40);
        checkDirectionalMixer();
        // Verify stereo music bus: creation, stereo separation, looping, fade-out stop.
        {
            audioMixer::reset();
            float tone[16];
            for (int i = 0; i < 8; ++i) { tone[2 * i] = 0.5f; tone[2 * i + 1] = -0.25f; }
            int track = audioMusicCreate(tone, 8);
            CHECK(track >= 0);
            audioMusicPlay(0, track, 0.8f, 0.0f, true);
            float out[32]{};
            audioMixer::render(nullptr, reinterpret_cast<Uint8*>(out), sizeof(out));
            CHECK(fabsf(out[0] - 0.4f) < 1e-4f && fabsf(out[1] - (-0.2f)) < 1e-4f);
            CHECK(fabsf(out[30] - 0.4f) < 1e-4f && fabsf(out[31] - (-0.2f)) < 1e-4f); // looped
            audioMusicStopLayer(0, 0.0f);
            audioMixer::render(nullptr, reinterpret_cast<Uint8*>(out), sizeof(out));
            CHECK(fabsf(out[0]) < 1e-6f && fabsf(out[1]) < 1e-6f);
        }
        audio.shutdown();
    }
    SDL_Quit();
    return failures ? 1 : 0;
}
