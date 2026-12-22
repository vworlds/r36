// text.c - the studio's font (Press Start 2P, a pixel font: sdk/fonts) and the official button glyphs.
// The font replaces raylib's default (raylib patch 6), so DrawText and MeasureText use it in every game; sizes
// round to a multiple of 8, where its pixels are sharp.
#include "r36_internal.h"
#include "r36_font.h"   // R36_FONT_TTF: generated from sdk/fonts by r36.cmake

#include <stdio.h>
#include <string.h>

#define FONT_STEP 8

static bool fontReady;

void R36TextInit(void) {
    int codepoints[224];
    for (int i = 0; i < 224; i++) codepoints[i] = 32 + i;   // ASCII and Latin-1 (á é ñ ¿ ¡ ü ...)
    Font font = LoadFontFromMemory(".ttf", R36_FONT_TTF, (int)sizeof R36_FONT_TTF, FONT_STEP, codepoints, 224);
    if (font.texture.id == 0) {
        R36Log("text: cannot load the studio font: using raylib's");
        return;
    }
    SetTextureFilter(font.texture, TEXTURE_FILTER_POINT);
    rlR36SetFontDefault(font, FONT_STEP);   // raylib unloads it with the window
    fontReady = true;
}

int R36TextSize(int size) { return fontReady ? rlR36TextSize(size) : size; }

int R36FitText(const char *text, int size, int maxWidth) {
    size = R36TextSize(size);
    while (size > FONT_STEP && MeasureText(text, size) > maxWidth) size -= FONT_STEP;
    return size;
}

// --- button glyphs

typedef struct GlyphName { const char *name; R36Button button; } GlyphName;
static const GlyphName NAMES[] = {
    {"A", R36_A}, {"B", R36_B}, {"X", R36_X}, {"Y", R36_Y}, {"UP", R36_UP}, {"DOWN", R36_DOWN},
    {"LEFT", R36_LEFT}, {"RIGHT", R36_RIGHT}, {"L1", R36_L1}, {"R1", R36_R1}, {"L2", R36_L2}, {"R2", R36_R2},
    {"START", R36_START}, {"SELECT", R36_SELECT}, {"L3", R36_L3}, {"R3", R36_R3},
};
#define GLYPH_DPAD R36_BUTTON_COUNT   // {DPAD}: all four directions

static const Color WHITE_KEY = {240, 241, 245, 255}, GREY_KEY = {88, 94, 116, 255}, DARK_KEY = {46, 50, 66, 255};

static Color FaceColor(R36Button b) {
    switch (b) {
        case R36_A: return (Color){226, 38, 52, 255};
        case R36_B: return (Color){222, 160, 0, 255};
        case R36_X: return (Color){34, 80, 222, 255};
        default: return (Color){40, 160, 64, 255};
    }
}

static const char *Label(int b) {
    switch (b) {
        case R36_L1: return "L1"; case R36_R1: return "R1"; case R36_L2: return "L2"; case R36_R2: return "R2";
        case R36_L3: return "L3"; case R36_R3: return "R3"; case R36_START: return "START"; case R36_SELECT: return "SELECT";
        default: return "";
    }
}

// Glyph letters are as big as the text around them (smaller ones are unreadable when the screen is shown scaled
// down, as in the simulator), so the glyphs are taller than the text: 1.5x + 4 px, centred on it. A letter's
// square fits inside the face button's rim (its diagonal is under the inner diameter).
static int GlyphHeight(int textSize) { return textSize * 3 / 2 + 4; }
static int LabelSize(int b, int textSize) { (void)b; return R36TextSize(textSize); }   // the names on wide keys

static int GlyphWidth(int b, int textSize) {
    int h = GlyphHeight(textSize);
    if (b <= R36_Y && b >= R36_A) return h;
    if (b <= R36_RIGHT || b == GLYPH_DPAD) return h;
    return MeasureText(Label(b), LabelSize(b, textSize)) + h / 2 + 4;
}

static void Arrow(Vector2 c, float r, int dir, Color col) {   // dir: 0 up, 1 down, 2 left, 3 right
    Vector2 p[3];
    switch (dir) {
        case 0: p[0] = (Vector2){c.x, c.y - r}; p[1] = (Vector2){c.x - r, c.y + r * 0.7f}; p[2] = (Vector2){c.x + r, c.y + r * 0.7f}; break;
        case 1: p[0] = (Vector2){c.x, c.y + r}; p[1] = (Vector2){c.x + r, c.y - r * 0.7f}; p[2] = (Vector2){c.x - r, c.y - r * 0.7f}; break;
        case 2: p[0] = (Vector2){c.x - r, c.y}; p[1] = (Vector2){c.x + r * 0.7f, c.y + r}; p[2] = (Vector2){c.x + r * 0.7f, c.y - r}; break;
        default: p[0] = (Vector2){c.x + r, c.y}; p[1] = (Vector2){c.x - r * 0.7f, c.y - r}; p[2] = (Vector2){c.x - r * 0.7f, c.y + r}; break;
    }
    DrawTriangle(p[0], p[1], p[2], col);
}

static void DrawGlyph(int b, float x, float y, int textSize) {
    int h = GlyphHeight(textSize), w = GlyphWidth(b, textSize);
    Vector2 c = {x + w / 2.0f, y + h / 2.0f};
    float line = h >= 32 ? 3 : 2;
    if (b >= R36_A && b <= R36_Y) {   // white face button, coloured letter, as on the console
        Color col = FaceColor((R36Button)b);
        DrawCircleV(c, h / 2.0f, col);
        DrawCircleV(c, h / 2.0f - line, WHITE_KEY);
        const char *letter = b == R36_A ? "A" : b == R36_B ? "B" : b == R36_X ? "X" : "Y";
        int s = R36TextSize(textSize);
        DrawText(letter, (int)(c.x - MeasureText(letter, s) / 2.0f + 0.5f), (int)(c.y - s / 2.0f + 0.5f), s, col);
        return;
    }
    if (b <= R36_RIGHT || b == GLYPH_DPAD) {   // the d-pad: a dark key with a white arrow (or a cross)
        Rectangle r = {x, y, (float)w, (float)h};
        DrawRectangleRounded(r, 0.3f, 6, DARK_KEY);
        DrawRectangleRoundedLinesEx(r, 0.3f, 6, line, GREY_KEY);
        if (b == GLYPH_DPAD) {
            float a = h * 0.16f, l = h * 0.36f;
            DrawRectangleRec((Rectangle){c.x - a, c.y - l, 2 * a, 2 * l}, WHITE_KEY);
            DrawRectangleRec((Rectangle){c.x - l, c.y - a, 2 * l, 2 * a}, WHITE_KEY);
        } else {
            Arrow(c, h * 0.26f, b == R36_UP ? 0 : b == R36_DOWN ? 1 : b == R36_LEFT ? 2 : 3, WHITE_KEY);
        }
        return;
    }
    // shoulders, sticks, Start and Select: a grey key with its name
    Rectangle r = {x, y, (float)w, (float)h};
    bool pill = b == R36_START || b == R36_SELECT || b == R36_L3 || b == R36_R3;
    DrawRectangleRounded(r, pill ? 1.0f : 0.35f, 8, GREY_KEY);
    DrawRectangleRoundedLinesEx(r, pill ? 1.0f : 0.35f, 8, line, (Color){130, 136, 158, 255});
    int s = LabelSize(b, textSize);
    const char *label = Label(b);
    DrawText(label, (int)(c.x - MeasureText(label, s) / 2.0f + 0.5f), (int)(c.y - s / 2.0f), s, WHITE_KEY);
}

void R36DrawButtonGlyph(R36Button button, float x, float y, int textSize) {
    if (button < 0 || button >= R36_BUTTON_COUNT) return;
    DrawGlyph(button, x, y, R36TextSize(textSize));
}

int R36ButtonGlyphWidth(R36Button button, int textSize) {
    if (button < 0 || button >= R36_BUTTON_COUNT) return 0;
    return GlyphWidth(button, R36TextSize(textSize));
}

// "{A} jump  {LEFT}{RIGHT} move": the next piece of a hint (text up to a glyph, or a glyph).
static int NextGlyph(const char *p, int *glyph) {   // length of "{NAME}" at p (0: not a glyph)
    if (*p != '{') return 0;
    const char *end = strchr(p, '}');
    if (!end || end - p > 8) return 0;
    char name[8];
    snprintf(name, sizeof name, "%.*s", (int)(end - p - 1), p + 1);
    if (strcmp(name, "DPAD") == 0) { *glyph = GLYPH_DPAD; return (int)(end - p + 1); }
    for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
        if (strcmp(NAMES[i].name, name) == 0) { *glyph = NAMES[i].button; return (int)(end - p + 1); }
    return 0;
}

static int Hint(const char *text, float x, float y, int size, Color color, bool draw) {
    size = R36TextSize(size);
    int h = GlyphHeight(size), gap = size / 4, width = 0;
    bool lastGlyph = false;
    char run[256];
    int item = -1;         // the glyph being drawn with the words after it: one thing to click (mouse.c)
    float from = 0;
#define END_ITEM() if (draw && item >= 0 && item < R36_BUTTON_COUNT) \
        R36InternalMouseTarget((Rectangle){x + from - 6, y - (h - size) / 2.0f - 2, width - from + 6, h + 4.0f}, (R36Button)item)
    for (const char *p = text; *p;) {
        int glyph = 0, n = NextGlyph(p, &glyph);
        if (n) {
            END_ITEM();
            if (lastGlyph) width += gap;
            item = glyph;
            from = (float)width;
            if (draw) DrawGlyph(glyph, x + width, y - (h - size) / 2.0f, size);
            width += GlyphWidth(glyph, size);
            p += n;
            lastGlyph = true;
            continue;
        }
        int len = 0;   // plain text up to the next glyph
        while (p[len] && len < (int)sizeof run - 1) {
            int g, m = NextGlyph(p + len, &g);
            if (m) break;
            len++;
        }
        snprintf(run, sizeof run, "%.*s", len, p);
        if (draw) DrawText(run, (int)(x + width), (int)y, size, color);
        width += MeasureText(run, size);
        p += len;
        lastGlyph = false;
    }
    END_ITEM();
#undef END_ITEM
    return width;
}

void R36DrawHint(const char *text, float x, float y, int size, Color color) { Hint(text, x, y, size, color, true); }
int R36MeasureHint(const char *text, int size) { return Hint(text, 0, 0, size, BLANK, false); }
