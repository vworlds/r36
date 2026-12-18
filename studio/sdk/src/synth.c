// synth.c - sound recipes to samples (see synth.h and docs/sound.md). Plain C99, no raylib.
#include "synth.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SOUNDS 128
#define MAX_ARP 16
#define MAX_LAYERS 4
#define NAME_LEN 32
#define LONGEST 5.0f   // seconds

enum { WAVE_SQUARE, WAVE_TRIANGLE, WAVE_SINE, WAVE_SAW, WAVE_NOISE };
static const char *WAVES[] = {"square", "triangle", "sine", "saw", "noise"};

typedef struct Sound {
    char name[NAME_LEN];
    char about[160];
    int line;
    int wave;
    float duty;
    float note;             // Hz
    float to;               // Hz, or semitones from `note` (toMode)
    int toMode;             // 0: no slide, 1: Hz, 2: semitones
    float arp[MAX_ARP];
    int arpCount;
    float arpStep;
    float vibrato, vibratoRate;
    float noise;
    float attack, hold, release, punch;
    float volume;
    float lowpass, lowpassTo, resonance, highpass;
    float bits, crush;
    float echo, echoMix;
    float repeat, repeatEvery, repeatVolume;
    float delay, vary;
    char layers[MAX_LAYERS][NAME_LEN];
    int layerCount;
    int layerIndex[MAX_LAYERS];
} Sound;

struct SynthBank {
    char palette[64];
    char paletteAbout[160];
    Sound sounds[MAX_SOUNDS];
    // What SynthLoad's warning pass rendered; SynthRender takes it (one render per sound). All of a pack is held until
    // played or freed: fine for real packs, at most ~110 MB with the limits' worst case (128 sounds of 5 s).
    float *rawCache[MAX_SOUNDS];
    int rawFrames[MAX_SOUNDS];
    int count;
};

// --- the keys a section can have
typedef enum { K_NUM, K_NOTE, K_TO, K_WAVE, K_ARP, K_LAYER, K_TEXT } KeyType;
typedef struct Key {
    const char *name;
    KeyType type;
    size_t offset;
    float min, max;
} Key;

#define NUM(n, field, lo, hi) {n, K_NUM, offsetof(Sound, field), lo, hi}
static const Key KEYS[] = {
    {"wave", K_WAVE, offsetof(Sound, wave), 0, 0},
    NUM("duty", duty, 0.05f, 0.95f),
    {"note", K_NOTE, offsetof(Sound, note), 20, 12000},
    {"to", K_TO, offsetof(Sound, to), 20, 12000},
    {"arp", K_ARP, 0, -48, 48},
    NUM("arp_step", arpStep, 0.005f, 1),
    NUM("vibrato", vibrato, 0, 12),
    NUM("vibrato_rate", vibratoRate, 0, 60),
    NUM("noise", noise, 0, 1),
    NUM("attack", attack, 0, 2),
    NUM("hold", hold, 0, 3),
    NUM("release", release, 0, 3),
    NUM("punch", punch, 0, 2),
    NUM("volume", volume, 0, 2),
    NUM("lowpass", lowpass, 0, 20000),
    NUM("lowpass_to", lowpassTo, 0, 20000),
    NUM("resonance", resonance, 0, 0.95f),
    NUM("highpass", highpass, 0, 10000),
    NUM("bits", bits, 0, 16),
    NUM("crush", crush, 0, 44100),
    NUM("echo", echo, 0, 1),
    NUM("echo_mix", echoMix, 0, 0.9f),
    NUM("repeat", repeat, 1, 16),
    NUM("repeat_every", repeatEvery, 0.01f, 2),
    NUM("repeat_volume", repeatVolume, 0, 1),
    NUM("delay", delay, 0, 2),
    NUM("vary", vary, 0, 12),
    {"layer", K_LAYER, 0, 0, 0},
    {"about", K_TEXT, 0, 0, 0},
    {"name", K_TEXT, 0, 0, 0},
};
#define KEY_COUNT ((int)(sizeof KEYS / sizeof KEYS[0]))

static const Sound DEFAULTS = {
    .wave = WAVE_SQUARE, .duty = 0.5f, .note = 523.25f, .arpStep = 0.07f, .vibratoRate = 6,
    .attack = 0.005f, .hold = 0.05f, .release = 0.2f, .volume = 0.5f,
    .echoMix = 0.35f, .repeat = 1, .repeatEvery = 0.1f, .repeatVolume = 0.7f,
};

// --- errors
typedef struct Report {
    char *out;
    int size, used, errors;
} Report;

static void Add(Report *r, int isError, int line, const char *fmt, ...) {
    if (isError) r->errors++;
    if (!r->out || r->used >= r->size - 1) return;
    int n = line > 0 ? snprintf(r->out + r->used, r->size - r->used, "line %d: %s", line, isError ? "" : "warning: ")
                     : snprintf(r->out + r->used, r->size - r->used, "%s", isError ? "" : "warning: ");
    if (n > 0) r->used = r->used + n < r->size ? r->used + n : r->size - 1;
    va_list ap;
    va_start(ap, fmt);
    n = vsnprintf(r->out + r->used, r->size - r->used, fmt, ap);
    va_end(ap);
    if (n > 0) r->used = r->used + n < r->size ? r->used + n : r->size - 1;
    if (r->used < r->size - 1) r->out[r->used++] = '\n';
    r->out[r->used] = 0;
}

// --- values
static char *Trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

static int ParseFloat(const char *s, float *out) {
    char *end;
    double v = strtod(s, &end);
    if (end == s) return 0;
    while (isspace((unsigned char)*end)) end++;
    if (*end) return 0;
    *out = (float)v;
    return 1;
}

// "A4", "C#5", "Eb3" or a frequency in Hz ("440").
static int ParseNote(const char *s, float *hz) {
    if (ParseFloat(s, hz)) return 1;
    static const int SEMI[] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
    char c = (char)toupper((unsigned char)s[0]);
    if (c < 'A' || c > 'G') return 0;
    int semi = SEMI[c - 'A'], i = 1;
    if (s[i] == '#') { semi++; i++; }
    else if (s[i] == 'b') { semi--; i++; }
    char *end;
    long octave = strtol(s + i, &end, 10);
    if (end == s + i || *end || octave < 0 || octave > 9) return 0;
    int midi = 12 * ((int)octave + 1) + semi;
    *hz = 440.0f * powf(2.0f, (midi - 69) / 12.0f);
    return 1;
}

static int ValidName(const char *s) {
    if (!*s || strlen(s) >= NAME_LEN) return 0;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && *s != '_' && *s != '-' && *s != '.') return 0;
    return 1;
}

static void SetKey(Report *r, int line, Sound *s, int isPalette, SynthBank *bank, const char *key, char *value) {
    const Key *k = NULL;
    for (int i = 0; i < KEY_COUNT; i++)
        if (strcmp(KEYS[i].name, key) == 0) k = &KEYS[i];
    if (!k) {
        char all[512] = {0};
        for (int i = 0; i < KEY_COUNT; i++) {
            strncat(all, KEYS[i].name, sizeof all - strlen(all) - 1);
            if (i < KEY_COUNT - 1) strncat(all, ", ", sizeof all - strlen(all) - 1);
        }
        Add(r, 1, line, "unknown key '%s' (keys: %s)", key, all);
        return;
    }
    float v;
    switch (k->type) {
        case K_TEXT:
            if (strcmp(key, "about") == 0) {
                snprintf(isPalette ? bank->paletteAbout : s->about, sizeof s->about, "%s", value);
                return;
            }
            if (strcmp(key, "name") == 0) {
                if (!isPalette) { Add(r, 1, line, "'name' belongs in [palette] (a sound's name is its [section])"); return; }
                snprintf(bank->palette, sizeof bank->palette, "%s", value);
            }
            return;
        case K_WAVE:
            for (int i = 0; i < 5; i++)
                if (strcmp(value, WAVES[i]) == 0) { s->wave = i; return; }
            Add(r, 1, line, "wave '%s' is not one of: square, triangle, sine, saw, noise", value);
            return;
        case K_NOTE:
            if (!ParseNote(value, &v) || v < k->min || v > k->max) {
                Add(r, 1, line, "note '%s': use a note like C5, F#4, Bb3 or a frequency in Hz (20 to 12000)", value);
                return;
            }
            s->note = v;
            return;
        case K_TO:
            if (strcmp(value, "none") == 0) { s->toMode = 0; return; }
            if ((value[0] == '+' || value[0] == '-') && ParseFloat(value, &v)) {
                if (v < -48 || v > 48) { Add(r, 1, line, "to '%s': at most 48 semitones up or down", value); return; }
                s->to = v;
                s->toMode = 2;
                return;
            }
            if (!ParseNote(value, &v) || v < k->min || v > k->max) {
                Add(r, 1, line, "to '%s': use a note (C6), a frequency in Hz, semitones from the note (+12, -7) or none", value);
                return;
            }
            s->to = v;
            s->toMode = 1;
            return;
        case K_ARP: {
            s->arpCount = 0;
            if (strcmp(value, "none") == 0) return;
            for (char *save = NULL, *tok = strtok_r(value, " ,", &save); tok; tok = strtok_r(NULL, " ,", &save)) {
                if (!ParseFloat(tok, &v) || v < k->min || v > k->max) {
                    Add(r, 1, line, "arp: '%s' is not semitones from the note (like 0 4 7 12)", tok);
                    return;
                }
                if (s->arpCount == MAX_ARP) { Add(r, 1, line, "arp: at most %d steps", MAX_ARP); return; }
                s->arp[s->arpCount++] = v;
            }
            return;
        }
        case K_LAYER: {
            if (isPalette) { Add(r, 1, line, "layer belongs in a sound, not in [palette]"); return; }
            s->layerCount = 0;
            for (char *save = NULL, *tok = strtok_r(value, " ,", &save); tok; tok = strtok_r(NULL, " ,", &save)) {
                if (s->layerCount == MAX_LAYERS) { Add(r, 1, line, "layer: at most %d sounds", MAX_LAYERS); return; }
                snprintf(s->layers[s->layerCount++], NAME_LEN, "%s", tok);
            }
            return;
        }
        case K_NUM:
            if (!ParseFloat(value, &v)) { Add(r, 1, line, "%s: '%s' is not a number", key, value); return; }
            if (v < k->min || v > k->max) {
                Add(r, 1, line, "%s = %g is out of range (%g to %g)", key, v, k->min, k->max);
                return;
            }
            *(float *)((char *)s + k->offset) = v;
            return;
    }
}

// --- rendering
static float VoiceLength(const Sound *s) { return s->attack + s->hold + s->release; }

static float Length(const SynthBank *bank, const Sound *s, int depth) {
    float len = s->delay + VoiceLength(s) + (s->repeat > 1 ? (floorf(s->repeat) - 1) * s->repeatEvery : 0);
    if (s->echo > 0 && s->echoMix > 0) len += fminf(s->echo * ceilf(logf(0.01f) / logf(s->echoMix)), 2.0f);
    if (depth < 4)
        for (int i = 0; i < s->layerCount; i++)
            if (s->layerIndex[i] >= 0) len = fmaxf(len, Length(bank, &bank->sounds[s->layerIndex[i]], depth + 1));
    return fminf(len, LONGEST);
}

typedef struct Rng { unsigned state; } Rng;
static float Random(Rng *g) {   // -1..1
    g->state = g->state * 1664525u + 1013904223u;
    return ((g->state >> 9) & 0xFFFF) / 32767.5f - 1.0f;
}

static float Envelope(const Sound *s, float t) {
    float e;
    if (t < s->attack) e = t / s->attack;
    else if (t < s->attack + s->hold) e = 1;
    else {
        float x = s->release > 0 ? (t - s->attack - s->hold) / s->release : 1;
        e = x >= 1 ? 0 : (1 - x) * (1 - x);
    }
    if (s->punch > 0) {   // extra loudness right after the attack, fading over the hold (or 50 ms)
        float span = s->hold > 0.05f ? s->hold : 0.05f, x = (t - s->attack) / span;
        if (x >= 0 && x < 1) e *= 1 + s->punch * (1 - x);
    }
    return e;
}

// One play of the sound's own voice (no delay, repeats, echo or layers), multiplied by its envelope.
static void RenderVoice(const Sound *s, float *out, int frames, unsigned seed) {
    Rng rng = {seed};
    float voice = VoiceLength(s), toHz = s->toMode == 2 ? s->note * powf(2.0f, s->to / 12.0f) : s->to;
    float phase = 0, noisePhase = 0, noiseValue = Random(&rng);
    float low = 0, band = 0, hpIn = 0, hpOut = 0, held = 0, holdPhase = 1;
    for (int n = 0; n < frames; n++) {
        float t = (float)n / SYNTH_RATE, u = voice > 0 ? t / voice : 0;
        float f = s->note;
        if (s->toMode) f = s->note * powf(toHz / s->note, u);
        if (s->arpCount) {
            int step = (int)(t / s->arpStep);
            f *= powf(2.0f, s->arp[step < s->arpCount ? step : s->arpCount - 1] / 12.0f);
        }
        if (s->vibrato > 0) f *= powf(2.0f, s->vibrato * sinf(6.2831853f * s->vibratoRate * t) / 12.0f);
        f = fminf(fmaxf(f, 20), 20000);

        phase += f / SYNTH_RATE;
        phase -= floorf(phase);
        float x;
        switch (s->wave) {
            case WAVE_SQUARE: {   // centred on zero (a thin pulse would start with a thump), peak 1
                float mean = 2 * s->duty - 1;
                x = ((phase < s->duty ? 1.0f : -1.0f) - mean) / (1 + fabsf(mean));
                break;
            }
            case WAVE_TRIANGLE: x = 4.0f * fabsf(phase - 0.5f) - 1.0f; break;
            case WAVE_SINE: x = sinf(6.2831853f * phase); break;
            case WAVE_SAW: x = 2.0f * phase - 1.0f; break;
            default:   // noise: a new random value twice per period, so `note` makes it deeper or hissier
                noisePhase += 2.0f * f / SYNTH_RATE;
                if (noisePhase >= 1) { noisePhase -= floorf(noisePhase); noiseValue = Random(&rng); }
                x = noiseValue;
                break;
        }
        if (s->noise > 0 && s->wave != WAVE_NOISE) x = x * (1 - s->noise) + Random(&rng) * s->noise;

        if (s->lowpass > 0) {   // state-variable low-pass, swept from lowpass to lowpass_to
            float cut = s->lowpassTo > 0 ? s->lowpass * powf(s->lowpassTo / s->lowpass, u) : s->lowpass;
            cut = fminf(cut, SYNTH_RATE / 6.5f);
            float k = 2.0f * sinf(3.14159265f * cut / SYNTH_RATE), damp = 1.4f * (1 - s->resonance) + 0.05f;
            low += k * band;
            float high = x - low - damp * band;
            band += k * high;
            x = low;
        }
        if (s->highpass > 0) {
            float rc = 1.0f / (6.2831853f * s->highpass), a = rc / (rc + 1.0f / SYNTH_RATE);
            hpOut = a * (hpOut + x - hpIn);
            hpIn = x;
            x = hpOut;
        }
        x *= Envelope(s, t);
        if (s->crush > 0) {   // fewer samples per second: sample and hold
            holdPhase += s->crush / SYNTH_RATE;
            if (holdPhase >= 1) { holdPhase -= floorf(holdPhase); held = x; }
            x = held;
        }
        if (s->bits >= 1) {
            float steps = powf(2.0f, s->bits - 1);
            x = roundf(x * steps) / steps;
        }
        out[n] = x;
    }
}

static void RenderInto(const SynthBank *bank, const Sound *s, float *out, int frames, int depth) {
    int voiceFrames = (int)(VoiceLength(s) * SYNTH_RATE) + 1;
    float *voice = calloc((size_t)voiceFrames, sizeof(float));
    if (!voice) return;
    RenderVoice(s, voice, voiceFrames, 12345u + (unsigned)(s - bank->sounds) * 7919u);

    float *own = calloc((size_t)frames, sizeof(float));
    if (!own) { free(voice); return; }
    int copies = (int)floorf(s->repeat);
    float level = 1;
    for (int k = 0; k < copies; k++, level *= s->repeatVolume) {
        int start = (int)((s->delay + k * s->repeatEvery) * SYNTH_RATE);
        for (int n = 0; n < voiceFrames && start + n < frames; n++) own[start + n] += voice[n] * level;
    }
    if (s->echo > 0 && s->echoMix > 0) {
        int d = (int)(s->echo * SYNTH_RATE);
        for (int n = d; n < frames; n++) own[n] += s->echoMix * own[n - d];
    }
    for (int n = 0; n < frames; n++) out[n] += own[n] * s->volume;
    free(own);
    free(voice);
    if (depth < 4)
        for (int i = 0; i < s->layerCount; i++)
            if (s->layerIndex[i] >= 0) RenderInto(bank, &bank->sounds[s->layerIndex[i]], out, frames, depth + 1);
}

static float SoftClip(float x) {   // unchanged up to 0.8, then rounds off towards 1
    float a = fabsf(x);
    if (a <= 0.8f) return x;
    float y = 0.8f + 0.2f * tanhf((a - 0.8f) / 0.2f);
    return x < 0 ? -y : y;
}

static int RenderRaw(const SynthBank *bank, int i, float **samples) {
    const Sound *s = &bank->sounds[i];
    int frames = (int)(Length(bank, s, 0) * SYNTH_RATE) + 1;
    *samples = calloc((size_t)frames, sizeof(float));
    if (!*samples) return 0;
    RenderInto(bank, s, *samples, frames, 0);
    return frames;
}

int SynthRender(const SynthBank *bank, int i, float **samples) {
    *samples = NULL;
    if (!bank || i < 0 || i >= bank->count) return 0;
    SynthBank *mut = (SynthBank *)bank;
    int frames;
    if (mut->rawCache[i]) {   // rendered by SynthLoad already: hand it over
        *samples = mut->rawCache[i];
        frames = mut->rawFrames[i];
        mut->rawCache[i] = NULL;
    } else {
        frames = RenderRaw(bank, i, samples);
    }
    for (int n = 0; n < frames; n++) (*samples)[n] = SoftClip((*samples)[n]);
    return frames;
}

// --- loading
static int LayerCycle(const SynthBank *bank, int i, int depth) {
    if (depth > MAX_SOUNDS) return 1;
    const Sound *s = &bank->sounds[i];
    for (int k = 0; k < s->layerCount; k++)
        if (s->layerIndex[k] >= 0 && LayerCycle(bank, s->layerIndex[k], depth + 1)) return 1;
    return 0;
}

SynthBank *SynthLoad(const char *text, char *errors, int errorsSize) {
    Report r = {errors, errorsSize, 0, 0};
    if (errors && errorsSize > 0) errors[0] = 0;
    SynthBank *bank = calloc(1, sizeof *bank);
    char *copy = strdup(text ? text : "");
    if (!bank || !copy) { free(bank); free(copy); return NULL; }

    Sound palette = DEFAULTS, *current = NULL;
    int inPalette = 0, line = 0;
    for (char *raw = copy, *next; raw; raw = next) {
        next = strchr(raw, '\n');
        if (next) *next++ = 0;
        line++;
        for (char *h = raw; *h; h++)   // a comment: # at the start or after a space (F#4 is a note)
            if (*h == '#' && (h == raw || isspace((unsigned char)h[-1]))) { *h = 0; break; }
        char *l = Trim(raw);
        if (!*l || *l == ';') continue;
        if (*l == '[') {
            char *close = strchr(l, ']');
            if (!close || Trim(close + 1)[0]) { Add(&r, 1, line, "a section looks like [name]"); current = NULL; continue; }
            *close = 0;
            char *name = Trim(l + 1);
            if (strcmp(name, "palette") == 0) {
                if (bank->count > 0) Add(&r, 1, line, "[palette] must come before the sounds (they start from it)");
                inPalette = 1;
                current = &palette;
                continue;
            }
            inPalette = 0;
            current = NULL;
            if (!ValidName(name)) {
                Add(&r, 1, line, "sound name '%s': use letters, digits, _ - . (at most %d)", name, NAME_LEN - 1);
                continue;
            }
            int dup = 0;
            for (int i = 0; i < bank->count; i++) dup |= strcmp(bank->sounds[i].name, name) == 0;
            if (dup) { Add(&r, 1, line, "there is already a sound called [%s]", name); continue; }
            if (bank->count == MAX_SOUNDS) { Add(&r, 1, line, "at most %d sounds per file", MAX_SOUNDS); continue; }
            current = &bank->sounds[bank->count++];
            *current = palette;
            current->layerCount = 0;
            current->about[0] = 0;
            snprintf(current->name, NAME_LEN, "%s", name);
            current->line = line;
            continue;
        }
        char *eq = strchr(l, '=');
        if (!eq) { Add(&r, 1, line, "expected key = value or [section]"); continue; }
        if (!current) {
            if (r.errors == 0) Add(&r, 1, line, "a key before any [section] (start with [palette] or [sound name])");
            continue;
        }
        *eq = 0;
        SetKey(&r, line, current, inPalette, bank, Trim(l), Trim(eq + 1));
    }
    free(copy);

    for (int i = 0; i < bank->count; i++) {   // layers by name
        Sound *s = &bank->sounds[i];
        for (int k = 0; k < s->layerCount; k++) {
            s->layerIndex[k] = SynthFind(bank, s->layers[k]);
            if (s->layerIndex[k] < 0) Add(&r, 1, s->line, "[%s] layers '%s', but there is no such sound", s->name, s->layers[k]);
        }
    }
    for (int i = 0; i < bank->count; i++)
        if (LayerCycle(bank, i, 0)) {
            Add(&r, 1, bank->sounds[i].line, "[%s]: its layers lead back to itself", bank->sounds[i].name);
            for (int k = 0; k < bank->sounds[i].layerCount; k++) bank->sounds[i].layerIndex[k] = -1;
        }
    if (r.errors) { free(bank); return NULL; }

    for (int i = 0; i < bank->count; i++) {   // warnings: clipping, silence, length
        const Sound *s = &bank->sounds[i];
        float *raw;
        int frames = RenderRaw(bank, i, &raw);
        float peak = 0;
        for (int n = 0; n < frames; n++) peak = fmaxf(peak, fabsf(raw[n]));
        bank->rawCache[i] = raw;   // kept for SynthRender, so each sound is rendered once
        bank->rawFrames[i] = frames;
        if (peak > 1.05f) Add(&r, 0, s->line, "[%s] is too loud (peak %.2f): it gets rounded off; lower its volume", s->name, peak);
        if (peak < 0.02f) Add(&r, 0, s->line, "[%s] is almost silent (peak %.3f)", s->name, peak);
        if (Length(bank, s, 0) >= LONGEST) Add(&r, 0, s->line, "[%s] is cut at %.0f s", s->name, LONGEST);
    }
    return bank;
}

void SynthFree(SynthBank *bank) {
    if (bank)
        for (int i = 0; i < bank->count; i++) free(bank->rawCache[i]);
    free(bank);
}
int SynthCount(const SynthBank *bank) { return bank ? bank->count : 0; }
const char *SynthName(const SynthBank *bank, int i) { return bank && i >= 0 && i < bank->count ? bank->sounds[i].name : ""; }
float SynthVary(const SynthBank *bank, int i) { return bank && i >= 0 && i < bank->count ? bank->sounds[i].vary : 0; }
const char *SynthPaletteName(const SynthBank *bank) { return bank ? bank->palette : ""; }
const char *SynthPaletteAbout(const SynthBank *bank) { return bank ? bank->paletteAbout : ""; }
int SynthIsLayer(const SynthBank *bank, int i) {
    if (!bank) return 0;
    for (int k = 0; k < bank->count; k++)
        for (int l = 0; l < bank->sounds[k].layerCount; l++)
            if (bank->sounds[k].layerIndex[l] == i) return 1;
    return 0;
}
const char *SynthAbout(const SynthBank *bank, int i) { return bank && i >= 0 && i < bank->count ? bank->sounds[i].about : ""; }

int SynthFind(const SynthBank *bank, const char *name) {
    if (!bank || !name) return -1;
    for (int i = 0; i < bank->count; i++)
        if (strcmp(bank->sounds[i].name, name) == 0) return i;
    return -1;
}
