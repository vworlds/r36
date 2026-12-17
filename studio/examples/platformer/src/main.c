// Hill Hopper: a small platformer showing the r36 2D layer (r36_2d.h): scenes, a Tiled map with solid tiles,
// an animated hero with arcade physics, enemies from the map's objects, coins, a camera with a dead zone,
// parallax hills painted once into layers, text with an outline, tweens, timers and particles.
//
// Controls: left/right (d-pad or stick) to run, A to jump (hold for higher), Start to pause.
#include "r36.h"

#include <math.h>
#include <string.h>

#define W 512   // the canvas: drawn with big sharp pixels on the 1024x768 screen
#define H 384

// ------------------------------------------------------------------------------------------------ scenes
static void TitleCreate(void);
static void TitleUpdate(float dt);
static void GameCreate(void);
static void GameUpdate(float dt);
static const R36Scene TitleScene = {"title", TitleCreate, TitleUpdate};
static const R36Scene GameScene = {"game", GameCreate, GameUpdate};

static const R36TextStyle BIG = {.size = 40, .color = {255, 236, 120, 255}, .outline = {60, 30, 20, 255},
                                 .outlineWidth = 3, .align = R36_ALIGN_CENTER};
static const R36TextStyle SMALL = {.size = 20, .color = WHITE, .outline = {20, 30, 60, 255}, .outlineWidth = 2};

static int best;   // best score this session

// ------------------------------------------------------------------------------------------------ scenery
// Two hill layers painted once (R36AddLayer keeps them in cached tiles), moving slower than the world.
static void PaintHills(R36Layer *self) {
    bool far = self->tag == 0;
    Color c = far ? (Color){150, 196, 222, 255} : (Color){104, 170, 112, 255};
    float base = far ? 250 : 300, amp = far ? 60 : 40, freq = far ? 0.010f : 0.019f;
    for (int x = 0; x < (int)self->width; x += 4) {
        float top = base - amp * (0.6f * sinf(x * freq) + 0.4f * sinf(x * freq * 2.7f + 1));
        DrawRectangle(x, (int)top, 4, (int)(self->height - top), c);
    }
    if (far)   // a few clouds
        for (int i = 0; i < (int)self->width / 300; i++) {
            float cx = 120 + i * 300 + (i % 3) * 70, cy = 60 + (i % 4) * 22;
            DrawCircle((int)cx, (int)cy, 18, RAYWHITE);
            DrawCircle((int)cx + 20, (int)cy + 4, 14, RAYWHITE);
            DrawCircle((int)cx - 20, (int)cy + 5, 12, RAYWHITE);
        }
}

static void AddHills(float levelWidth) {
    for (int i = 0; i < 2; i++) {
        float factor = i == 0 ? 0.2f : 0.5f;
        R36Layer *l = R36AddLayer(R36ParallaxSize(levelWidth, factor), H, PaintHills);
        l->tag = i;
        l->depth = -20 + i;
        l->scrollFactorX = factor;
        l->scrollFactorY = 0;   // hills stay put vertically
    }
}

// ------------------------------------------------------------------------------------------------ title
static R36Text *pressText;

static void TitleCreate(void) {
    R36MainCamera()->background = (Color){120, 190, 240, 255};
    AddHills(W);
    R36Text *t = R36AddText(W / 2, 110, "HILL HOPPER", BIG);
    t->originX = 0.5f;
    t->angle = -3;
    R36Tween *tw = R36TweenTo(&t->angle, 3, 1.2f, R36_EASE_SINE_IN_OUT);
    tw->yoyo = true;
    tw->repeat = R36_LOOP;
    pressText = R36AddText(W / 2, 250, "press A to start", SMALL);
    pressText->originX = 0.5f;
    tw = R36TweenTo(&pressText->alpha, 0.2f, 0.6f, R36_EASE_SINE_IN_OUT);
    tw->yoyo = true;
    tw->repeat = R36_LOOP;
    if (best > 0) {
        R36Text *b = R36AddText(W / 2, 290, "", SMALL);
        R36SetText(b, "best: %d", best);
        b->originX = 0.5f;
    }
    R36Sprite *hero = R36AddSprite(W / 2, 200, "hero");
    R36Play(hero, "run");
    hero->scaleX = hero->scaleY = 3;
}

static void TitleUpdate(float dt) {
    if (R36ButtonPressed(R36_A) || R36ButtonPressed(R36_START)) {
        R36PlaySfx(R36_SFX_BLIP);
        R36StartScene(&GameScene, NULL);
    }
}

// ------------------------------------------------------------------------------------------------ game
static R36Tilemap *map;
static R36TileLayer *ground, *decor;
static R36Sprite *hero;
static R36Group *coins, *slimes;
static R36Emitter *sparks, *dust;
static R36Text *scoreText, *pauseText;
static int score, coinsLeft;
static bool dying, won;

static void Restart(void *unused) { R36StartScene(&TitleScene, NULL); }

static void Die(void) {
    if (dying || won) return;
    dying = true;
    R36PlaySfx(R36_SFX_HIT);
    R36Vibrate(0.3f);
    R36CameraShake(0.3f, 6);
    hero->body.vy = -350;
    hero->body.vx = 0;
    hero->body.collideWorldBounds = false;
    hero->tint = (Color){255, 120, 120, 255};
    R36CameraFollow(NULL, 0);
    hero->body.enabled = false;   // no more physics: it falls through everything (moved in GameUpdate)
    hero->data = (void *)1;       // marks "no more collisions" for the callbacks below
    R36CameraFade(1.2f, BLACK);
    R36After(1.4f, Restart, NULL);
}

static void TakeCoin(R36Sprite *h, R36Sprite *coin) {
    if (h->data) return;
    R36Destroy(coin);
    sparks->x = coin->x;
    sparks->y = coin->y;
    R36Burst(sparks, 10);
    R36PlaySfx(R36_SFX_COIN);
    score += 10;
    coinsLeft--;
    // the score jumps a little
    scoreText->scaleX = scoreText->scaleY = 1.3f;
    R36TweenTo(&scoreText->scaleX, 1, 0.25f, R36_EASE_BACK_OUT);
    R36TweenTo(&scoreText->scaleY, 1, 0.25f, R36_EASE_BACK_OUT);
}

static void HitSlime(R36Sprite *h, R36Sprite *slime) {
    if (h->data || !slime->active) return;
    bool stomp = h->body.vy > 0 && h->y < slime->y - 6;
    if (!stomp) {
        Die();
        return;
    }
    h->body.vy = -280;   // bounce off it
    slime->active = false;
    slime->body.enabled = false;
    R36Play(slime, "squash");
    R36TweenTo(&slime->scaleY, 0.2f, 0.15f, R36_EASE_QUAD_IN);
    R36Tween *t = R36TweenTo(&slime->alpha, 0, 0.3f, R36_EASE_LINEAR);
    t->delay = 0.2f;
    t->onComplete = R36Destroy;
    t->data = slime;
    dust->x = slime->x;
    dust->y = slime->y + 6;
    R36Burst(dust, 12);
    R36PlaySfx(R36_SFX_JUMP);
    R36Vibrate(0.08f);
    score += 50;
}

// Slimes walk until they hit a wall or reach an edge, then turn around.
static void SlimeOnTile(R36Sprite *slime, R36Sprite *unused) {
    if (slime->body.blocked.left) slime->body.vx = fabsf(slime->body.vx);
    if (slime->body.blocked.right) slime->body.vx = -fabsf(slime->body.vx);
}

static void GameCreate(void) {
    score = 0;
    dying = won = false;
    R36MainCamera()->background = (Color){120, 190, 240, 255};
    map = R36LoadTilemap("assets/level1.tmj");
    if (!map) return;
    float mw = map->widthPixels, mh = map->heightPixels;
    AddHills(mw);
    ground = R36AddTileLayer(map, "ground");
    decor = R36AddTileLayer(map, "decor");
    decor->depth = 1;
    R36SetGravity(0, 900);
    R36SetWorldBounds(0, -200, mw, mh + 400);

    R36MapObject start;
    R36FindMapObject(map, "start", &start);
    hero = R36AddSprite(start.x, start.y, "hero");
    R36EnableBody(hero);
    R36SetBodySize(hero, 10, 14, 3, 2);
    hero->body.maxVx = 160;
    hero->body.maxVy = 500;
    hero->body.dragX = 900;
    hero->body.collideWorldBounds = true;
    hero->depth = 5;
    R36AddCollider(hero, ground, NULL);

    coins = R36AddGroup();
    slimes = R36AddGroup();
    R36MapObject objs[128];
    int n = R36MapObjects(map, "objects", objs, 128);
    coinsLeft = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(objs[i].className, "coin") == 0) {
            R36Sprite *c = R36AddSprite(objs[i].x, objs[i].y, "coin");
            R36Play(c, "spin");
            R36EnableBody(c);
            c->body.allowGravity = false;
            c->body.immovable = true;
            // float up and down, each coin a bit later than the one before
            R36Tween *t = R36TweenTo(&c->y, c->y - 4, 0.8f, R36_EASE_SINE_IN_OUT);
            t->yoyo = true;
            t->repeat = R36_LOOP;
            t->delay = (i % 6) * 0.1f;
            R36GroupAdd(coins, c);
            coinsLeft++;
        } else if (strcmp(objs[i].className, "slime") == 0) {
            R36Sprite *s = R36AddSprite(objs[i].x + 8, objs[i].y + 8, "slime");
            R36Play(s, "wobble");
            R36EnableBody(s);
            R36SetBodySize(s, 14, 9, 1, 7);
            s->body.vx = -R36PropFloat(objs[i].props, "speed", 50);
            s->depth = 4;
            R36GroupAdd(slimes, s);
        }
    }
    R36AddCollider(slimes, ground, SlimeOnTile);
    R36AddOverlap(hero, coins, TakeCoin);
    R36AddOverlap(hero, slimes, HitSlime);

    sparks = R36AddEmitter(0, 0, (R36EmitterConfig){.width = 3, .height = 3, .speedMin = 40, .speedMax = 120,
                                                    .lifespan = 0.5f, .gravityY = 200,
                                                    .tints = {{255, 230, 90, 255}, {255, 255, 255, 255}}});
    sparks->depth = 6;
    sparks->blend = R36_BLEND_ADD;
    dust = R36AddEmitter(0, 0, (R36EmitterConfig){.width = 4, .height = 4, .speedMin = 20, .speedMax = 70,
                                                  .angleMin = 180, .angleMax = 360, .lifespan = 0.6f,
                                                  .scaleStart = 1.5f, .scaleEnd = 0.3f,
                                                  .tint = {120, 210, 90, 255}});
    dust->depth = 6;

    R36Camera *cam = R36MainCamera();
    R36CameraFollowEx(hero, 0.15f, 0.1f, 0, 40);
    R36CameraDeadzone(60, 80);
    R36CameraBounds(0, 0, mw, mh);
    cam->x = hero->x - W / 2;

    scoreText = R36AddText(12, 10, "", SMALL);
    scoreText->scrollFactorX = scoreText->scrollFactorY = 0;   // stays on the screen
    scoreText->depth = 100;
    pauseText = R36AddText(W / 2, H / 2 - 20, "PAUSED", BIG);
    pauseText->originX = 0.5f;
    pauseText->scrollFactorX = pauseText->scrollFactorY = 0;
    pauseText->depth = 100;
    pauseText->visible = false;
    R36Text *name = R36AddText(W / 2, 60, R36PropString(R36MapProps(map), "title", "Level 1"), BIG);
    name->originX = 0.5f;
    name->scrollFactorX = name->scrollFactorY = 0;
    name->depth = 100;
    R36Tween *t = R36TweenTo(&name->alpha, 0, 0.6f, R36_EASE_LINEAR);
    t->delay = 1.2f;
    t->onComplete = R36Destroy;
    t->data = name;
    R36CameraFadeIn(0.5f, BLACK);
}

static void Win(void) {
    won = true;
    hero->body.vx = 0;
    if (score > best) best = score;
    R36PlaySfx(R36_SFX_POWERUP);
    R36Text *t = R36AddText(W / 2, H / 2 - 40, "", BIG);
    R36SetText(t, "YOU WIN!\n%d points", score);
    t->originX = 0.5f;
    t->scrollFactorX = t->scrollFactorY = 0;
    t->depth = 100;
    t->scaleX = t->scaleY = 0.2f;
    R36TweenTo(&t->scaleX, 1, 0.5f, R36_EASE_ELASTIC_OUT);
    R36TweenTo(&t->scaleY, 1, 0.5f, R36_EASE_ELASTIC_OUT);
    sparks->emitting = true;
    R36After(3, Restart, NULL);
}

static void GameUpdate(float dt) {
    if (!map) return;
    if (R36ButtonPressed(R36_START) && !dying && !won) {
        R36Pause(!R36Paused());
        pauseText->visible = R36Paused();
    }
    R36SetText(scoreText, "score %d   coins left %d", score, coinsLeft);
    if (dying) {   // jump up and fall off the screen
        hero->body.vy += 900 * dt;
        hero->y += hero->body.vy * dt;
        hero->angle += 360 * dt;
        return;
    }
    if (R36Paused() || won) {
        if (won) {   // fireworks around the hero
            sparks->x = hero->x + GetRandomValue(-80, 80);
            sparks->y = hero->y - GetRandomValue(20, 90);
        }
        return;
    }
    R36Body *b = &hero->body;
    float move = R36Stick(0).x;
    if (R36ButtonDown(R36_LEFT)) move = -1;
    if (R36ButtonDown(R36_RIGHT)) move = 1;
    b->ax = move * 1200;
    if (move != 0) hero->flipX = move < 0;
    if (R36ButtonPressed(R36_A) && b->onFloor) {
        b->vy = -330;
        R36PlaySfx(R36_SFX_JUMP);
        dust->x = hero->x;
        dust->y = hero->y + 8;
        R36Burst(dust, 5);
    }
    if (!R36ButtonDown(R36_A) && b->vy < -120) b->vy = -120;   // short hop when A is let go early
    if (!b->onFloor) {
        R36Play(hero, "jump");
    } else if (fabsf(b->vx) > 20) {
        R36Play(hero, "run");
    } else {
        R36Play(hero, "idle");
    }
    // spikes hurt, falling off the map too
    if (R36TileAt(decor, hero->x, hero->y + 6) == 7) Die();
    if (hero->y > map->heightPixels + 20) Die();
    R36MapObject goal;
    if (R36FindMapObject(map, "goal", &goal) && CheckCollisionPointRec((Vector2){hero->x, hero->y},
                                                                        (Rectangle){goal.x, goal.y, goal.width, goal.height}))
        Win();
}

// ------------------------------------------------------------------------------------------------ setup
static void Init(void) {
    R36LoadSheet("hero", "assets/hero.png", 16, 16);
    R36LoadSheet("slime", "assets/slime.png", 16, 16);
    R36LoadSheet("coin", "assets/coin.png", 16, 16);
    R36AddAnim("idle", "hero", 0, 1, 2, R36_LOOP);
    R36AddAnim("run", "hero", 2, 5, 12, R36_LOOP);
    R36AddAnim("jump", "hero", 6, 6, 1, 0);
    R36AddAnim("wobble", "slime", 0, 1, 3, R36_LOOP);
    R36AddAnim("squash", "slime", 1, 1, 1, 0);
    const int spin[] = {0, 1, 2, 3, 2, 1};
    R36AddAnimFrames("spin", "coin", spin, 6, 10, R36_LOOP);
    R36StartScene(&TitleScene, NULL);
}

int main(void) {
    R36Run((R36Game){.title = "Hill Hopper", .width = W, .height = H, .pixelArt = true, .init = Init});
    return 0;
}
