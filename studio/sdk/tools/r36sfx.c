// r36sfx - the laptop side of `r36 sound`: checks a recipe file, renders sounds to WAV, and draws a sound as a
// picture (waveform and pitch over time) so an agent, who cannot listen, can see what it made. Uses the same
// synthesizer as the games (sdk/src/synth.c), so what it renders is what the game plays.
//
//   r36sfx check <file>                  errors and warnings; the sounds with their lengths
//   r36sfx names <file>                  one sound name per line
//   r36sfx wav <file> <sound> <out.wav>
//   r36sfx png <file> <sound> <out.png>  the picture, and a description (length, loudness, pitch) on stdout
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "synth.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_ASSERT(x)
#include "stb_image_write.h"

static char *ReadFile(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc((size_t)n + 1);
    if (text && fread(text, 1, (size_t)n, f) != (size_t)n) n = 0;
    if (text) text[n] = 0;
    fclose(f);
    return text;
}

static SynthBank *Load(const char *path, int quiet) {
    char *text = ReadFile(path);
    if (!text) { fprintf(stderr, "cannot read %s\n", path); exit(2); }
    static char errors[16384];
    SynthBank *bank = SynthLoad(text, errors, sizeof errors);
    free(text);
    if (errors[0] && (!quiet || !bank)) fprintf(stderr, "%s", errors);
    if (!bank) { fprintf(stderr, "%s has errors\n", path); exit(1); }
    return bank;
}

static int Find(const SynthBank *bank, const char *name) {
    int i = SynthFind(bank, name);
    if (i < 0) {
        fprintf(stderr, "no sound called [%s]; the sounds are:", name);
        for (int k = 0; k < SynthCount(bank); k++) fprintf(stderr, " %s", SynthName(bank, k));
        fprintf(stderr, "\n");
        exit(1);
    }
    return i;
}

static void Put16(FILE *f, int v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }
static void Put32(FILE *f, long v) { Put16(f, (int)(v & 0xFFFF)); Put16(f, (int)((v >> 16) & 0xFFFF)); }

static int WriteWav(const char *path, const float *s, int frames) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    fwrite("RIFF", 1, 4, f); Put32(f, 36 + frames * 2L); fwrite("WAVEfmt ", 1, 8, f);
    Put32(f, 16); Put16(f, 1); Put16(f, 1); Put32(f, SYNTH_RATE); Put32(f, SYNTH_RATE * 2L); Put16(f, 2); Put16(f, 16);
    fwrite("data", 1, 4, f); Put32(f, frames * 2L);
    for (int n = 0; n < frames; n++) {
        float x = s[n] < -1 ? -1 : s[n] > 1 ? 1 : s[n];
        Put16(f, (int)lrintf(x * 32767));
    }
    fclose(f);
    return 1;
}

// --- picture
#define W 1000
#define H 520
#define WAVE_TOP 24
#define WAVE_H 180
#define SPEC_TOP 236
#define SPEC_H 260
#define F_LOW 55.0f
#define F_HIGH 14080.0f

static unsigned char img[H][W][3];

static void Pixel(int x, int y, int r, int g, int b) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    img[y][x][0] = (unsigned char)r; img[y][x][1] = (unsigned char)g; img[y][x][2] = (unsigned char)b;
}

// A 3x5 font for labels: digits, '.', 's', 'C', and a few letters.
static const char *Glyph(char c) {
    switch (c) {
        case '0': return "111101101101111"; case '1': return "010110010010111"; case '2': return "111001111100111";
        case '3': return "111001111001111"; case '4': return "101101111001001"; case '5': return "111100111001111";
        case '6': return "111100111101111"; case '7': return "111001010010010"; case '8': return "111101111101111";
        case '9': return "111101111001111"; case '.': return "000000000000010"; case 's': return "000011010001110";
        case 'C': return "011100100100011"; case 'H': return "101101111101101"; case 'z': return "000111001010111";
        case 'k': return "100101110101101"; default: return "000000000000000";
    }
}

static void Text(int x, int y, const char *s, int r, int g, int b) {
    for (; *s; s++, x += 8) {
        const char *gl = Glyph(*s);
        for (int i = 0; i < 15; i++)
            if (gl[i] == '1')
                for (int dy = 0; dy < 2; dy++)
                    for (int dx = 0; dx < 2; dx++) Pixel(x + (i % 3) * 2 + dx, y + (i / 3) * 2 + dy, r, g, b);
    }
}

static float RowFreq(int row) { return F_LOW * powf(F_HIGH / F_LOW, 1.0f - (float)row / (SPEC_H - 1)); }

static void NoteName(float hz, char *out, size_t size) {
    static const char *NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    int midi = (int)lrintf(69 + 12 * log2f(hz / 440.0f));
    snprintf(out, size, "%s%d", NAMES[((midi % 12) + 12) % 12], midi / 12 - 1);
}

static void Heat(float v, int *r, int *g, int *b) {   // 0..1: black, purple, orange, yellow
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    *r = (int)(255 * fminf(1, v * 1.6f));
    *g = (int)(255 * fmaxf(0, v * 1.4f - 0.45f));
    *b = (int)(255 * (v < 0.35f ? v * 2.2f : fmaxf(0, 0.77f - (v - 0.35f) * 1.5f)));
}

static int Picture(const char *path, const char *name, const float *s, int frames) {
    float seconds = (float)frames / SYNTH_RATE;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) Pixel(x, y, 18, 20, 28);

    // time grid: a line every 0.1 s (brighter every 0.5 s), labelled
    float step = seconds > 2.5f ? 0.5f : 0.1f;
    for (float t = 0; t <= seconds + 1e-4f; t += step) {
        int x = (int)(t / seconds * (W - 1));
        int major = fmodf(t + 1e-4f, step * 5) < 2e-4f || step == 0.5f;
        for (int y = WAVE_TOP; y < SPEC_TOP + SPEC_H; y++) Pixel(x, y, major ? 70 : 42, major ? 74 : 45, major ? 90 : 58);
        char label[16];
        snprintf(label, sizeof label, "%.1fs", t);
        if (x < W - 40) Text(x + 3, SPEC_TOP + SPEC_H + 8, label, 150, 155, 170);
    }

    // waveform: min and max of each column
    int mid = WAVE_TOP + WAVE_H / 2;
    for (int x = 0; x < W; x++) Pixel(x, mid, 60, 64, 80);
    for (int x = 0; x < W; x++) {
        int a = (int)((long)x * frames / W), b = (int)((long)(x + 1) * frames / W);
        float lo = 0, hi = 0;
        for (int n = a; n < b && n < frames; n++) { lo = fminf(lo, s[n]); hi = fmaxf(hi, s[n]); }
        int y0 = mid - (int)(hi * WAVE_H / 2), y1 = mid - (int)(lo * WAVE_H / 2);
        for (int y = y0; y <= y1; y++) Pixel(x, y, 90, 210, 200);
    }

    // spectrogram: log frequency, a Hann window of 2048 samples per column
    enum { WIN = 2048 };
    static float window[WIN];
    for (int i = 0; i < WIN; i++) window[i] = 0.5f - 0.5f * cosf(6.2831853f * i / (WIN - 1));
    static float mag[W][SPEC_H];
    float top = 1e-9f;
    for (int x = 0; x < W; x++) {
        int centre = (int)((x + 0.5f) / W * frames);
        for (int row = 0; row < SPEC_H; row++) {
            float w = 6.2831853f * RowFreq(row) / SYNTH_RATE, c = 2 * cosf(w), s1 = 0, s2 = 0;
            for (int i = 0; i < WIN; i++) {   // Goertzel
                int n = centre - WIN / 2 + i;
                float v = (n >= 0 && n < frames ? s[n] : 0) * window[i];
                float s0 = v + c * s1 - s2;
                s2 = s1;
                s1 = s0;
            }
            float m = sqrtf(fmaxf(0, s1 * s1 + s2 * s2 - c * s1 * s2));
            mag[x][row] = m;
            top = fmaxf(top, m);
        }
    }
    for (int x = 0; x < W; x++)
        for (int row = 0; row < SPEC_H; row++) {
            float db = 20 * log10f(mag[x][row] / top + 1e-9f);   // 0 dB at the loudest, -60 dB black
            int r, g, b;
            Heat((db + 60) / 60, &r, &g, &b);
            Pixel(x, SPEC_TOP + row, r, g, b);
        }
    // a faint line at every C, labelled
    for (int octave = 2; octave <= 9; octave++) {
        float hz = 440.0f * powf(2.0f, (12 * (octave + 1) - 69) / 12.0f);
        if (hz < F_LOW || hz > F_HIGH) continue;
        int row = (int)lrintf((1.0f - logf(hz / F_LOW) / logf(F_HIGH / F_LOW)) * (SPEC_H - 1));
        for (int x = 0; x < W; x += 3) Pixel(x, SPEC_TOP + row, 120, 120, 140);
        char label[8];
        snprintf(label, sizeof label, "C%d", octave);
        Text(4, SPEC_TOP + row - 12, label, 200, 200, 215);
    }
    (void)name;
    return stbi_write_png(path, W, H, 3, img, W * 3);
}

// --- description: what the picture shows, in words
static void Describe(const char *name, const float *s, int frames) {
    float seconds = (float)frames / SYNTH_RATE, peak = 0;
    for (int n = 0; n < frames; n++) peak = fmaxf(peak, fabsf(s[n]));
    // loudness in 10 ms steps
    int steps = frames / 441 + 1, loudest = 0;
    float *rms = calloc((size_t)steps, sizeof(float));
    for (int k = 0; k < steps; k++) {
        double sum = 0;
        int a = k * 441, b = a + 441 > frames ? frames : a + 441;
        for (int n = a; n < b; n++) sum += s[n] * s[n];
        rms[k] = b > a ? (float)sqrt(sum / (b - a)) : 0;
        if (rms[k] > rms[loudest]) loudest = k;
    }
    int start = 0, end = steps - 1;
    while (start < steps - 1 && rms[start] < rms[loudest] * 0.1f) start++;
    while (end > 0 && rms[end] < rms[loudest] * 0.01f) end--;
    printf("[%s] %.2f s long (audible for %.2f s), peak %.2f%s, loudest at %.2f s (reaches it %.3f s after it starts)\n",
           name, seconds, (end - start + 1) * 0.01f, peak, peak > 0.99f ? " (rounded off: too loud)" : "",
           loudest * 0.01f, (loudest - start) * 0.01f);
    // pitch: the strongest frequency at a few moments
    printf("pitch:");
    for (int k = 0; k < 5; k++) {
        float t = (start + (end - start) * (0.05f + 0.225f * k)) * 0.01f;
        int centre = (int)(t * SYNTH_RATE), best = 0;
        float bestMag = 0, sumMag = 0;
        for (int row = 0; row < SPEC_H; row += 2) {
            float w = 6.2831853f * RowFreq(row) / SYNTH_RATE, c = 2 * cosf(w), s1 = 0, s2 = 0;
            for (int i = 0; i < 2048; i++) {
                int n = centre - 1024 + i;
                float hann = 0.5f - 0.5f * cosf(6.2831853f * i / 2047);
                float s0 = (n >= 0 && n < frames ? s[n] : 0) * hann + c * s1 - s2;
                s2 = s1;
                s1 = s0;
            }
            float m = sqrtf(fmaxf(0, s1 * s1 + s2 * s2 - c * s1 * s2));
            sumMag += m;
            if (m > bestMag) { bestMag = m; best = row; }
        }
        char note[16];
        NoteName(RowFreq(best), note, sizeof note);
        int noisy = bestMag < 6 * sumMag / (SPEC_H / 2);
        printf("  %.2fs %s (%.0f Hz)%s", t, noisy ? "noise" : note, RowFreq(best), noisy ? "" : "");
    }
    printf("\n");
    free(rms);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: r36sfx check|names <file> | wav <file> <sound> <out.wav> | png <file> <sound> <out.png>\n");
        return 2;
    }
    const char *cmd = argv[1], *file = argv[2];
    if (strcmp(cmd, "check") == 0) {
        SynthBank *bank = Load(file, 0);
        printf("%s: palette \"%s\", %d sounds\n", file, SynthPaletteName(bank), SynthCount(bank));
        for (int i = 0; i < SynthCount(bank); i++) {
            float *s;
            int frames = SynthRender(bank, i, &s);
            printf("  %-20s %.2f s\n", SynthName(bank, i), (float)frames / SYNTH_RATE);
            free(s);
        }
        return 0;
    }
    if (strcmp(cmd, "names") == 0) {
        SynthBank *bank = Load(file, 1);
        for (int i = 0; i < SynthCount(bank); i++) printf("%s\n", SynthName(bank, i));
        return 0;
    }
    if ((strcmp(cmd, "wav") == 0 || strcmp(cmd, "png") == 0) && argc == 5) {
        SynthBank *bank = Load(file, 1);
        int i = Find(bank, argv[3]);
        float *s;
        int frames = SynthRender(bank, i, &s);
        if (cmd[0] == 'w') {
            if (!WriteWav(argv[4], s, frames)) { fprintf(stderr, "cannot write %s\n", argv[4]); return 1; }
            printf("%.2f\n", (float)frames / SYNTH_RATE);   // the length, for `r36 sound play`
        } else {
            if (!Picture(argv[4], argv[3], s, frames)) { fprintf(stderr, "cannot write %s\n", argv[4]); return 1; }
            Describe(argv[3], s, frames);
        }
        free(s);
        return 0;
    }
    fprintf(stderr, "usage: r36sfx check|names <file> | wav <file> <sound> <out.wav> | png <file> <sound> <out.png>\n");
    return 2;
}
