// sfx.c - retro sound effects made from simple waves when the game starts (no sound files needed).
#include "r36_internal.h"

#include <stdlib.h>

#define SAMPLE_RATE 22050
#define VOICES 4   // copies of each sound, so the same effect can overlap itself

static Sound sounds[R36_SFX_COUNT][VOICES];
static int nextVoice[R36_SFX_COUNT];
static bool ready;

static unsigned int seed = 12345;
static float Noise(void) {
    seed = seed * 1664525u + 1013904223u;
    return ((seed >> 9) & 0xFFFF) / 32767.5f - 1.0f;
}

static float Square(float phase) { return (phase - floorf(phase)) < 0.5f ? 1.0f : -1.0f; }
static float Saw(float phase) { return 2.0f * (phase - floorf(phase)) - 1.0f; }

// Frequency glide from f0 to f1 (exponential, sounds natural).
static float Glide(float f0, float f1, float t, float dur) { return f0 * powf(f1 / f0, fminf(t / dur, 1.0f)); }

static float Envelope(float t, float dur) {
    float attack = 0.004f;
    if (t < attack) return t / attack;
    return fmaxf(0.0f, 1.0f - (t - attack) / (dur - attack));
}

static float SampleAt(R36Sfx sfx, float t, float dur, float *phase, float *lp) {
    float f = 440, s = 0;
    switch (sfx) {
        case R36_SFX_COIN:
            f = t < 0.07f ? 988 : 1319;
            *phase += f / SAMPLE_RATE;
            s = Square(*phase) * 0.6f;
            break;
        case R36_SFX_JUMP:
            f = Glide(260, 720, t, 0.22f);
            *phase += f / SAMPLE_RATE;
            s = Square(*phase) * 0.55f;
            break;
        case R36_SFX_HIT:
            f = Glide(220, 70, t, dur);
            *phase += f / SAMPLE_RATE;
            s = Square(*phase) * 0.45f + Noise() * 0.45f;
            break;
        case R36_SFX_EXPLOSION: {
            float cutoff = 0.25f * (1.0f - t / dur) + 0.02f;  // low-pass that closes over time
            *lp += (Noise() - *lp) * cutoff;
            s = *lp * 2.2f;
            break;
        }
        case R36_SFX_POWERUP: {
            static const float notes[] = {523, 659, 784, 1047, 659, 784, 1047, 1319};
            int step = (int)(t / 0.06f);
            f = notes[step % 8] * (1.0f + 0.01f * sinf(t * 60));
            *phase += f / SAMPLE_RATE;
            s = Square(*phase) * 0.5f;
            break;
        }
        case R36_SFX_BLIP:
            *phase += 1047.0f / SAMPLE_RATE;
            s = Square(*phase) * 0.5f;
            break;
        case R36_SFX_LASER:
            f = Glide(1400, 180, t, dur);
            *phase += f / SAMPLE_RATE;
            s = Saw(*phase) * 0.55f;
            break;
        default: break;
    }
    return s * Envelope(t, dur);
}

static const float DURATION[R36_SFX_COUNT] = {
    [R36_SFX_COIN] = 0.35f, [R36_SFX_JUMP] = 0.25f, [R36_SFX_HIT] = 0.18f, [R36_SFX_EXPLOSION] = 0.7f,
    [R36_SFX_POWERUP] = 0.5f, [R36_SFX_BLIP] = 0.06f, [R36_SFX_LASER] = 0.22f,
};

void R36SfxInit(void) {
    if (!IsAudioDeviceReady()) return;
    for (int i = 0; i < R36_SFX_COUNT; i++) {
        float dur = DURATION[i];
        int frames = (int)(dur * SAMPLE_RATE);
        short *data = (short *)MemAlloc(frames * sizeof(short));
        float phase = 0, lp = 0;
        for (int n = 0; n < frames; n++) {
            float s = SampleAt((R36Sfx)i, (float)n / SAMPLE_RATE, dur, &phase, &lp) * 0.35f;
            data[n] = (short)(Clamp(s, -1.0f, 1.0f) * 32767);
        }
        Wave wave = {.frameCount = (unsigned)frames, .sampleRate = SAMPLE_RATE, .sampleSize = 16, .channels = 1,
                     .data = data};
        sounds[i][0] = LoadSoundFromWave(wave);
        for (int v = 1; v < VOICES; v++) sounds[i][v] = LoadSoundAlias(sounds[i][0]);
        UnloadWave(wave);
    }
    ready = true;
}

void R36SfxClose(void) {
    if (!ready) return;
    for (int i = 0; i < R36_SFX_COUNT; i++) {
        for (int v = 1; v < VOICES; v++) UnloadSoundAlias(sounds[i][v]);
        UnloadSound(sounds[i][0]);
    }
    ready = false;
}

void R36PlaySfxPitch(R36Sfx sfx, float pitch) {
    if (!ready || sfx < 0 || sfx >= R36_SFX_COUNT) return;
    Sound s = sounds[sfx][nextVoice[sfx]];
    nextVoice[sfx] = (nextVoice[sfx] + 1) % VOICES;
    SetSoundPitch(s, pitch > 0 ? pitch : 1.0f);
    PlaySound(s);
}

void R36PlaySfx(R36Sfx sfx) { R36PlaySfxPitch(sfx, 1.0f); }
