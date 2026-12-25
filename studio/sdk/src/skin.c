// skin.c - the R36 drawn around the game screen on the laptop and in the browser.
// It looks like the real console (white, portrait: the screen on top, the controls below) and the same layout is
// used for touch (phones) and mouse clicks: pressing a drawn button presses it in the game.
//
// Positions are in "body units": the console's front is 430 units wide and 630 tall (measured from a photo of the
// R36), with (0,0) at its top left. U() and P() turn them into window pixels.
//
// On a phone held upright the browser shows another page (R36SkinSetPhone): no console around, the picture as wide as
// the phone and below it only a joystick, A B X Y, SELECT and START, as big as fits.
#include "r36_internal.h"

#define BODY_W 430.0f
#define BODY_H 630.0f
#define CENTER_X 215.0f

static Rectangle body;   // in window pixels (moved by `shake` while the game vibrates)
static Rectangle rest;   // where the body is when it is still
static Vector2 shake;
static float k;          // window pixels per body unit

// The phone page, in window pixels
static bool phone;
static struct {
    Rectangle screen;
    Vector2 stick, face;
    float ring, cap, faceD, faceR;   // the joystick's radius and its cap's; from the centre to a button, and a button's radius
    Rectangle pill[2];
} ph;

static float U(float units) { return units * k; }
static Vector2 P(float x, float y) { return (Vector2){body.x + x * k, body.y + y * k}; }
static Rectangle R(float x, float y, float w, float h) { return (Rectangle){body.x + x * k, body.y + y * k, w * k, h * k}; }

// Where things are, in body units
static const Rectangle SCREEN = {15, 13, 400, 300};          // the 4:3 display (1024x768)
static const Rectangle BEZEL = {5, 3, 420, 320};
static const float DPAD_X = 75, DPAD_Y = 418, DPAD_LEN = 108, DPAD_ARM = 36;
static const float ABXY_X = 355, ABXY_Y = 418, ABXY_D = 37, ABXY_R = 17;
static const float STICK_Y = 545, STICK_DX = 116, STICK_RING = 50, STICK_CAP = 30;
static const float PILL_Y = 380, PILL_DX = 50, PILL_W = 36, PILL_H = 16;
static const float FN_Y = 421, GRILLE_Y = 487, GRILLE_R = 22;
// Shoulder buttons stick out of the top edge.
static const Rectangle SHOULDER[4] = {{14, -18, 56, 26}, {78, -14, 56, 22}, {296, -14, 56, 22}, {360, -18, 56, 26}};
static const R36Button SHOULDER_BUTTON[4] = {R36_L2, R36_L1, R36_R1, R36_R2};
static const char *SHOULDER_LABEL[4] = {"L2", "L1", "R1", "R2"};

static const Color BG = {27, 28, 36, 255};
static const Color SHELL = {245, 245, 247, 255};
static const Color SHELL_EDGE = {206, 208, 216, 255};
static const Color PANEL_LINE = {222, 223, 229, 255};
static const Color KEY = {252, 252, 253, 255};
static const Color KEY_EDGE = {190, 192, 200, 255};
static const Color KEY_MARK = {165, 168, 178, 255};
static const Color LABEL = {150, 153, 163, 255};
static const Color LIT = {255, 205, 70, 255};
static const Color HELP = {130, 134, 152, 255};

static Vector2 StickAt(int s) { return P(CENTER_X + (s == 0 ? -STICK_DX : STICK_DX), STICK_Y); }
static Vector2 FaceButton(int i) {   // A right, B bottom, X top, Y left
    static const float off[4][2] = {{1, 0}, {0, 1}, {0, -1}, {-1, 0}};
    if (phone) return (Vector2){ph.face.x + off[i][0] * ph.faceD, ph.face.y + off[i][1] * ph.faceD};
    return P(ABXY_X + off[i][0] * ABXY_D, ABXY_Y + off[i][1] * ABXY_D);
}
static const R36Button FACE_BUTTON[4] = {R36_A, R36_B, R36_X, R36_Y};
static const char *FACE_LABEL[4] = {"A", "B", "X", "Y"};
static const Color FACE_COLOR[4] = {{226, 38, 52, 255}, {240, 186, 20, 255}, {34, 80, 222, 255}, {40, 176, 72, 255}};
static float FaceRadius(void) { return phone ? ph.faceR : U(ABXY_R); }
static Rectangle Pill(int i) {
    if (phone) return ph.pill[i];
    return R(CENTER_X + (i == 0 ? -PILL_DX : PILL_DX) - PILL_W / 2, PILL_Y - PILL_H / 2, PILL_W, PILL_H);
}

void R36SkinSetPhone(bool on) { phone = on; }

static void PhoneLayout(float w, float h) {
    k = w / BODY_W;
    body = rest = (Rectangle){0, 0, w, h};
    // the picture is as wide as the phone, unless that leaves too little for the thumbs (a short, wide screen)
    float sw = fminf(w, (h - w * 0.62f) * R36_SCREEN_WIDTH / R36_SCREEN_HEIGHT), sh = sw * R36_SCREEN_HEIGHT / R36_SCREEN_WIDTH;
    ph.screen = (Rectangle){(w - sw) / 2, 0, sw, sh};
    float room = h - sh, size = fminf(w, room * 1.3f);   // what the controls' sizes are made from
    float y = sh + fminf(room * 0.42f, w * 0.55f);        // not too far down on a long phone: thumbs hold it there
    ph.stick = (Vector2){w * 0.25f, y};
    ph.face = (Vector2){w * 0.75f, y};
    ph.ring = size * 0.19f;
    ph.cap = size * 0.1f;
    ph.faceD = size * 0.125f;
    ph.faceR = size * 0.08f;
    float pw = size * 0.17f, pillH = size * 0.07f, py = y + size * 0.3f;
    for (int i = 0; i < 2; i++) ph.pill[i] = (Rectangle){w / 2 + (i == 0 ? -1 : 1) * size * 0.13f - pw / 2, py, pw, pillH};
}

void R36SkinLayout(int w, int h) {
    if (phone) { PhoneLayout((float)w, (float)h); return; }
    float helpH = 44, top = 34, pad = 12;
    float bw = fminf(w - 2 * pad, (h - helpH - top - pad) * BODY_W / BODY_H);
    k = bw / BODY_W;
    rest = (Rectangle){(w - bw) / 2, top + fmaxf(0, (h - helpH - top - pad - BODY_H * k) / 2), bw, BODY_H * k};
    body = rest;
}

void R36SkinFrame(void) {
    shake = (Vector2){0, 0};
    if (R36InternalVibrating() && !phone) {   // a fast, small jiggle, like a buzzing console
        double t = GetTime();
        shake = (Vector2){(float)sin(t * 95.0) * U(2.2f), (float)cos(t * 71.0) * U(1.4f)};
    }
    body = (Rectangle){rest.x + shake.x, rest.y + shake.y, rest.width, rest.height};
}

Rectangle R36SkinScreenRect(void) {
    if (phone) return ph.screen;
    return R(SCREEN.x, SCREEN.y, SCREEN.width, SCREEN.height);
}

static void Text(const char *text, Vector2 center, float size, Color color) {
    // the studio's pixel font: crisp at multiples of 8, no extra spacing
    int fs = (int)fmaxf(8, floorf(size / 8.0f) * 8.0f);   // rounded down: the labels must fit the skin
    Vector2 m = MeasureTextEx(GetFontDefault(), text, (float)fs, 0);
    DrawTextEx(GetFontDefault(), text, (Vector2){center.x - m.x / 2, center.y - m.y / 2}, (float)fs, 0, color);
}

// The face-button letters, drawn as thick strokes (the default pixel font's X looks like an H at this size).
static void Stroke(Vector2 c, float x0, float y0, float x1, float y1, float t, Color col) {
    Vector2 a = {c.x + x0, c.y + y0}, b = {c.x + x1, c.y + y1};
    DrawLineEx(a, b, t, col);
    DrawCircleV(a, t / 2, col);
    DrawCircleV(b, t / 2, col);
}

static void Bowl(Vector2 c, float x0, float top, float bottom, float width, float t, Color col) {
    float r = (bottom - top) / 2, cx = c.x + x0 + width - r, cy = c.y + top + r;
    Stroke(c, x0, top, x0 + width - r, top, t, col);
    Stroke(c, x0, bottom, x0 + width - r, bottom, t, col);
    DrawRing((Vector2){cx, cy}, r - t / 2, r + t / 2, -90, 90, 24, col);
}

static void Letter(char ch, Vector2 c, float h, Color col) {
    float w = h * 0.72f, t = h * 0.19f, x = w / 2, y = h / 2;
    switch (ch) {
    case 'X': Stroke(c, -x, -y, x, y, t, col); Stroke(c, x, -y, -x, y, t, col); break;
    case 'Y': Stroke(c, -x, -y, 0, 0, t, col); Stroke(c, x, -y, 0, 0, t, col); Stroke(c, 0, 0, 0, y, t, col); break;
    case 'A':
        Stroke(c, 0, -y, -x, y, t, col); Stroke(c, 0, -y, x, y, t, col);
        Stroke(c, -x * 0.5f, h * 0.18f, x * 0.5f, h * 0.18f, t * 0.9f, col);
        break;
    case 'B':
        Stroke(c, -x * 0.8f, -y, -x * 0.8f, y, t, col);
        Bowl(c, -x * 0.8f, -y, 0, w * 0.68f, t, col);
        Bowl(c, -x * 0.8f, 0, y, w * 0.8f, t, col);
        break;
    }
}

static void Shoulders(void) {
    for (int i = 0; i < 4; i++) {
        Rectangle r = R(SHOULDER[i].x, SHOULDER[i].y, SHOULDER[i].width, SHOULDER[i].height);
        bool lit = R36ButtonDown(SHOULDER_BUTTON[i]);
        DrawRectangleRounded(r, 0.5f, 8, lit ? LIT : (Color){228, 229, 234, 255});
        DrawRectangleRoundedLinesEx(r, 0.5f, 8, fmaxf(1, U(1)), SHELL_EDGE);
        Text(SHOULDER_LABEL[i], (Vector2){r.x + r.width / 2, r.y + U(9)}, U(10), lit ? BLACK : LABEL);
    }
}

static void Shell(void) {
    DrawRectangleRounded((Rectangle){body.x + U(2), body.y + U(6), body.width, body.height}, 0.07f, 12, Fade(BLACK, 0.45f));
    DrawRectangleRounded(body, 0.07f, 12, SHELL);
    DrawRectangleRoundedLinesEx(body, 0.07f, 12, fmaxf(1, U(1.5f)), SHELL_EDGE);
    DrawRectangleRounded(R(BEZEL.x, BEZEL.y, BEZEL.width, BEZEL.height), 0.03f, 8, (Color){20, 20, 24, 255});
    DrawRectangleRec(R36SkinScreenRect(), BLACK);

    // The embossed panels of the front, as faint lines.
    float t = fmaxf(1, U(1.2f));
    Vector2 left[] = {P(6, 350), P(70, 350), P(82, 360), P(118, 360), P(132, 374), P(132, 462), P(116, 478),
                      P(24, 478), P(6, 496)};
    Vector2 right[] = {P(424, 350), P(360, 350), P(348, 360), P(312, 360), P(298, 374), P(298, 462), P(314, 478),
                       P(406, 478), P(424, 496)};
    for (int i = 0; i + 1 < (int)(sizeof left / sizeof left[0]); i++) {
        DrawLineEx(left[i], left[i + 1], t, PANEL_LINE);
        DrawLineEx(right[i], right[i + 1], t, PANEL_LINE);
    }
    Vector2 bottom[] = {P(150, 615), P(168, 596), P(262, 596), P(280, 615)};
    for (int i = 0; i < 3; i++) DrawLineEx(bottom[i], bottom[i + 1], t, PANEL_LINE);
}

static void DPad(void) {
    Vector2 c = P(DPAD_X, DPAD_Y);
    float len = U(DPAD_LEN), arm = U(DPAD_ARM), sh = U(2.5f);
    Rectangle hz = {c.x - len / 2, c.y - arm / 2, len, arm}, vt = {c.x - arm / 2, c.y - len / 2, arm, len};
    DrawRectangleRounded((Rectangle){hz.x - U(3), hz.y - U(3), hz.width + U(6), hz.height + U(6)}, 0.3f, 8, (Color){232, 233, 238, 255});
    DrawRectangleRounded((Rectangle){vt.x - U(3), vt.y - U(3), vt.width + U(6), vt.height + U(6)}, 0.3f, 8, (Color){232, 233, 238, 255});
    DrawRectangleRounded((Rectangle){hz.x, hz.y + sh, hz.width, hz.height}, 0.25f, 8, KEY_EDGE);
    DrawRectangleRounded((Rectangle){vt.x, vt.y + sh, vt.width, vt.height}, 0.25f, 8, KEY_EDGE);
    DrawRectangleRounded(hz, 0.25f, 8, KEY);
    DrawRectangleRounded(vt, 0.25f, 8, KEY);
    float d = len / 2 - arm / 2;
    struct { R36Button b; float dx, dy; } dirs[4] = {{R36_UP, 0, -1}, {R36_DOWN, 0, 1}, {R36_LEFT, -1, 0}, {R36_RIGHT, 1, 0}};
    for (int i = 0; i < 4; i++) {
        Vector2 p = {c.x + dirs[i].dx * d, c.y + dirs[i].dy * d};
        bool lit = R36ButtonDown(dirs[i].b);
        if (lit) DrawRectangleRounded((Rectangle){p.x - arm / 2, p.y - arm / 2, arm, arm}, 0.25f, 8, LIT);
        // a small arrow pointing outwards
        float a = arm * 0.2f;
        Vector2 tip = {p.x + dirs[i].dx * a, p.y + dirs[i].dy * a};
        Vector2 b1 = {p.x - dirs[i].dx * a * 0.6f - dirs[i].dy * a, p.y - dirs[i].dy * a * 0.6f + dirs[i].dx * a};
        Vector2 b2 = {p.x - dirs[i].dx * a * 0.6f + dirs[i].dy * a, p.y - dirs[i].dy * a * 0.6f - dirs[i].dx * a};
        Color mark = lit ? BLACK : KEY_MARK;
        DrawTriangle(tip, b1, b2, mark);
        DrawTriangle(tip, b2, b1, mark);
    }
    DrawCircleV(c, arm * 0.22f, (Color){238, 239, 243, 255});
}

static void SmallKey(Rectangle r, const char *label, float labelY, bool lit) {
    DrawRectangleRounded((Rectangle){r.x, r.y + U(2), r.width, r.height}, 0.9f, 8, KEY_EDGE);
    DrawRectangleRounded(r, 0.9f, 8, lit ? LIT : KEY);
    DrawRectangleRoundedLinesEx(r, 0.9f, 8, fmaxf(1, U(0.8f)), KEY_EDGE);
    Text(label, (Vector2){r.x + r.width / 2, labelY}, U(10), LABEL);
}

static void FaceButtons(void) {
    float r = FaceRadius();
    if (!phone) DrawCircleV(P(ABXY_X, ABXY_Y), U(ABXY_D * 0.55f), (Color){236, 237, 241, 255});
    for (int i = 0; i < 4; i++) {
        Vector2 c = FaceButton(i);
        bool lit = R36ButtonDown(FACE_BUTTON[i]);
        DrawCircleV((Vector2){c.x, c.y + U(2.5f)}, r, KEY_EDGE);
        DrawCircleV(c, r, lit ? LIT : KEY);
        DrawCircleLinesV(c, r, KEY_EDGE);
        Letter(FACE_LABEL[i][0], c, r * 1.05f, lit ? BLACK : FACE_COLOR[i]);
    }
}

static void Grille(void) {
    Vector2 c = P(CENTER_X, GRILLE_Y);
    float r = U(GRILLE_R);
    DrawCircleV(c, r, (Color){238, 239, 243, 255});
    DrawCircleLinesV(c, r, KEY_EDGE);
    // a football: a pentagon in the middle and lines to the edge
    Vector2 pent[5];
    for (int i = 0; i < 5; i++) {
        float a = -PI / 2 + i * 2 * PI / 5;
        pent[i] = (Vector2){c.x + cosf(a) * r * 0.33f, c.y + sinf(a) * r * 0.33f};
    }
    for (int i = 0; i < 5; i++) {
        DrawLineEx(pent[i], pent[(i + 1) % 5], fmaxf(1, U(0.8f)), KEY_EDGE);
        Vector2 out = {c.x + (pent[i].x - c.x) * 2.9f, c.y + (pent[i].y - c.y) * 2.9f};
        DrawLineEx(pent[i], out, fmaxf(1, U(0.8f)), KEY_EDGE);
    }
    DrawCircleV(c, U(2.2f), (Color){60, 62, 70, 255});
}

static const Color RING_OFF = {206, 208, 216, 255};   // the unlit plastic ring

static void Sticks(void) {
    for (int s = 0; s < (phone ? 1 : 2); s++) {
        Vector2 c = phone ? ph.stick : StickAt(s);
        float ring = phone ? ph.ring : U(STICK_RING);
        // the light ring: the game's 8 stick lights (lights.c), blended around the ring as the real diffuser does.
        // Light 0 is at about 8 o'clock (150 degrees here: 0 is 3 o'clock, angles go clockwise), 45 degrees apart.
        Vector2 v = R36Stick(s);
        const Color *led = R36InternalStickLights();
        int seg = 96;
        for (int i = 0; i < seg; i++) {
            float a0 = 360.0f * i / seg, a1 = 360.0f * (i + 1) / seg + 0.6f;
            float at = (a0 + 180.0f / seg - 150.0f) / 45.0f;   // position in lights, 0..8
            at -= floorf(at / R36_STICK_LIGHTS) * R36_STICK_LIGHTS;
            int k = (int)at;
            Color lit = ColorLerp(led[k % R36_STICK_LIGHTS], led[(k + 1) % R36_STICK_LIGHTS], at - k);
            float glow = fmaxf(lit.r, fmaxf(lit.g, lit.b)) / 255.0f;
            Color full = glow > 0 ? (Color){(unsigned char)(lit.r / glow), (unsigned char)(lit.g / glow), (unsigned char)(lit.b / glow), 255} : RING_OFF;
            DrawRing(c, ring * 0.82f, ring, a0, a1, 2, ColorLerp(RING_OFF, full, sqrtf(glow)));
            if (glow > 0.02f) DrawRing(c, ring, ring * 1.14f, a0, a1, 2, Fade(full, 0.35f * glow));
        }
        DrawCircleV(c, ring * 0.82f, (Color){226, 227, 233, 255});
        DrawCircleLinesV(c, ring, KEY_EDGE);
        // the cap moves with the stick
        float travel = phone ? 0.5f : 0.28f;   // (seen under a thumb)
        Vector2 capC = {c.x + v.x * ring * travel, c.y + v.y * ring * travel};
        float cap = phone ? ph.cap : U(STICK_CAP);
        bool pressed = R36ButtonDown(s == 0 ? R36_L3 : R36_R3);
        DrawCircleV((Vector2){capC.x, capC.y + U(3)}, cap, Fade(BLACK, 0.18f));
        DrawCircleV(capC, cap, pressed ? LIT : KEY);
        DrawCircleV((Vector2){capC.x - cap * 0.15f, capC.y - cap * 0.15f}, cap * 0.75f, pressed ? LIT : WHITE);
        DrawCircleLinesV(capC, cap, KEY_EDGE);
    }
}

void R36SkinDraw(void) {
    ClearBackground(BG);
    if (phone) {
        DrawRectangleRec(ph.screen, BLACK);
        Sticks();
        FaceButtons();
        for (int i = 0; i < 2; i++)
            SmallKey(Pill(i), i == 0 ? "SELECT" : "START", Pill(i).y + Pill(i).height + U(12), R36ButtonDown(i == 0 ? R36_SELECT : R36_START));
        return;
    }
    Shoulders();
    Shell();
    DPad();
    SmallKey(Pill(0), "SELECT", PILL_Y * k + body.y + U(17), R36ButtonDown(R36_SELECT));
    SmallKey(Pill(1), "START", PILL_Y * k + body.y + U(17), R36ButtonDown(R36_START));
    SmallKey(R(CENTER_X - 15, FN_Y - 7, 30, 14), "FN", FN_Y * k + body.y + U(17), false);   // FN: not a game button
    FaceButtons();
    Grille();
    Sticks();
    R36SkinDrawHelp();
}

void R36SkinDrawHelp(void) {
    static const char *lines[] = {
        "Arrows: d-pad  Z: A  X: B  A: X  S: Y",
        "Q W: L1 R1  1 2: L2 R2  Enter: START",
        "Backspace: SELECT  I J K L: right stick",
#if defined(R36_TARGET_WEB)
        "or tap the buttons",
#else
        "F12: screenshot",
#endif
    };
    const int count = (int)(sizeof lines / sizeof lines[0]);
    int fs = GetScreenWidth() >= 1300 ? 16 : 8;
    float lineH = fs * 1.5f, top = body.y + body.height + fs * 0.75f;
    if (top + count * lineH > GetScreenHeight()) top = GetScreenHeight() - count * lineH;   // keep all lines visible
    for (int i = 0; i < count; i++) {
        int size = R36FitText(lines[i], fs, GetScreenWidth() - 16);
        Text(lines[i], (Vector2){GetScreenWidth() / 2.0f, top + lineH * (i + 0.5f)}, (float)size, HELP);
    }
}

// The joystick's thumb: the stick, and the d-pad too (8-way), as many games only read the d-pad.
static void PhoneStick(Vector2 p, bool *buttons, Vector2 *stick) {
    Vector2 v = Vector2Scale(Vector2Subtract(p, ph.stick), 1.0f / (ph.ring * 0.8f));
    float len = Vector2Length(v);
    if (len < 0.2f) return;
    if (len > 1) v = Vector2Normalize(v);
    *stick = v;
    if (len < 0.45f) return;
    Vector2 n = Vector2Normalize(v);
    if (n.x > 0.38f) buttons[R36_RIGHT] = true;
    if (n.x < -0.38f) buttons[R36_LEFT] = true;
    if (n.y > 0.38f) buttons[R36_DOWN] = true;
    if (n.y < -0.38f) buttons[R36_UP] = true;
}

static bool OnPill(Vector2 p, int i, float margin) {
    Rectangle r = Pill(i);
    return CheckCollisionPointRec(p, (Rectangle){r.x - margin, r.y - margin, r.width + 2 * margin, r.height + 2 * margin});
}

void R36SkinFingers(const R36Finger *f, int count, bool *buttons, Vector2 *sticks) {
    if (!phone) {
        for (int i = 0; i < count; i++) R36SkinTouch(f[i].at, buttons, sticks);
        return;
    }
    enum { NOBODY = -2 };
    static int owner = NOBODY, known[16], knownCount;
    bool here = false;
    for (int i = 0; i < count; i++) here = here || f[i].id == owner;
    if (!here) owner = NOBODY;
    for (int i = 0; i < count; i++) {
        bool landed = true;
        for (int j = 0; j < knownCount; j++) landed = landed && known[j] != f[i].id;
        // anywhere near the joystick will do: nobody looks at their thumb
        if (landed && owner == NOBODY && !OnPill(f[i].at, 0, U(6)) && Vector2Distance(f[i].at, ph.stick) < ph.ring * 1.6f) owner = f[i].id;
        if (f[i].id == owner) { PhoneStick(f[i].at, buttons, &sticks[0]); continue; }
        // a thumb between two buttons holds both
        for (int b = 0; b < 4; b++) if (Vector2Distance(f[i].at, FaceButton(b)) < ph.faceR * 1.3f) buttons[FACE_BUTTON[b]] = true;
        for (int b = 0; b < 2; b++) if (OnPill(f[i].at, b, U(6))) buttons[b == 0 ? R36_SELECT : R36_START] = true;
    }
    knownCount = 0;
    for (int i = 0; i < count && knownCount < 16; i++) known[knownCount++] = f[i].id;
}

void R36SkinTouch(Vector2 p, bool *buttons, Vector2 *sticks) {
    // D-pad: 8-way, by direction from its centre.
    Vector2 dv = Vector2Subtract(p, P(DPAD_X, DPAD_Y));
    if (Vector2Length(dv) < U(DPAD_LEN * 0.62f)) {
        if (Vector2Length(dv) > U(DPAD_ARM * 0.25f)) {
            Vector2 n = Vector2Normalize(dv);
            if (n.x > 0.38f) buttons[R36_RIGHT] = true;
            if (n.x < -0.38f) buttons[R36_LEFT] = true;
            if (n.y > 0.38f) buttons[R36_DOWN] = true;
            if (n.y < -0.38f) buttons[R36_UP] = true;
        }
        return;
    }
    for (int i = 0; i < 4; i++) {
        if (Vector2Distance(p, FaceButton(i)) < U(ABXY_R * 1.25f)) { buttons[FACE_BUTTON[i]] = true; return; }
    }
    for (int s = 0; s < 2; s++) {
        Vector2 v = Vector2Subtract(p, StickAt(s));
        if (Vector2Length(v) < U(STICK_RING * 1.15f)) {
            v = Vector2Scale(v, 1.0f / U(STICK_RING * 0.8f));
            if (Vector2Length(v) > 1) v = Vector2Normalize(v);
            sticks[s] = v;
            return;
        }
    }
    for (int i = 0; i < 2; i++) {
        Rectangle r = Pill(i);
        Rectangle hit = {r.x - U(8), r.y - U(8), r.width + U(16), r.height + U(16)};
        if (CheckCollisionPointRec(p, hit)) { buttons[i == 0 ? R36_SELECT : R36_START] = true; return; }
    }
    for (int i = 0; i < 4; i++) {
        Rectangle r = R(SHOULDER[i].x, SHOULDER[i].y - 6, SHOULDER[i].width, SHOULDER[i].height + 6);
        if (CheckCollisionPointRec(p, r)) { buttons[SHOULDER_BUTTON[i]] = true; return; }
    }
}
