// Star Catcher: move the basket with the d-pad or the stick and catch the falling stars.
// Missing a star or catching a bomb costs a heart. Big rainbow stars are worth 5 points.
#include "r36.h"

#include <stdlib.h>

#define MAX_THINGS 64
#define MAX_SPARKS 256
#define BASKET_Y 690
#define BASKET_WIDTH 150

typedef enum { TITLE, PLAYING, GAME_OVER } Screen;
typedef enum { STAR, BIG_STAR, BOMB } Kind;

typedef struct { bool alive; Kind kind; Vector2 pos; float speed, spin, angle; } Thing;
typedef struct { bool alive; Vector2 pos, vel; float life; Color color; } Spark;

static Screen screen = TITLE;
static Thing things[MAX_THINGS];
static Spark sparks[MAX_SPARKS];
static float basketX = 512;
static int score, best, lives, combo;
static float spawnTimer, playTime, shake;
static Vector2 sky[120];   // background stars

// ---------------------------------------------------------------------------------------------------------- drawing

static void DrawStarShape(Vector2 c, float outer, float inner, float angle, Color color) {
    Vector2 points[12];
    points[0] = c;
    for (int i = 0; i <= 10; i++) {
        float a = angle - i * PI / 5;            // going backwards = counter-clockwise on screen
        float r = (i % 2 == 0) ? outer : inner;
        points[i + 1] = (Vector2){c.x + cosf(a - PI / 2) * r, c.y + sinf(a - PI / 2) * r};
    }
    DrawTriangleFan(points, 12, color);
}

static void DrawBomb(Vector2 c, float angle) {
    DrawCircleV(c, 24, (Color){40, 40, 52, 255});
    DrawCircleV((Vector2){c.x - 8, c.y - 8}, 7, (Color){90, 90, 110, 255});
    Vector2 fuse = {c.x + 14, c.y - 22};
    DrawLineEx((Vector2){c.x + 8, c.y - 18}, fuse, 4, BROWN);
    float flicker = 6 + 3 * sinf(angle * 9);
    DrawCircleV(fuse, flicker, ORANGE);
    DrawCircleV(fuse, flicker * 0.5f, YELLOW);
}

static Color Rainbow(float t) { return ColorFromHSV(fmodf(t * 240, 360), 0.7f, 1.0f); }

static void DrawBasket(float x) {
    float y = BASKET_Y;
    DrawRectangleRounded((Rectangle){x - BASKET_WIDTH / 2, y, BASKET_WIDTH, 44}, 0.4f, 8, (Color){160, 98, 46, 255});
    for (int i = 0; i < 4; i++) {   // weave
        DrawLineEx((Vector2){x - BASKET_WIDTH / 2 + 8, y + 10 + i * 9}, (Vector2){x + BASKET_WIDTH / 2 - 8, y + 10 + i * 9},
                   3, (Color){120, 70, 30, 255});
    }
    DrawRectangleRounded((Rectangle){x - BASKET_WIDTH / 2 - 8, y - 8, BASKET_WIDTH + 16, 14}, 0.6f, 8,
                         (Color){196, 128, 64, 255});
}

static void DrawCentered(const char *text, int y, int size, Color color) {
    size = R36FitText(text, size, R36_SCREEN_WIDTH - 48);
    DrawText(text, (R36_SCREEN_WIDTH - MeasureText(text, size)) / 2, y, size, color);
}

static void DrawCenteredHint(const char *hint, int y, int size, Color color) {   // text with button glyphs
    R36DrawHint(hint, (R36_SCREEN_WIDTH - R36MeasureHint(hint, size)) / 2.0f, (float)y, size, color);
}

// ---------------------------------------------------------------------------------------------------------- game

static void Burst(Vector2 at, Color color, int count) {
    for (int i = 0; i < MAX_SPARKS && count > 0; i++) {
        if (sparks[i].alive) continue;
        float a = GetRandomValue(0, 360) * DEG2RAD, s = (float)GetRandomValue(80, 320);
        sparks[i] = (Spark){true, at, {cosf(a) * s, sinf(a) * s - 120}, 0.6f + GetRandomValue(0, 40) / 100.0f, color};
        count--;
    }
}

static void Spawn(void) {
    for (int i = 0; i < MAX_THINGS; i++) {
        if (things[i].alive) continue;
        int roll = GetRandomValue(1, 100);
        Kind kind = roll <= 6 ? BIG_STAR : (roll <= 6 + (int)fminf(30, 10 + playTime / 4) ? BOMB : STAR);
        float speed = 170 + playTime * 4 + GetRandomValue(0, 90);
        things[i] = (Thing){true, kind, {(float)GetRandomValue(60, R36_SCREEN_WIDTH - 60), -40}, speed,
                            GetRandomValue(-200, 200) / 100.0f, 0};
        return;
    }
}

static void StartGame(void) {
    for (int i = 0; i < MAX_THINGS; i++) things[i].alive = false;
    score = 0;
    lives = 3;
    combo = 0;
    playTime = 0;
    spawnTimer = 0;
    basketX = R36_SCREEN_WIDTH / 2.0f;
    screen = PLAYING;
    R36PlaySfx(R36_SFX_BLIP);
    R36StickLightEffect(R36_LIGHTS_SPIN, (Color){60, 90, 255, 255}, 0.6f);   // a calm blue light going round
}

static void LoseLife(Vector2 at) {
    lives--;
    combo = 0;
    shake = 0.35f;
    if (lives <= 0) {
        screen = GAME_OVER;
        R36StickLightEffect(R36_LIGHTS_BREATHE, RED, 0.5f);
        if (score > best) {
            best = score;
            R36SaveNumber("best", best);
        }
        R36Log("game over, score %d (best %d)", score, best);
    }
}

static void Init(void) {
    for (int i = 0; i < 120; i++) {
        sky[i] = (Vector2){(float)GetRandomValue(0, R36_SCREEN_WIDTH), (float)GetRandomValue(0, 620)};
    }
    best = R36LoadNumber("best", 0);
    lives = 3;
    R36StickLightEffect(R36_LIGHTS_RAINBOW, WHITE, 0.25f);   // the title: a slow rainbow
}

static void UpdateThings(float dt) {
    spawnTimer -= dt;
    if (spawnTimer <= 0) {
        Spawn();
        spawnTimer = fmaxf(0.28f, 0.9f - playTime * 0.012f);
    }
    for (int i = 0; i < MAX_THINGS; i++) {
        Thing *t = &things[i];
        if (!t->alive) continue;
        t->pos.y += t->speed * dt;
        t->angle += t->spin * dt;
        bool inBasket = t->pos.y > BASKET_Y - 10 && t->pos.y < BASKET_Y + 30 && fabsf(t->pos.x - basketX) < BASKET_WIDTH / 2 + 10;
        if (inBasket) {
            t->alive = false;
            if (t->kind == BOMB) {
                R36PlaySfx(R36_SFX_EXPLOSION);
                R36Vibrate(0.35f);   // a big buzz for a bomb
                R36FlashStickLights(ORANGE, 0.12f, 3);
                Burst(t->pos, ORANGE, 40);
                LoseLife(t->pos);
            } else if (t->kind == BIG_STAR) {
                score += 5;
                R36PlaySfx(R36_SFX_POWERUP);
                Burst(t->pos, Rainbow(playTime), 40);
                R36FlashStickLights(WHITE, 0.08f, 3);
            } else {
                score += 1;
                combo++;
                R36PlaySfxPitch(R36_SFX_COIN, 1.0f + fminf(combo, 12) * 0.05f);
                Burst(t->pos, GOLD, 16);
                R36FlashStickLights(GOLD, 0.1f, 1);
            }
        } else if (t->pos.y > R36_SCREEN_HEIGHT + 40) {
            t->alive = false;
            if (t->kind != BOMB) {
                R36PlaySfx(R36_SFX_HIT);
                R36Vibrate(0.12f);   // a short one for a missed star
                R36FlashStickLights(RED, 0.15f, 2);
                LoseLife(t->pos);
            }
        }
    }
}

static void Update(float dt) {
    for (int i = 0; i < MAX_SPARKS; i++) {
        Spark *s = &sparks[i];
        if (!s->alive) continue;
        s->pos = Vector2Add(s->pos, Vector2Scale(s->vel, dt));
        s->vel.y += 600 * dt;
        s->life -= dt;
        if (s->life <= 0) s->alive = false;
    }
    shake = fmaxf(0, shake - dt);

    if (screen == TITLE || screen == GAME_OVER) {
        if (R36ButtonPressed(R36_A) || R36ButtonPressed(R36_START)) StartGame();
        return;
    }
    playTime += dt;
    float speed = R36ButtonDown(R36_B) ? 900 : 620;   // hold B to run
    basketX += R36Stick(0).x * speed * dt;
    basketX = Clamp(basketX, BASKET_WIDTH / 2.0f, R36_SCREEN_WIDTH - BASKET_WIDTH / 2.0f);
    UpdateThings(dt);
}

static void Draw(void) {
    float time = (float)GetTime();
    DrawRectangleGradientV(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, (Color){12, 14, 48, 255}, (Color){70, 40, 110, 255});
    for (int i = 0; i < 120; i++) {
        float twinkle = 0.4f + 0.6f * fabsf(sinf(time * 1.3f + i));
        DrawCircleV(sky[i], 1.5f + (i % 3), Fade(WHITE, twinkle * 0.8f));
    }
    DrawRectangle(0, BASKET_Y + 44, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, (Color){30, 60, 40, 255});

    Vector2 offset = {shake > 0 ? GetRandomValue(-8, 8) * shake * 2 : 0, 0};
    for (int i = 0; i < MAX_THINGS; i++) {
        Thing *t = &things[i];
        if (!t->alive) continue;
        Vector2 p = Vector2Add(t->pos, offset);
        if (t->kind == BOMB) DrawBomb(p, t->angle);
        else if (t->kind == BIG_STAR) DrawStarShape(p, 40, 17, t->angle, Rainbow(time + i));
        else DrawStarShape(p, 26, 11, t->angle, GOLD);
    }
    for (int i = 0; i < MAX_SPARKS; i++) {
        if (sparks[i].alive) DrawCircleV(sparks[i].pos, 4, Fade(sparks[i].color, fminf(1, sparks[i].life * 2)));
    }
    if (screen == PLAYING) DrawBasket(basketX + offset.x);

    // Score and hearts
    DrawText(TextFormat("SCORE %d", score), 24, 20, 32, RAYWHITE);
    DrawText(TextFormat("BEST %d", best), 24, 64, 16, (Color){190, 190, 230, 255});
    for (int i = 0; i < 3; i++) {
        DrawStarShape((Vector2){R36_SCREEN_WIDTH - 40 - i * 50.0f, 44}, 20, 9, 0, i < lives ? RED : Fade(GRAY, 0.4f));
    }

    if (screen == TITLE) {
        DrawCentered("STAR CATCHER", 220, 72, GOLD);
        DrawCentered("Catch the stars, dodge the bombs!", 330, 24, RAYWHITE);
        if (fmodf(time, 1.0f) < 0.6f) DrawCenteredHint("Press {A} to start", 430, 32, (Color){255, 230, 120, 255});
        DrawCenteredHint("{DPAD} move    hold {B} run", 524, 24, (Color){190, 190, 230, 255});
    } else if (screen == GAME_OVER) {
        DrawCentered("GAME OVER", 240, 72, (Color){255, 120, 120, 255});
        DrawCentered(TextFormat("You caught %d points", score), 350, 32, RAYWHITE);
        if (score >= best && score > 0) DrawCentered("NEW BEST SCORE!", 400, 32, GOLD);
        if (fmodf(time, 1.0f) < 0.6f) DrawCenteredHint("Press {A} to play again", 470, 32, (Color){255, 230, 120, 255});
    }
}

int main(void) {
    return R36Run((R36Game){.title = "Star Catcher", .init = Init, .update = Update, .draw = Draw});
}
