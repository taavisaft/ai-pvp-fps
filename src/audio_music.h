#pragma once

// Stereo layered music bus built on the engine's SDL audio callback mixer.
// Tracks are loaded or synthesized at startup; playback and fades allocate nothing.

constexpr int MUSIC_MAX_TRACKS = 8;
constexpr int MUSIC_MAX_LAYERS = 4;

// Load a WAV file (mono or stereo) converted to stereo float32 @ AUDIO_SAMPLE_RATE.
// Returns track handle (0..MUSIC_MAX_TRACKS-1) or -1 on failure.
int audioMusicLoadWav(const char* path);

// Register a caller-synthesized interleaved stereo float32 buffer (2 * frameCount floats).
// Returns track handle or -1 if full/invalid.
int audioMusicCreate(const float* stereoFrames, int frameCount);

// Start or replace a track on a layer (0..MUSIC_MAX_LAYERS-1).
void audioMusicPlay(int layer, int track, float volume = 0.5f, float fadeSec = 1.5f, bool loop = true);

// Smoothly ramp a playing layer's volume without restarting playback.
void audioMusicSetLayerVolume(int layer, float volume, float fadeSec = 0.5f);

void audioMusicStopLayer(int layer, float fadeSec = 1.0f);
void audioMusicStopAll(float fadeSec = 1.0f);

void audioMusicSetMasterVolume(float volume);
float audioMusicMasterVolume();
