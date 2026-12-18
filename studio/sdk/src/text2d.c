// text2d.c - the 2D layer: text objects: layout and rendering to a texture.
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ------------------------------------------------------------------------------------------------ text

// The font that has this character (the style's font, its fallback chain, or the style's font's '?').
static const Font *FontFor(const FontEntry *e, int cp, Font *def) {
    for (int depth = 0; e && depth < 4; depth++) {
        int gi = GetGlyphIndex(e->font, cp);
        if (e->font.glyphs[gi].value == cp) return &e->font;
        e = e->fallback[0] ? W2FindFont(e->fallback) : NULL;
    }
    return def;
}

typedef struct TextLine {
    const char *start;
    int bytes;
    float width;
} TextLine;

static int SplitLines(TextImpl *t, const FontEntry *fe, Font *base, float size, TextLine *lines, int max) {
    int n = 0;
    const char *p = t->pub.text;
    while (n < max) {
        TextLine *l = &lines[n++];
        l->start = p;
        l->width = 0;
        while (*p && *p != '\n') {
            int len = 0, cp = GetCodepointNext(p, &len);
            const Font *f = FontFor(fe, cp, base);
            int gi = GetGlyphIndex(*f, cp);
            float scale = size / (float)f->baseSize;
            float adv = f->glyphs[gi].advanceX ? (float)f->glyphs[gi].advanceX : f->recs[gi].width;
            l->width += adv * scale;
            p += len;
        }
        l->bytes = (int)(p - l->start);
        if (*p != '\n') break;
        p++;
        if (n == max && *p && !t->cutLogged) {
            t->cutLogged = true;
            R36Log("2d: text has more than %d lines: the rest is not shown", max);
        }
    }
    return n;
}

void W2PremultipliedPaint(void) {
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}

typedef struct TextLayout {
    const FontEntry *fe;
    Font base;
    float size;
    TextLine lines[32];
    int n;
} TextLayout;

// Lines and size of a text (no GPU work: safe while drawing). Sets t->w, t->h, t->pad.
static void LayoutText(TextImpl *t, TextLayout *L) {
    const R36TextStyle *st = &t->style;
    L->fe = W2FindFont(st->font);
    L->base = L->fe ? L->fe->font : GetFontDefault();
    L->size = L->fe ? st->size : (float)R36TextSize((int)st->size);   // the pixel font: sharp sizes
    L->n = SplitLines(t, L->fe, &L->base, L->size, L->lines, 32);
    float w = 0;
    for (int i = 0; i < L->n; i++) w = fmaxf(w, L->lines[i].width);
    t->w = w;
    t->h = L->size + (L->n - 1) * st->lineSpacing;
    t->pad = ceilf(st->outlineWidth) + 1;
    t->measureDirty = false;
}

// R36TextWidth/Height: measuring only, never renders (rendering switches render targets, which ends the canvas).
static void MeasureTextObject(TextImpl *t) {
    if (!t->measureDirty || !IsWindowReady()) return;   // no window (tests): no fonts, texts have no size
    TextLayout L;
    LayoutText(t, &L);
}

void W2RenderText(TextImpl *t) {
    t->dirty = false;
    if (!IsWindowReady()) return;
    const R36TextStyle *st = &t->style;
    TextLayout L;
    LayoutText(t, &L);
    const FontEntry *fe = L.fe;
    Font base = L.base;
    float size = L.size, gap = st->lineSpacing, o = st->outlineWidth, w = t->w;
    TextLine *lines = L.lines;
    int n = L.n;
    int rw = (int)ceilf(w + 2 * t->pad), rh = (int)ceilf(t->h + 2 * t->pad);
    if (rw < 1 || rh < 1 || !t->pub.text[0]) {
        if (t->rt.id) UnloadRenderTexture(t->rt);
        t->rt = (RenderTexture2D){0};
        return;
    }
    if (!t->rt.id || t->rt.texture.width < rw || t->rt.texture.height < rh || t->rt.texture.width > rw * 2) {
        if (t->rt.id) UnloadRenderTexture(t->rt);
        t->rt = LoadRenderTexture(rw, rh);
        SetTextureFilter(t->rt.texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    }
    BeginTextureMode(t->rt);
    ClearBackground(BLANK);
    W2PremultipliedPaint();
    int passes = o > 0 ? 2 : 1;
    for (int pass = 0; pass < passes; pass++) {
        bool outline = passes == 2 && pass == 0;
        for (int i = 0; i < n; i++) {
            float x = t->pad, y = t->pad + i * gap;
            if (st->align == R36_ALIGN_CENTER) x += (w - lines[i].width) / 2;
            else if (st->align == R36_ALIGN_RIGHT) x += w - lines[i].width;
            const char *p = lines[i].start, *end = p + lines[i].bytes;
            while (p < end) {
                int len = 0, cp = GetCodepointNext(p, &len);
                const Font *f = FontFor(fe, cp, &base);
                int gi = GetGlyphIndex(*f, cp);
                float scale = size / (float)f->baseSize;
                if (cp != ' ') {
                    if (outline) {
                        int dirs = o > 2 ? 16 : 8;
                        for (int d = 0; d < dirs; d++) {
                            float a = 2 * PI * d / dirs;
                            DrawTextCodepoint(*f, cp, (Vector2){x + cosf(a) * o, y + sinf(a) * o}, size, st->outline);
                        }
                    } else {
                        DrawTextCodepoint(*f, cp, (Vector2){x, y}, size, st->color);
                    }
                }
                float adv = f->glyphs[gi].advanceX ? (float)f->glyphs[gi].advanceX : f->recs[gi].width;
                x += adv * scale;
                p += len;
            }
        }
    }
    EndBlendMode();
    EndTextureMode();
}

// Copies text into the object's buffer. What does not fit is cut at a character boundary, and said once per text.
static void StoreText(TextImpl *t, const char *src) {
    size_t cap = sizeof t->pub.text, len = strlen(src);
    if (len >= cap) {
        len = cap - 1;
        while (len > 0 && ((unsigned char)src[len] & 0xC0) == 0x80) len--;   // not inside a UTF-8 character
        if (!t->cutLogged) {
            t->cutLogged = true;
            R36Log("2d: text is longer than %d bytes and is cut: '%.24s...'", (int)cap - 1, src);
        }
    }
    memcpy(t->pub.text, src, len);
    t->pub.text[len] = 0;
}

R36Text *R36AddText(float x, float y, const char *text, R36TextStyle style) {
    TextImpl *t = World2DNewObject(K_TEXT, sizeof(TextImpl));
    t->pub.x = x;
    t->pub.y = y;
    if (style.size <= 0) style.size = 24;
    if (style.color.a == 0 && style.color.r == 0 && style.color.g == 0 && style.color.b == 0) style.color = WHITE;
    if (style.outline.a == 0 && style.outline.r == 0 && style.outline.g == 0 && style.outline.b == 0) style.outline = BLACK;
    if (style.lineSpacing <= 0) style.lineSpacing = style.size * 1.2f;
    if (style.font && !W2FindFont(style.font)) R36Log("2d: R36AddText: no font '%s' (R36LoadFont first)", style.font);
    t->style = style;
    StoreText(t, text ? text : "");
    t->dirty = t->measureDirty = true;
    return &t->pub;
}

void R36SetText(R36Text *tp, const char *format, ...) {
    char buf[1024];   // longer than the text: what does not fit in the text is cut (and said) by StoreText
    va_list ap;
    va_start(ap, format);
    vsnprintf(buf, sizeof buf, format, ap);
    va_end(ap);
    TextImpl *t = (TextImpl *)tp;
    char old[sizeof tp->text];
    memcpy(old, tp->text, sizeof old);
    StoreText(t, buf);
    if (memcmp(old, tp->text, sizeof old) == 0) return;
    ((TextImpl *)tp)->dirty = ((TextImpl *)tp)->measureDirty = true;
}

float R36TextWidth(const R36Text *tp) {
    TextImpl *t = (TextImpl *)tp;
    MeasureTextObject(t);
    return t->w * fabsf(tp->scaleX);
}

float R36TextHeight(const R36Text *tp) {
    TextImpl *t = (TextImpl *)tp;
    MeasureTextObject(t);
    return t->h * fabsf(tp->scaleY);
}
