// assets2d.c - the 2D layer: assets: sheets, animations, fonts (the keys games load by).
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ------------------------------------------------------------------------------------------------ assets

int W2FindSheet(const char *key) {
    for (int i = 0; key && i < W.sheetCount; i++)
        if (strcmp(W.sheets[i].key, key) == 0) return i;
    return -1;
}

int W2FindAnim(const char *key) {
    for (int i = 0; key && i < W.animCount; i++)
        if (strcmp(W.anims[i].key, key) == 0) return i;
    return -1;
}

static int FindFontIndex(const char *key) {
    for (int i = 0; key && i < W.fontCount; i++)
        if (strcmp(W.fonts[i].key, key) == 0) return i;
    return -1;
}

const FontEntry *W2FindFont(const char *key) {
    int i = FindFontIndex(key);
    return i < 0 ? NULL : &W.fonts[i];
}

void *W2Grow(void *array, int count, int *capacity, size_t item) {
    if (count < *capacity) return array;
    *capacity = *capacity ? *capacity * 2 : 16;
    return realloc(array, (size_t)*capacity * item);
}


// Takes the image (and unloads it).
static void AddSheetTexture(const char *key, Image img, int fw, int fh, bool premultiplied) {
    if (!img.data) {
        R36Log("2d: sheet '%s': no image", key);
        return;
    }
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (!premultiplied) ImageAlphaPremultiply(&img);
    int i = W2FindSheet(key);
    if (i < 0) {
        W.sheets = W2Grow(W.sheets, W.sheetCount, &W.sheetCap, sizeof(Sheet));
        i = W.sheetCount++;
        memset(&W.sheets[i], 0, sizeof(Sheet));
        StoreKey(W.sheets[i].key, key, "sheet");
        W.sheets[i].scale = 1;
    } else if (W.sheets[i].texture.id) {
        UnloadTexture(W.sheets[i].texture);
    }
    Sheet *s = &W.sheets[i];
    if (IsWindowReady()) {
        s->texture = LoadTextureFromImage(img);
        SetTextureFilter(s->texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    } else {   // no window (tests): only the size, for frames and body sizes
        s->texture = (Texture2D){0, img.width, img.height, 1, img.format};
    }
    s->frameW = fw > 0 ? fw : img.width;
    s->frameH = fh > 0 ? fh : img.height;
    s->columns = img.width / s->frameW;
    if (s->columns < 1) s->columns = 1;
    s->frames = s->columns * (img.height / s->frameH);
    if (s->frames < 1) s->frames = 1;
    UnloadImage(img);
}

void R36LoadSheet(const char *key, const char *path, int frameWidth, int frameHeight) {
    Image img = LoadImage(path);
    if (!img.data) {
        R36Log("2d: cannot load sheet '%s' from %s", key, path);
        return;
    }
    AddSheetTexture(key, img, frameWidth, frameHeight, false);
}

void R36InternalAddSheet(const char *key, Image image, int frameWidth, int frameHeight) {
    AddSheetTexture(key, image, frameWidth, frameHeight, true);
}

bool R36InternalHasAnim(const char *key) { return W2FindAnim(key) >= 0; }

void R36AddSheet(const char *key, Image image, int frameWidth, int frameHeight) {
    AddSheetTexture(key, ImageCopy(image), frameWidth, frameHeight, false);
}

bool R36SheetFrameSize(const char *key, float *width, float *height) {
    int i = W2FindSheet(key);
    if (i < 0) return false;
    if (width) *width = W.sheets[i].frameW * W.sheets[i].scale;
    if (height) *height = W.sheets[i].frameH * W.sheets[i].scale;
    return true;
}

void R36SetSheetScale(const char *key, float scale) {
    int i = W2FindSheet(key);
    if (i >= 0 && scale > 0) W.sheets[i].scale = scale;
    else if (i < 0) R36Log("2d: R36SetSheetScale: no sheet '%s'", key);
}

void R36LoadFont(const char *key, const char *path, int size, const char *extraChars, const char *fallback) {
    if (!IsWindowReady()) return;   // no window (tests): texts are not drawn
    // ASCII, Latin-1 and Latin Extended-A (Spanish and most European letters), arrows, bullets, ellipsis, euro
    int cps[1024], n = 0;
    for (int c = 32; c < 127; c++) cps[n++] = c;
    for (int c = 160; c < 384; c++) cps[n++] = c;
    const int more[] = {0x2190, 0x2191, 0x2192, 0x2193, 0x2022, 0x25CF, 0x2026, 0x20AC, 0x2605, 0x2665, 0x00D7};
    for (size_t i = 0; i < sizeof more / sizeof more[0]; i++) cps[n++] = more[i];
    if (extraChars) {
        int count = 0;
        int *extra = LoadCodepoints(extraChars, &count);
        for (int i = 0; i < count && n < 1024; i++) {
            bool have = false;
            for (int j = 0; j < n && !have; j++) have = cps[j] == extra[i];
            if (!have) cps[n++] = extra[i];
        }
        UnloadCodepoints(extra);
    }
    if (fallback && fallback[0]) SetTraceLogLevel(LOG_ERROR);   // missing glyphs come from the fallback: no warning
    Font f = LoadFontEx(path, size, cps, n);
    SetTraceLogLevel(R36InternalTraceLevel());
    if (f.texture.id == 0 || f.glyphCount == 0) {
        R36Log("2d: cannot load font '%s' from %s", key, path);
        return;
    }
    SetTextureFilter(f.texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    int fi = FindFontIndex(key);
    FontEntry *e;
    if (fi >= 0) {   // loaded already: replaced in place (like R36LoadSheet)
        e = &W.fonts[fi];
        UnloadFont(e->font);
    } else {
        W.fonts = W2Grow(W.fonts, W.fontCount, &W.fontCap, sizeof(FontEntry));
        e = &W.fonts[W.fontCount++];
    }
    memset(e, 0, sizeof *e);
    StoreKey(e->key, key, "R36LoadFont");
    StoreKey(e->fallback, fallback, "R36LoadFont");
    e->font = f;
}

static void AddAnim(const char *key, const char *sheet, const int *frames, int count, float fps, int repeat) {
    int si = W2FindSheet(sheet);
    if (si < 0) {
        R36Log("2d: animation '%s': no sheet '%s' (load it first)", key, sheet ? sheet : "(null)");
        return;
    }
    int i = W2FindAnim(key);
    if (i < 0) {
        W.anims = W2Grow(W.anims, W.animCount, &W.animCap, sizeof(Anim));
        i = W.animCount++;
        memset(&W.anims[i], 0, sizeof(Anim));
    } else {
        free(W.anims[i].frames);
    }
    Anim *a = &W.anims[i];
    StoreKey(a->key, key, "animation");
    a->sheet = si;
    a->frames = malloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
    a->count = count > 0 ? count : 1;
    for (int k = 0; k < a->count; k++) a->frames[k] = count > 0 ? frames[k] : 0;
    a->fps = fps > 0 ? fps : 10;
    a->repeat = repeat;
}

void R36AddAnim(const char *key, const char *sheet, int first, int last, float fps, int repeat) {
    int step = last >= first ? 1 : -1, count = abs(last - first) + 1;
    int *frames = malloc(sizeof(int) * (size_t)count);
    for (int i = 0; i < count; i++) frames[i] = first + i * step;
    AddAnim(key, sheet, frames, count, fps, repeat);
    free(frames);
}

void R36AddAnimFrames(const char *key, const char *sheet, const int *frames, int count, float fps, int repeat) {
    AddAnim(key, sheet, frames, count, fps, repeat);
}
