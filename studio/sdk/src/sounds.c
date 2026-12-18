// sounds.c - the game's sound recipes (assets/sounds.ini, see docs/sound.md), made into sounds when the game starts.
#include "r36_internal.h"
#include "synth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOICES 4   // copies of each sound, so it can overlap itself

static SynthBank *bank;
static Sound (*voices)[VOICES];
static int *nextVoice;
static char loadedPath[256];
static unsigned rng = 2463534242u;
static char unknown[16][32];
static int unknownCount;
static Sound audition;
static bool auditionLoaded;

static float Random01(void) {   // own generator: playing sounds does not change the game's GetRandomValue()
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (rng & 0xFFFFFF) / 16777215.0f;
}

static void Unload(void) {
    if (!bank) return;
    for (int i = 0; i < SynthCount(bank); i++) {
        for (int v = 1; v < VOICES; v++) UnloadSoundAlias(voices[i][v]);
        UnloadSound(voices[i][0]);
    }
    free(voices);
    free(nextVoice);
    SynthFree(bank);
    bank = NULL;
    voices = NULL;
    nextVoice = NULL;
}

bool R36LoadSounds(const char *file) {
    char path[sizeof loadedPath];   // a copy: reloading passes loadedPath itself
    snprintf(path, sizeof path, "%s", file);
    char *text = LoadFileText(path);
    if (!text) {
        R36Log("sounds: cannot read %s", path);
        return false;
    }
    char errors[4096];
    SynthBank *loaded = SynthLoad(text, errors, sizeof errors);
    UnloadFileText(text);
    for (char *save = NULL, *line = strtok_r(errors, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
        R36Log("sounds: %s: %s", path, line);
    if (!loaded) {
        R36Log("sounds: %s has errors, %s", path, bank ? "kept the sounds loaded before" : "no sounds loaded");
        return false;
    }
    snprintf(loadedPath, sizeof loadedPath, "%s", path);
    if (!IsAudioDeviceReady()) {   // still check the file, so errors show up in the log
        SynthFree(loaded);
        return true;
    }
    Unload();
    int count = SynthCount(loaded);
    voices = calloc((size_t)(count ? count : 1), sizeof *voices);
    nextVoice = calloc((size_t)(count ? count : 1), sizeof *nextVoice);
    for (int i = 0; i < count; i++) {
        float *samples;
        int frames = SynthRender(loaded, i, &samples);
        short *data = (short *)MemAlloc((unsigned)(frames ? frames : 1) * sizeof(short));
        for (int n = 0; n < frames; n++) data[n] = (short)(Clamp(samples[n], -1.0f, 1.0f) * 32767);
        free(samples);
        Wave wave = {.frameCount = (unsigned)frames, .sampleRate = SYNTH_RATE, .sampleSize = 16, .channels = 1, .data = data};
        voices[i][0] = LoadSoundFromWave(wave);
        for (int v = 1; v < VOICES; v++) voices[i][v] = LoadSoundAlias(voices[i][0]);
        UnloadWave(wave);
    }
    bank = loaded;
    unknownCount = 0;
    R36Log("sounds: %d from %s (palette \"%s\")", count, path, SynthPaletteName(bank));
    return true;
}

void R36SoundsInit(void) {
    if (FileExists("assets/sounds.ini")) R36LoadSounds("assets/sounds.ini");
}

void R36SoundsReload(void) {
    if (loadedPath[0]) R36LoadSounds(loadedPath);
    else R36SoundsInit();
}

void R36SoundsClose(void) {
    Unload();
    if (auditionLoaded) UnloadSound(audition);
    auditionLoaded = false;
}

void R36PlaySoundPitch(const char *name, float pitch) {
    int i = SynthFind(bank, name);
    if (i < 0) {
        if (!name) { R36Log("sounds: R36PlaySound(NULL)"); return; }
        if (!IsAudioDeviceReady()) return;
        for (int k = 0; k < unknownCount; k++)
            if (strcmp(unknown[k], name) == 0) return;
        if (unknownCount < 16) snprintf(unknown[unknownCount++], sizeof unknown[0], "%s", name);
        R36Log("sounds: no sound called '%s'%s", name, bank ? "" : " (no assets/sounds.ini loaded)");
        return;
    }
    float vary = SynthVary(bank, i);
    if (vary > 0) pitch *= powf(2.0f, (Random01() * 2 - 1) * vary / 12.0f);
    Sound s = voices[i][nextVoice[i]];
    nextVoice[i] = (nextVoice[i] + 1) % VOICES;
    SetSoundPitch(s, pitch > 0 ? pitch : 1.0f);
    PlaySound(s);
}

void R36PlaySound(const char *name) { R36PlaySoundPitch(name, 1.0f); }

bool R36HasSound(const char *name) { return SynthFind(bank, name) >= 0; }

void R36PlayAudition(const char *wavPath) {   // `r36 sound play --console`: a WAV made on the laptop
    if (!IsAudioDeviceReady()) return;
    if (auditionLoaded) UnloadSound(audition);
    audition = LoadSound(wavPath);
    auditionLoaded = IsSoundValid(audition);
    if (auditionLoaded) PlaySound(audition);
    else R36Log("sounds: cannot play %s", wavPath);
}
