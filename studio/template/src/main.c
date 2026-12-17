// @TITLE@
// Move the blob with the d-pad or the stick. Press A to change its colour.
#include "r36.h"

// Things you can change to try out:
#define SPEED 400        // how fast the blob moves (pixels per second)
#define SIZE 60          // how big the blob is

static Vector2 blob = {512, 384};   // where the blob is (the screen is 1024 wide and 768 tall)
static Color blobColor = ORANGE;

static void Update(float dt) {
    // Move with the stick (or the d-pad). dt is the time since the last frame, so the speed is always the same.
    Vector2 move = R36Stick(0);
    blob.x += move.x * SPEED * dt;
    blob.y += move.y * SPEED * dt;
    blob.x = Clamp(blob.x, SIZE, R36_SCREEN_WIDTH - SIZE);
    blob.y = Clamp(blob.y, SIZE, R36_SCREEN_HEIGHT - SIZE);

    if (R36ButtonPressed(R36_A)) {
        blobColor = ColorFromHSV((float)GetRandomValue(0, 360), 0.8f, 1.0f);
        R36PlaySfx(R36_SFX_JUMP);
    }
}

static void Draw(void) {
    ClearBackground((Color){30, 34, 60, 255});
    DrawCircleV(blob, SIZE, blobColor);
    DrawCircleV((Vector2){blob.x - 20, blob.y - 12}, 10, WHITE);   // eyes
    DrawCircleV((Vector2){blob.x + 20, blob.y - 12}, 10, WHITE);
    DrawCircleV((Vector2){blob.x - 18, blob.y - 10}, 5, BLACK);
    DrawCircleV((Vector2){blob.x + 22, blob.y - 10}, 5, BLACK);
    DrawText("@TITLE@", 30, 30, R36FitText("@TITLE@", 40, 960), RAYWHITE);
    R36DrawHint("{DPAD} move   {A} new colour", 30, 88, 16, LIGHTGRAY);   // buttons as glyphs, never letters
}

int main(void) {
    return R36Run((R36Game){.title = "@TITLE@", .update = Update, .draw = Draw});
}
