// The sound board: listen to a game's sounds (assets/sounds.ini) and pick the ones you like.
// One row per sound; options named name.1, name.2, ... share a row; sounds only used as layers are not shown. Up/down: sound, left/right: option, A: play,
// X: play the row's options one after the other, Y: pick this option (saved to picks.txt for the agent).
// The file reloads by itself when it changes, so an agent can change a sound while the kid listens.
//
// R36_SOUNDS: the recipe file (default assets/sounds.ini, next to the board). Picks go to picks.txt next to the
// board (`r36 sound picks` reads them).
#include "r36.h"
#include "synth.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_ROWS 128
#define MAX_OPTIONS 9
#define WAVE_W 440

typedef struct Row {
    char name[32];                 // "fire" for fire.1 fire.2 fire.3
    int option[MAX_OPTIONS];       // sound indexes
    int count, chosen, picked;     // picked: -1 none
} Row;

static char file[512];
static SynthBank *bank;
static char error[256];
static Row rows[MAX_ROWS];
static int rowCount, selected, scroll;
static long fileStamp;
static double nextCheck, toastUntil;
static char toast[96];

static float waveLo[WAVE_W], waveHi[WAVE_W], waveSeconds, wavePeak;
static int waveSound = -1;

static int playing = -1;           // sound index
static double playStart;
static float playLength;
static int queueRow = -1, queueNext;   // X: the row's options in turn
static double queueAt;

static long Stamp(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return (long)st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000;
}

static float SoundLength(int i) {
    float *s;
    int n = SynthRender(bank, i, &s);
    free(s);
    return (float)n / SYNTH_RATE;
}

static void SavePicks(void) {
    FILE *f = fopen("picks.txt", "w");
    if (!f) return;
    fprintf(f, "# sound board picks for %s: sound = the option picked\n", file);
    for (int r = 0; r < rowCount; r++)
        if (rows[r].picked >= 0) fprintf(f, "%s = %s\n", rows[r].name, SynthName(bank, rows[r].option[rows[r].picked]));
    fclose(f);
}

static void LoadPicks(void) {   // picks made earlier for the same file
    FILE *f = fopen("picks.txt", "r");
    if (!f) return;
    char line[256], header[600];
    snprintf(header, sizeof header, "# sound board picks for %s:", file);
    if (!fgets(line, sizeof line, f) || strncmp(line, header, strlen(header)) != 0) { fclose(f); return; }
    while (fgets(line, sizeof line, f)) {
        char name[64], option[64];
        if (sscanf(line, "%63s = %63s", name, option) != 2) continue;
        for (int r = 0; r < rowCount; r++)
            if (strcmp(rows[r].name, name) == 0)
                for (int k = 0; k < rows[r].count; k++)
                    if (strcmp(SynthName(bank, rows[r].option[k]), option) == 0) rows[r].picked = k;
    }
    fclose(f);
}

// Rows from sound names: "fire.2" goes to row "fire" as option 2.
static void BuildRows(void) {
    char keep[32] = {0};
    int keepOption = 0;
    if (selected < rowCount) {
        snprintf(keep, sizeof keep, "%s", rows[selected].name);
        keepOption = rows[selected].chosen;
    }
    Row old[MAX_ROWS];
    int oldCount = rowCount;
    memcpy(old, rows, sizeof rows);
    rowCount = 0;
    for (int i = 0; i < SynthCount(bank); i++) {
        if (SynthIsLayer(bank, i)) continue;   // a part of other sounds, not a sound of its own
        const char *name = SynthName(bank, i), *dot = strrchr(name, '.');
        char base[32];
        int numbered = dot && dot[1] && strspn(dot + 1, "0123456789") == strlen(dot + 1);
        snprintf(base, sizeof base, "%.*s", numbered ? (int)(dot - name) : (int)strlen(name), name);
        Row *row = NULL;
        for (int r = 0; r < rowCount; r++)
            if (strcmp(rows[r].name, base) == 0) row = &rows[r];
        if (!row) {
            if (rowCount == MAX_ROWS) continue;
            row = &rows[rowCount++];
            memset(row, 0, sizeof *row);
            snprintf(row->name, sizeof row->name, "%s", base);
            row->picked = -1;
        }
        if (row->count < MAX_OPTIONS) row->option[row->count++] = i;
    }
    selected = 0;
    for (int r = 0; r < rowCount; r++) {   // keep the selection and picks across reloads
        for (int o = 0; o < oldCount; o++)
            if (strcmp(old[o].name, rows[r].name) == 0 && old[o].picked >= 0 && old[o].picked < rows[r].count)
                rows[r].picked = old[o].picked;
        if (keep[0] && strcmp(rows[r].name, keep) == 0) {
            selected = r;
            rows[r].chosen = keepOption < rows[r].count ? keepOption : 0;
        }
    }
    waveSound = -1;
}

static void Load(void) {
    fileStamp = Stamp(file);
    char *text = LoadFileText(file);
    if (!text) {
        snprintf(error, sizeof error, "cannot read %.200s", file);
        return;
    }
    char errors[4096];
    SynthBank *loaded = SynthLoad(text, errors, sizeof errors);
    UnloadFileText(text);
    if (!loaded) {   // keep what was loaded; show the first error
        errors[strcspn(errors, "\n")] = 0;
        snprintf(error, sizeof error, "%.200s", errors);
        return;
    }
    error[0] = 0;
    int first = bank == NULL;
    SynthFree(bank);
    bank = loaded;
    R36LoadSounds(file);
    BuildRows();
    if (first) LoadPicks();
    else {
        snprintf(toast, sizeof toast, "Reloaded");
        toastUntil = GetTime() + 1.5;
    }
}

static void Init(void) {
    const char *env = getenv("R36_SOUNDS");
    snprintf(file, sizeof file, "%s", env && *env ? env : "assets/sounds.ini");
    Load();
}

static void Play(int sound) {
    R36PlaySound(SynthName(bank, sound));
    playing = sound;
    playStart = GetTime();
    playLength = SoundLength(sound);
}

static void Update(float dt) {
    (void)dt;
    double now = GetTime();
    if (now >= nextCheck) {   // the file changed: reload it
        nextCheck = now + 0.5;
        long stamp = Stamp(file);
        if (stamp != fileStamp && stamp >= 0) Load();
    }
    if (!bank || rowCount == 0) return;
    Row *row = &rows[selected];
    if (R36ButtonPressed(R36_UP) && selected > 0) { selected--; queueRow = -1; }
    if (R36ButtonPressed(R36_DOWN) && selected < rowCount - 1) { selected++; queueRow = -1; }
    row = &rows[selected];
    if (R36ButtonPressed(R36_LEFT) && row->chosen > 0) { row->chosen--; queueRow = -1; Play(row->option[row->chosen]); }
    if (R36ButtonPressed(R36_RIGHT) && row->chosen < row->count - 1) { row->chosen++; queueRow = -1; Play(row->option[row->chosen]); }
    if (R36ButtonPressed(R36_A)) { queueRow = -1; Play(row->option[row->chosen]); }
    if (R36ButtonPressed(R36_X)) {   // every option of this sound, one after the other
        queueRow = selected;
        queueNext = 0;
        queueAt = now;
    }
    if (R36ButtonPressed(R36_Y)) {
        row->picked = row->picked == row->chosen ? -1 : row->chosen;
        SavePicks();
        snprintf(toast, sizeof toast, row->picked >= 0 ? "Picked %s" : "Unpicked %s", SynthName(bank, row->option[row->chosen]));
        toastUntil = now + 1.5;
    }
    if (queueRow >= 0 && now >= queueAt) {
        Row *q = &rows[queueRow];
        if (queueNext >= q->count) queueRow = -1;
        else {
            q->chosen = queueNext++;
            Play(q->option[q->chosen]);
            queueAt = now + playLength + 0.4;
        }
    }
    if (selected < scroll) scroll = selected;
    if (selected >= scroll + 11) scroll = selected - 10;
}

// --- drawing
static const Color COL_BG = {22, 24, 34, 255}, COL_PANEL = {34, 37, 52, 255}, COL_ACCENT = {96, 214, 200, 255},
                   COL_PICK = {255, 200, 70, 255}, COL_DIM = {150, 155, 175, 255};

static void Wrapped(const char *text, int x, int y, int width, int size, Color color, int maxLines) {
    char line[256] = "", word[128];
    int lines = 0;
    for (const char *p = text; lines < maxLines;) {
        while (*p == ' ') p++;
        int n = (int)strcspn(p, " ");
        snprintf(word, sizeof word, "%.*s", n, p);
        char next[256];
        snprintf(next, sizeof next, "%s%s%s", line, line[0] ? " " : "", word);
        if (n > 0 && line[0] && MeasureText(next, size) > width) {   // the word goes to the next line
            DrawText(line, x, y + lines++ * (size + 6), size, color);
            snprintf(line, sizeof line, "%s", word);
        } else {
            snprintf(line, sizeof line, "%s", next);
        }
        p += n;
        if (!*p) {
            if (line[0] && lines < maxLines) DrawText(line, x, y + lines * (size + 6), size, color);
            break;
        }
    }
}

static void MakeWave(int sound) {
    float *s;
    int n = SynthRender(bank, sound, &s);
    wavePeak = 0;
    for (int x = 0; x < WAVE_W; x++) {
        int a = (int)((long)x * n / WAVE_W), b = (int)((long)(x + 1) * n / WAVE_W);
        waveLo[x] = waveHi[x] = 0;
        for (int k = a; k < b && k < n; k++) {
            if (s[k] < waveLo[x]) waveLo[x] = s[k];
            if (s[k] > waveHi[x]) waveHi[x] = s[k];
        }
        if (-waveLo[x] > wavePeak) wavePeak = -waveLo[x];
        if (waveHi[x] > wavePeak) wavePeak = waveHi[x];
    }
    waveSeconds = (float)n / SYNTH_RATE;
    free(s);
    waveSound = sound;
}

static void Draw(void) {
    ClearBackground(COL_BG);
    double now = GetTime();
    DrawText("Sound Board", 30, 28, 32, RAYWHITE);
    if (bank) {
        const char *sub = TextFormat("%s - %s", SynthPaletteName(bank)[0] ? SynthPaletteName(bank) : "no palette", GetFileName(file));
        DrawText(sub, 32, 74, R36FitText(sub, 16, 960), COL_DIM);
    }
    if (error[0]) {
        DrawRectangle(0, 100, R36_SCREEN_WIDTH, 34, (Color){120, 30, 40, 255});
        const char *e = TextFormat("File error: %s", error);
        DrawText(e, 20, 109, R36FitText(e, 16, 990), RAYWHITE);
    }
    if (!bank || rowCount == 0) {
        DrawText(bank ? "The file has no sounds." : "No sounds loaded.", 30, 160, 16, RAYWHITE);
        return;
    }

    // the list: one row per sound, its options as numbered chips
    int top = 140, rowH = 42;
    for (int i = 0; i < 11 && scroll + i < rowCount; i++) {
        int r = scroll + i, y = top + i * rowH;
        Row *row = &rows[r];
        bool sel = r == selected;
        DrawRectangleRounded((Rectangle){24, (float)y, 500, rowH - 8.0f}, 0.25f, 6, sel ? COL_PANEL : (Color){28, 30, 42, 255});
        if (sel) DrawRectangleRoundedLinesEx((Rectangle){24, (float)y, 500, rowH - 8.0f}, 0.25f, 6, 2, COL_ACCENT);
        int chipsLeft = 500 - row->count * 44;
        DrawText(row->name, 40, y + 9, R36FitText(row->name, 16, chipsLeft - 52), sel ? RAYWHITE : COL_DIM);
        for (int k = 0; k < row->count; k++) {
            int cx = 500 - (row->count - k) * 44;
            Rectangle chip = {(float)cx, y + 5.0f, 38, rowH - 18.0f};   // 24 high
            bool isPlaying = playing == row->option[k] && now - playStart < playLength;
            Color fill = k == row->chosen ? (sel ? COL_ACCENT : (Color){70, 120, 115, 255}) : (Color){50, 54, 72, 255};
            if (isPlaying) fill = RAYWHITE;
            DrawRectangleRounded(chip, 0.3f, 6, fill);
            if (row->picked == k) DrawRectangleRoundedLinesEx(chip, 0.3f, 6, 3, COL_PICK);
            const char *label = row->count == 1 ? "-" : TextFormat("%d", k + 1);
            const char *dot = strrchr(SynthName(bank, row->option[k]), '.');
            if (row->count > 1 && dot) label = dot + 1;
            DrawText(label, cx + 19 - MeasureText(label, 16) / 2, y + 9, 16, k == row->chosen || isPlaying ? COL_BG : RAYWHITE);
        }
    }
    if (scroll > 0) R36DrawButtonGlyph(R36_UP, 262, top - 28, 8);
    if (scroll + 11 < rowCount) R36DrawButtonGlyph(R36_DOWN, 262, top + 11 * rowH - 6, 8);

    // the chosen option: name, about, length, the waveform
    Row *row = &rows[selected];
    int sound = row->option[row->chosen];
    if (waveSound != sound) MakeWave(sound);
    int px = 548, py = 146, pw = 452;
    DrawRectangleRounded((Rectangle){(float)px, (float)py, (float)pw, 492}, 0.04f, 6, COL_PANEL);
    DrawText(SynthName(bank, sound), px + 16, py + 18, R36FitText(SynthName(bank, sound), 24, pw - 32), RAYWHITE);
    if (row->count > 1) DrawText(TextFormat("option %d of %d", row->chosen + 1, row->count), px + 16, py + 56, 16, COL_DIM);
    if (row->picked >= 0) {
        const char *picked = TextFormat("picked: %s", SynthName(bank, row->option[row->picked]));
        DrawText(picked, px + 16, py + 80, R36FitText(picked, 16, pw - 32), COL_PICK);
    }
    const char *about = SynthAbout(bank, sound);
    Wrapped(about[0] ? about : "(no about)", px + 16, py + 110, pw - 32, 16, about[0] ? RAYWHITE : COL_DIM, 5);
    DrawText(TextFormat("%.2f s   peak %.2f", waveSeconds, wavePeak), px + 16, py + 226, 16, COL_DIM);
    int wy = py + 250, wh = 210, mid = wy + wh / 2;
    DrawRectangle(px + 6, wy, WAVE_W, wh, (Color){18, 20, 28, 255});
    DrawLine(px + 6, mid, px + 6 + WAVE_W, mid, (Color){60, 64, 80, 255});
    for (int x = 0; x < WAVE_W; x++)
        DrawLine(px + 6 + x, mid - (int)(waveHi[x] * wh / 2), px + 6 + x, mid - (int)(waveLo[x] * wh / 2) + 1, COL_ACCENT);
    if (playing == sound && now - playStart < playLength) {
        int x = px + 6 + (int)((now - playStart) / waveSeconds * WAVE_W);
        DrawRectangle(x, wy, 3, wh, RAYWHITE);
    }

    // controls
    int fy = R36_SCREEN_HEIGHT - 58;
    DrawRectangle(0, fy - 10, R36_SCREEN_WIDTH, 68, (Color){16, 17, 24, 255});
    const char *hint = "{UP}{DOWN} sound  {LEFT}{RIGHT} option  {A} play  {X} play all  {Y} pick";
    R36DrawHint(hint, (R36_SCREEN_WIDTH - R36MeasureHint(hint, 16)) / 2.0f, fy + 12, 16, RAYWHITE);
    if (now < toastUntil) {
        int w = MeasureText(toast, 16) + 40;
        DrawRectangleRounded((Rectangle){(float)(R36_SCREEN_WIDTH - w) / 2, 100, (float)w, 36}, 0.5f, 6, COL_PICK);
        DrawText(toast, (R36_SCREEN_WIDTH - w) / 2 + 20, 110, 16, COL_BG);
    }
}

static void Close(void) { SynthFree(bank); }

int main(void) {
    return R36Run((R36Game){.title = "Sound Board", .init = Init, .update = Update, .draw = Draw, .close = Close});
}
