// Button Test: shows which R36 buttons are pressed, the sticks, and the raw raylib gamepad buttons and axes.
// Used to check that the console's buttons match their labels (see R36_PADMAP in sdk/src/r36.c).
#include "r36.h"

static void Update(float dt) {
    for (int b = 0; b < R36_BUTTON_COUNT; b++) {
        if (R36ButtonPressed((R36Button)b)) R36Log("pressed %s", R36ButtonName((R36Button)b));
    }
    for (int g = 0; g < 4; g++) {
        if (!IsGamepadAvailable(g)) continue;
        for (int r = 1; r < 18; r++) {
            if (IsGamepadButtonPressed(g, r)) R36Log("raw gamepad %d button %d", g, r);
        }
    }
}

// Text sizes are for the studio font (Press Start 2P: every letter is about `size` pixels wide), so lines are kept
// short enough for the 1024-pixel canvas and read on the console's small screen.
static void DrawCentered(const char *text, float cx, int y, int size, Color color) {
    DrawText(text, (int)(cx - MeasureText(text, size) / 2.0f), y, size, color);
}

static void Draw(void) {
    ClearBackground((Color){24, 26, 40, 255});
    R36DrawHint("Press every button.  Hold {START}+{SELECT} to quit", 40, 36, 16, RAYWHITE);
    for (int b = 0; b < R36_BUTTON_COUNT; b++) {
        int x = 40 + (b % 4) * 240, y = 100 + (b / 4) * 90;
        bool on = R36ButtonDown((R36Button)b);
        DrawRectangleRounded((Rectangle){(float)x, (float)y, 220, 70}, 0.3f, 8, on ? GOLD : (Color){60, 64, 88, 255});
        DrawCentered(R36ButtonName((R36Button)b), x + 110.0f, y + 23, 24, on ? BLACK : RAYWHITE);
    }
    for (int s = 0; s < 2; s++) {
        Vector2 c = {200.0f + s * 360, 560}, v = R36Stick(s);
        DrawCircleLinesV(c, 80, RAYWHITE);
        DrawCircleV(Vector2Add(c, Vector2Scale(v, 80)), 16, GOLD);
        DrawCentered(s ? "RIGHT STICK" : "LEFT STICK", c.x, 660, 16, RAYWHITE);
        DrawCentered(TextFormat("%+.2f %+.2f", v.x, v.y), c.x, 688, 16, LIGHTGRAY);
    }
    int y = 480;
    for (int g = 0; g < 4; g++) {
        if (!IsGamepadAvailable(g)) continue;
        DrawText(TextFormat("PAD %d", g), 780, y, 16, RAYWHITE);
        y += 22;
        DrawText(TextFormat("%.14s", GetGamepadName(g)), 780, y, 16, LIGHTGRAY);   // 14 letters fit
        y += 28;
        for (int a = 0; a < GetGamepadAxisCount(g) && a < 6; a++) {
            DrawText(TextFormat("AXIS %d %+.2f", a, GetGamepadAxisMovement(g, a)), 780, y, 16, LIGHTGRAY);
            y += 22;
        }
        const char *raw = "RAW";
        for (int r = 1; r < 18; r++) if (IsGamepadButtonDown(g, r)) raw = TextFormat("%s %d", raw, r);
        DrawText(raw, 780, y, 16, GOLD);
        y += 30;
    }
}

int main(void) { return R36Run((R36Game){.title = "Button Test", .update = Update, .draw = Draw}); }
