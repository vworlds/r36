// skin.c - the R36 drawn around the game screen on the laptop and in the browser.
// The same layout is used for touch (phones) and mouse clicks: pressing a drawn button presses it in the game.
#include "r36_internal.h"

typedef struct { Rectangle body, screen; float r; Vector2 dpad, abxy, stick[2]; Rectangle pill[6]; } Layout;
static Layout L;

enum { PILL_L1, PILL_L2, PILL_R1, PILL_R2, PILL_SELECT, PILL_START };
static const R36Button PILL_BUTTON[6] = {R36_L1, R36_L2, R36_R1, R36_R2, R36_SELECT, R36_START};
static const char *PILL_LABEL[6] = {"L1", "L2", "R1", "R2", "SELECT", "START"};

static const Color BODY = {38, 40, 52, 255};
static const Color BODY_EDGE = {58, 61, 78, 255};
static const Color KEY = {70, 74, 92, 255};
static const Color KEY_TEXT = {215, 218, 230, 255};
static const Color LIT = {255, 206, 64, 255};

void R36SkinLayout(int w, int h) {
    float s = fminf(w * 0.6f / R36_SCREEN_WIDTH, h * 0.84f / R36_SCREEN_HEIGHT);
    float sw = R36_SCREEN_WIDTH * s, sh = R36_SCREEN_HEIGHT * s;
    L.screen = (Rectangle){(w - sw) / 2, (h - sh) / 2 - h * 0.01f, sw, sh};
    float side = (w - sw) / 2 - w * 0.025f;
    float vmargin = (h - sh) / 2 * 0.75f;
    L.body = (Rectangle){L.screen.x - side, L.screen.y - vmargin, sw + 2 * side, sh + 2 * vmargin};
    L.r = side * 0.12f;
    float lx = L.screen.x - side / 2, rx = L.screen.x + sw + side / 2;
    L.dpad = (Vector2){lx, L.screen.y + sh * 0.42f};
    L.abxy = (Vector2){rx, L.screen.y + sh * 0.42f};
    L.stick[0] = (Vector2){lx, L.screen.y + sh * 0.80f};
    L.stick[1] = (Vector2){rx, L.screen.y + sh * 0.80f};
    float pw = side * 0.36f, ph = L.r * 1.05f, py = L.screen.y + sh * 0.02f;
    L.pill[PILL_L2] = (Rectangle){lx - pw - 6, py, pw, ph};
    L.pill[PILL_L1] = (Rectangle){lx + 6, py, pw, ph};
    L.pill[PILL_R1] = (Rectangle){rx - pw - 6, py, pw, ph};
    L.pill[PILL_R2] = (Rectangle){rx + 6, py, pw, ph};
    float by = L.screen.y + sh + vmargin * 0.25f, bw = side * 0.42f, bh = vmargin * 0.5f;
    L.pill[PILL_SELECT] = (Rectangle){L.screen.x + sw / 2 - bw - 20, by, bw, bh};
    L.pill[PILL_START] = (Rectangle){L.screen.x + sw / 2 + 20, by, bw, bh};
}

Rectangle R36SkinScreenRect(void) { return L.screen; }

static int FontSize(float px) { return (int)fmaxf(10, px); }

static void Label(const char *text, Vector2 center, float size, Color color) {
    int fs = FontSize(size);
    int tw = MeasureText(text, fs);
    DrawText(text, (int)(center.x - tw / 2.0f), (int)(center.y - fs / 2.0f), fs, color);
}

static void RoundButton(Vector2 c, float r, const char *label, bool lit) {
    DrawCircleV((Vector2){c.x, c.y + 3}, r, Fade(BLACK, 0.35f));
    DrawCircleV(c, r, lit ? LIT : KEY);
    Label(label, c, r * 0.95f, lit ? BLACK : KEY_TEXT);
}

static void Pill(Rectangle rect, const char *label, bool lit) {
    DrawRectangleRounded((Rectangle){rect.x, rect.y + 3, rect.width, rect.height}, 0.6f, 8, Fade(BLACK, 0.35f));
    DrawRectangleRounded(rect, 0.6f, 8, lit ? LIT : KEY);
    Label(label, (Vector2){rect.x + rect.width / 2, rect.y + rect.height / 2}, rect.height * 0.5f,
          lit ? BLACK : KEY_TEXT);
}

static void DPad(Vector2 c, float r) {
    float arm = r * 1.05f, len = r * 3.1f;
    Rectangle h = {c.x - len / 2, c.y - arm / 2, len, arm}, v = {c.x - arm / 2, c.y - len / 2, arm, len};
    DrawRectangleRounded((Rectangle){h.x, h.y + 3, h.width, h.height}, 0.3f, 6, Fade(BLACK, 0.35f));
    DrawRectangleRounded((Rectangle){v.x, v.y + 3, v.width, v.height}, 0.3f, 6, Fade(BLACK, 0.35f));
    DrawRectangleRounded(h, 0.3f, 6, KEY);
    DrawRectangleRounded(v, 0.3f, 6, KEY);
    float d = len / 2 - arm / 2;
    struct { R36Button b; Vector2 o; } dirs[4] = {
        {R36_UP, {0, -d}}, {R36_DOWN, {0, d}}, {R36_LEFT, {-d, 0}}, {R36_RIGHT, {d, 0}}};
    for (int i = 0; i < 4; i++) {
        Vector2 p = Vector2Add(c, dirs[i].o);
        if (R36ButtonDown(dirs[i].b)) DrawRectangleRounded((Rectangle){p.x - arm / 2, p.y - arm / 2, arm, arm}, 0.3f, 6, LIT);
        DrawCircleV(p, arm * 0.12f, R36ButtonDown(dirs[i].b) ? BLACK : KEY_TEXT);
    }
}

static void Stick(Vector2 c, float r, Vector2 v, bool pressed) {
    DrawCircleV(c, r * 1.5f, Fade(BLACK, 0.45f));
    DrawCircleLinesV(c, r * 1.5f, BODY_EDGE);
    Vector2 k = Vector2Add(c, Vector2Scale(v, r * 0.6f));
    DrawCircleV((Vector2){k.x, k.y + 3}, r, Fade(BLACK, 0.35f));
    DrawCircleV(k, r, pressed || Vector2Length(v) > 0.05f ? LIT : KEY);
    DrawCircleLinesV(k, r * 0.7f, Fade(BLACK, 0.25f));
}

void R36SkinDraw(void) {
    ClearBackground((Color){16, 16, 22, 255});
    DrawRectangleRounded((Rectangle){L.body.x, L.body.y + 8, L.body.width, L.body.height}, 0.18f, 16, Fade(BLACK, 0.5f));
    DrawRectangleRounded(L.body, 0.18f, 16, BODY);
    DrawRectangleRoundedLinesEx(L.body, 0.18f, 16, 3, BODY_EDGE);
    Rectangle bezel = {L.screen.x - 14, L.screen.y - 14, L.screen.width + 28, L.screen.height + 28};
    DrawRectangleRounded(bezel, 0.03f, 8, BLACK);
    DrawRectangleRec(L.screen, BLACK);

    float r = L.r;
    DPad(L.dpad, r);
    float d = r * 1.15f;
    RoundButton((Vector2){L.abxy.x + d * 1.25f, L.abxy.y}, r, "A", R36ButtonDown(R36_A));
    RoundButton((Vector2){L.abxy.x, L.abxy.y + d * 1.25f}, r, "B", R36ButtonDown(R36_B));
    RoundButton((Vector2){L.abxy.x, L.abxy.y - d * 1.25f}, r, "X", R36ButtonDown(R36_X));
    RoundButton((Vector2){L.abxy.x - d * 1.25f, L.abxy.y}, r, "Y", R36ButtonDown(R36_Y));
    Stick(L.stick[0], r, R36Stick(0), R36ButtonDown(R36_L3));
    Stick(L.stick[1], r, R36Stick(1), R36ButtonDown(R36_R3));
    for (int i = 0; i < 6; i++) Pill(L.pill[i], PILL_LABEL[i], R36ButtonDown(PILL_BUTTON[i]));

    float by = L.screen.y + L.screen.height + 14 + (L.body.y + L.body.height - L.screen.y - L.screen.height - 14) / 2;
    Label("R36", (Vector2){L.screen.x + 40, by}, r * 0.6f, BODY_EDGE);
    R36SkinDrawHelp();
}

void R36SkinDrawHelp(void) {
#if defined(R36_TARGET_WEB)
    const char *help = "Keys: arrows = d-pad   Z = A   X = B   A = X   S = Y   Q / W = L1 / R1   "
                       "Enter = Start   Backspace = Select   (or tap / click the buttons)";
#else
    const char *help = "Keys: arrows = d-pad   Z = A   X = B   A = X   S = Y   Q / W = L1 / R1   "
                       "Enter = Start   Backspace = Select   F12 = screenshot   (or click the buttons)";
#endif
    int fs = 16;
    int y = (int)fminf(GetScreenHeight() - fs - 4, L.body.y + L.body.height + 4);
    DrawText(help, (GetScreenWidth() - MeasureText(help, fs)) / 2, y, fs, (Color){120, 124, 145, 255});
}

void R36SkinTouch(Vector2 p, bool *buttons, Vector2 *sticks) {
    float r = L.r;
    // D-pad: 8-way, by direction from its centre.
    Vector2 dv = Vector2Subtract(p, L.dpad);
    if (Vector2Length(dv) < r * 2.4f) {
        Vector2 n = Vector2Normalize(dv);
        if (Vector2Length(dv) > r * 0.3f) {
            if (n.x > 0.38f) buttons[R36_RIGHT] = true;
            if (n.x < -0.38f) buttons[R36_LEFT] = true;
            if (n.y > 0.38f) buttons[R36_DOWN] = true;
            if (n.y < -0.38f) buttons[R36_UP] = true;
        }
        return;
    }
    float d = r * 1.15f * 1.25f;
    struct { R36Button b; Vector2 c; } face[4] = {
        {R36_A, {L.abxy.x + d, L.abxy.y}}, {R36_B, {L.abxy.x, L.abxy.y + d}},
        {R36_X, {L.abxy.x, L.abxy.y - d}}, {R36_Y, {L.abxy.x - d, L.abxy.y}}};
    for (int i = 0; i < 4; i++) {
        if (Vector2Distance(p, face[i].c) < r * 1.25f) { buttons[face[i].b] = true; return; }
    }
    for (int s = 0; s < 2; s++) {
        Vector2 v = Vector2Subtract(p, L.stick[s]);
        if (Vector2Length(v) < r * 2.2f) {
            v = Vector2Scale(v, 1.0f / (r * 1.2f));
            if (Vector2Length(v) > 1) v = Vector2Normalize(v);
            sticks[s] = v;
            return;
        }
    }
    for (int i = 0; i < 6; i++) {
        Rectangle h = {L.pill[i].x - 6, L.pill[i].y - 6, L.pill[i].width + 12, L.pill[i].height + 12};
        if (CheckCollisionPointRec(p, h)) { buttons[PILL_BUTTON[i]] = true; return; }
    }
}
