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

static void Draw(void) {
    ClearBackground((Color){24, 26, 40, 255});
    DrawText("Press every button (hold START + SELECT to quit)", 40, 30, 28, RAYWHITE);
    for (int b = 0; b < R36_BUTTON_COUNT; b++) {
        int x = 40 + (b % 4) * 240, y = 100 + (b / 4) * 90;
        bool on = R36ButtonDown((R36Button)b);
        DrawRectangleRounded((Rectangle){(float)x, (float)y, 220, 70}, 0.3f, 8, on ? GOLD : (Color){60, 64, 88, 255});
        DrawText(R36ButtonName((R36Button)b), x + 20, y + 20, 32, on ? BLACK : RAYWHITE);
    }
    for (int s = 0; s < 2; s++) {
        Vector2 c = {200.0f + s * 360, 560}, v = R36Stick(s);
        DrawCircleLinesV(c, 80, RAYWHITE);
        DrawCircleV(Vector2Add(c, Vector2Scale(v, 80)), 16, GOLD);
        DrawText(TextFormat("%s stick %.2f %.2f", s ? "right" : "left", v.x, v.y), (int)c.x - 90, 660, 22, RAYWHITE);
    }
    int y = 470;
    for (int g = 0; g < 4; g++) {
        if (!IsGamepadAvailable(g)) continue;
        DrawText(TextFormat("pad %d: %s", g, GetGamepadName(g)), 760, y, 20, LIGHTGRAY);
        y += 26;
        for (int a = 0; a < GetGamepadAxisCount(g) && a < 6; a++) {
            DrawText(TextFormat("axis %d: %+.2f", a, GetGamepadAxisMovement(g, a)), 760, y, 20, LIGHTGRAY);
            y += 24;
        }
        const char *raw = "raw:";
        for (int r = 1; r < 18; r++) if (IsGamepadButtonDown(g, r)) raw = TextFormat("%s %d", raw, r);
        DrawText(raw, 760, y, 20, GOLD);
        y += 30;
    }
}

int main(void) { return R36Run((R36Game){.title = "Button Test", .update = Update, .draw = Draw}); }
