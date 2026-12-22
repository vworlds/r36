// mouse.c - the mouse, for tools (R36Game.mouse) and the SDK's own pages (the character editor, the on-screen keyboard,
// the power menu): where it is on the 1024x768 screen, and button hints that can be clicked. A mouse is found while
// running: there may be one on any platform (the console's OTG port takes USB mice), and none on any.
#include "r36_internal.h"

typedef struct { Rectangle at; R36Button button; } Target;

static R36Mouse M;
static Target targets[32];   // the hints drawn in the last frame by the page on top
static int targetCount;
static bool pageOpen;        // one of the SDK's pages was drawn in the last frame
static int held = -1;        // the button whose hint is being clicked
static bool wasDown, seen;
static Vector2 last;

R36Mouse *R36InternalMouse(void) { return &M; }

void R36InternalMousePage(void) {
    pageOpen = true;
    targetCount = 0;   // what is under it cannot be clicked
}

void R36InternalMouseTarget(Rectangle at, R36Button button) {
    if (targetCount < (int)(sizeof targets / sizeof targets[0])) targets[targetCount++] = (Target){at, button};
}

// point: on the 1024x768 screen. buttons: what is pressed so far; the button of a clicked hint is added.
void R36InternalMouseUpdate(Vector2 point, bool down, float wheel, bool wanted, bool *buttons) {
    bool inside = CheckCollisionPointRec(point, (Rectangle){0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT});
    bool pressed = down && !wasDown;
    bool moved = seen && (fabsf(point.x - last.x) > 0.5f || fabsf(point.y - last.y) > 0.5f);
    if (moved || pressed || wheel != 0) M.active = true;
    for (int b = 0; b < R36_BUTTON_COUNT; b++) if (buttons[b]) M.active = false;   // the buttons are in use: it hides until it moves
    if (!inside || !(wanted || pageOpen)) M.active = false;
    M.x = point.x;
    M.y = point.y;
    M.down = M.active && down;
    M.pressed = M.active && pressed;
    M.wheel = M.active ? wheel : 0;
    for (int i = targetCount - 1; M.pressed && i >= 0; i--)
        if (CheckCollisionPointRec(point, targets[i].at)) {
            held = targets[i].button;
            M.pressed = false;   // used
        }
    if (!down) held = -1;
    if (held >= 0) buttons[held] = true;
    seen = true;
    wasDown = down;
    last = point;
    targetCount = 0;
    pageOpen = false;
}

bool R36InternalMouseOver(Rectangle r) { return M.active && CheckCollisionPointRec((Vector2){M.x, M.y}, r); }

void R36InternalMouseDraw(void) {   // on the console, which has no pointer of its own
    if (!M.active) return;
    Vector2 p = {M.x, M.y};
    Vector2 a = {p.x, p.y + 26}, b = {p.x + 19, p.y + 19};
    DrawTriangle(p, a, b, BLACK);
    DrawTriangle((Vector2){p.x + 2, p.y + 5}, (Vector2){p.x + 2, p.y + 22}, (Vector2){p.x + 14, p.y + 17}, WHITE);
}
