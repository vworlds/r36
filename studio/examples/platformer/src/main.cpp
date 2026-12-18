// Hill Hopper, made with Flecs (r36_ecs.hpp, following the Flecs guide: r36 docs flecs), split into
//   src/rules/  module `rules`: what happens (components, prefabs, systems, contacts); runs in the tests too
//   src/main.cpp (this file)  module `looks`: how it looks and sounds, plus the scenes and the HUD
// The rules tell the looks what happened through event buffers (r36::Events<Jumped>, <CoinTaken>...).
//
// Controls: left/right (d-pad or stick) to run, A to jump (hold for higher), Start to pause.
// Art: Kenney's Platformer Art Complete Pack (CC0), made into sheets and the map by art/make_assets.sh.
#include <cmath>
#include <memory>

#include "r36.h"
#include "rules/rules.hpp"

using namespace hopper;

namespace {

constexpr int W = 1024, H = 768;   // the whole screen: 32x24 tiles of 32 pixels
constexpr float ZOOM = 2;
constexpr float kDeadW = 120, kDeadH = 160;   // the camera's dead zone: the hero moves inside it without scrolling          // the game scene's camera zoom (the title is not zoomed)

const R36TextStyle BIG = {.size = 80, .color = {255, 236, 120, 255}, .outline = {60, 30, 20, 255},
                          .outlineWidth = 6, .align = R36_ALIGN_CENTER};
const R36TextStyle SMALL = {.size = 40, .color = WHITE, .outline = {20, 30, 60, 255}, .outlineWidth = 4};
constexpr Color SKY = {120, 190, 240, 255};

int best;   // best score this session
Texture2D clouds;   // three 96x56 clouds side by side

// ------------------------------------------------------------------------------------------------ scenery
// Two hill layers painted once (cached by the 2D layer), moving slower than the world.
void PaintHills(R36Layer *self) {
    bool far = self->tag == 0;
    Color c = far ? Color{150, 196, 222, 255} : Color{104, 170, 112, 255};
    float base = far ? 500 : 600, amp = far ? 120 : 80, freq = far ? 0.005f : 0.0095f;
    // a smooth outline (thin triangles, not columns: the camera's zoom would show the steps)
    auto top = [&](float x) { return base - amp * (0.6f * sinf(x * freq) + 0.4f * sinf(x * freq * 2.7f + 1)); };
    float bottom = self->height;
    for (float x = 0; x < self->width; x += 2) {
        Vector2 a = {x, top(x)}, b = {x + 2, top(x + 2)}, al = {x, bottom}, bl = {x + 2, bottom};
        DrawTriangle(a, al, b, c);   // counter-clockwise, as raylib wants
        DrawTriangle(b, al, bl, c);
    }
    if (far)   // a few clouds
        for (int i = 0; i < (int)self->width / 600; i++) {
            float cx = 240 + i * 600 + (i % 3) * 140, cy = 120 + (i % 4) * 44;
            DrawTextureRec(clouds, {(i % 3) * 96.0f, 0, 96, 56}, {cx - 48, cy - 28}, WHITE);
        }
}

// zoom: the camera's zoom. The camera zooms layers around the screen's centre, which pushes the hills down off the
// screen; they are moved up so their bases stay where they are without zoom.
void AddHills(float levelWidth, float zoom) {
    for (int i = 0; i < 2; i++) {
        float factor = i == 0 ? 0.2f : 0.5f, base = i == 0 ? 500 : 600;   // the bases in PaintHills
        R36Layer *l = R36AddLayer(R36ParallaxSize(levelWidth, factor), H, PaintHills);
        l->tag = i;
        l->depth = -20 + i;
        l->scrollFactorX = factor;
        l->scrollFactorY = 0;   // hills stay put vertically
        l->y = -(base - H / 2) * (1 - 1 / zoom);
    }
}

// ------------------------------------------------------------------------------------------------ title
// Text fixed on the screen, at screen position (x, y). The camera zooms these too (around the screen's centre), so they
// are placed and shrunk to look the same at any zoom: their scale is 1 / ZOOM.
R36Text *ScreenText(float x, float y, const char *text, R36TextStyle style) {
    R36Text *t = R36AddText(W / 2 + (x - W / 2) / ZOOM, H / 2 + (y - H / 2) / ZOOM, text, style);
    t->scrollFactorX = t->scrollFactorY = 0;   // stays on the screen
    t->scaleX = t->scaleY = 1 / ZOOM;
    t->depth = 100;
    return t;
}

void TitleCreate();
void TitleUpdate(float dt);
void GameCreate();
void GameUpdate(float dt);
const R36Scene TitleScene = {"title", TitleCreate, TitleUpdate};
const R36Scene GameScene = {"game", GameCreate, GameUpdate};

std::unique_ptr<flecs::world> world;   // the game scene's world (a new one each time it starts)
bool onTitle = false;

void TitleCreate() {
    world.reset();
    R36MainCamera()->background = SKY;
    AddHills(W, 1);
    R36Text *t = R36AddText(W / 2, 220, "HILL HOPPER", BIG);
    t->originX = 0.5f;
    t->angle = -3;
    R36Tween *tw = R36TweenTo(&t->angle, 3, 1.2f, R36_EASE_SINE_IN_OUT);
    tw->yoyo = true;
    tw->repeat = R36_LOOP;
    onTitle = true;   // "press {A} to start" is drawn by DrawHud: 2D-layer text has no button glyphs
    R36StickLightEffect(R36_LIGHTS_BREATHE, Color{80, 220, 90, 255}, 0.4f);   // the stick lights: hill green
    if (best > 0) {
        R36Text *b = R36AddText(W / 2, 580, "", SMALL);
        R36SetText(b, "best: %d", best);
        b->originX = 0.5f;
    }
    R36Sprite *hero = R36AddSprite(W / 2, 390, "hero");
    R36Play(hero, "run");
    hero->scaleX = hero->scaleY = 2;
}

void TitleUpdate(float) {
    if (R36ButtonPressed(R36_A) || R36ButtonPressed(R36_START)) {
        R36PlaySfx(R36_SFX_BLIP);
        R36StartScene(&GameScene, nullptr);
    }
}

// ------------------------------------------------------------------------------------------------ game
R36Emitter *sparks, *dust;
R36Text *scoreText, *pauseText;

void BackToTitle(void *) { R36StartScene(&TitleScene, nullptr); }

void Burst(R36Emitter *e, float x, float y, int count) {
    e->x = x;
    e->y = y;
    R36Burst(e, count);
}

// How things look and sound: sprites on the prefabs, animations from state (PreStore), reactions to the rules'
// events (OnStore). Only in the game: the tests run the rules without it.
struct looks {
    explicit looks(flecs::world &w) {
        w.module<looks>();
        w.import<r36::drawing>();
        w.import<rules>();

        w.lookup("hero").set(r36::Sprite{.sheet = "hero", .depth = 5})
            .set(r36::CameraTarget{.lerpX = 0.15f, .lerpY = 0.1f, .offsetY = 80});
        w.lookup("coin").set(r36::Sprite{.sheet = "coin", .anim = "spin"});
        w.lookup("slime").set(r36::Sprite{.sheet = "slime", .anim = "wobble", .depth = 4});

        w.system<r36::Sprite, const r36::Body>("HeroLooks").kind(flecs::PreStore)
            .with<Player>().without<Dead>()
            .each([](r36::Sprite &s, const r36::Body &b) {
                if (b.ax != 0) s.flipX = b.ax < 0;
                s.anim = !b.onFloor ? "jump" : std::fabs(b.vx) > 20 ? "run" : "idle";
            });
        w.system<r36::Sprite>("HeroSpins").kind(flecs::PreStore).with<Player>().with<Dead>()
            .each([](flecs::iter &it, size_t, r36::Sprite &s) {
                s.anim = "hurt";
                s.tint = {255, 120, 120, 255};
                s.angle += 360 * (float)it.delta_time();
            });
        // Coins float up and down, each a bit later than the one before.
        w.system<r36::Sprite, const r36::Clock>("CoinsFloat").kind(flecs::PreStore).with<Coin>()
            .each([](flecs::entity e, r36::Sprite &s, const r36::Clock &clock) {
                s.offsetY = -4 - 4 * (float)std::cos(clock.time * PI / 0.8 + (e.id() % 6) * 0.4);
            });
        // A squashed slime flattens, then fades (its Lifetime removes it).
        w.system<r36::Sprite, const r36::Lifetime>("SlimeSquash").kind(flecs::PreStore).with<Squashed>()
            .each([](r36::Sprite &s, const r36::Lifetime &l) {
                float t = 0.5f - l.seconds;
                s.anim = nullptr;
                s.frame = 2;   // squashed
                s.scaleY = 1 - 0.8f * std::fmin(t / 0.15f, 1);
                s.alpha = t < 0.2f ? 1 : std::fmax(0, 1 - (t - 0.2f) / 0.3f);
            });
        // Standing still, up and down look up and down (after a moment, so a quick tap does nothing); the camera
        // eases back when the hero lets go or moves.
        w.system<r36::CameraTarget, const r36::Body, const r36::Pad>("LookUpDown").kind(flecs::PreStore)
            .with<Player>().without<Dead>()
            .each([](flecs::iter &it, size_t, r36::CameraTarget &ct, const r36::Body &b, const r36::Pad &pad) {
                static float held = 0;
                constexpr float kRest = 80, kLook = 150;   // offsets: normal, and how far it looks
                bool still = b.onFloor && std::fabs(b.vx) < 20;
                int dir = still ? (pad.Down(R36_UP) || pad.stickY < -0.5f) - (pad.Down(R36_DOWN) || pad.stickY > 0.5f) : 0;
                held = dir ? held + (float)it.delta_time() : 0;
                float goal = held > 0.25f ? kRest + dir * kLook : kRest;
                ct.offsetY += (goal - ct.offsetY) * std::fmin(1, 6 * (float)it.delta_time());
                // no vertical dead zone while looking or easing back, so the camera comes back to the same place
                R36CameraDeadzone(kDeadW, std::fabs(ct.offsetY - kRest) > 1 ? 0 : kDeadH);
            });
        // The camera stops following a hero who lost.
        w.system("CameraLetsGo").kind(flecs::PreStore).with<r36::CameraTarget>().with<Dead>()
            .each([](flecs::entity e) { e.remove<r36::CameraTarget>(); });

        // Reactions to the events of this step.
        w.system<const r36::Events<Jumped>>("JumpSounds").kind(flecs::OnStore)
            .each([](const r36::Events<Jumped> &ev) {
                for (const Jumped &j : ev.items) {
                    R36PlaySfx(R36_SFX_JUMP);
                    Burst(dust, j.x, j.y + 22, 5);
                }
            });
        w.system<const r36::Events<CoinTaken>>("CoinSparks").kind(flecs::OnStore)
            .each([](const r36::Events<CoinTaken> &ev) {
                for (const CoinTaken &c : ev.items) {
                    R36PlaySfx(R36_SFX_COIN);
                    R36FlashStickLights(GOLD, 0.1f, 1);
                    Burst(sparks, c.x, c.y, 10);
                    scoreText->scaleX = scoreText->scaleY = 1.3f / ZOOM;   // the score jumps a little
                    R36TweenTo(&scoreText->scaleX, 1 / ZOOM, 0.25f, R36_EASE_BACK_OUT);
                    R36TweenTo(&scoreText->scaleY, 1 / ZOOM, 0.25f, R36_EASE_BACK_OUT);
                }
            });
        w.system<const r36::Events<Stomped>>("StompDust").kind(flecs::OnStore)
            .each([](const r36::Events<Stomped> &ev) {
                for (const Stomped &s : ev.items) {
                    R36PlaySfx(R36_SFX_JUMP);
                    R36Vibrate(0.08f);
                    R36FlashStickLights(WHITE, 0.06f, 1);
                    Burst(dust, s.x, s.y + 12, 12);
                }
            });
        w.system<const r36::Events<Died>>("LoseShake").kind(flecs::OnStore)
            .each([](const r36::Events<Died> &ev) {
                if (ev.items.empty()) return;
                R36PlaySfx(R36_SFX_HIT);
                R36Vibrate(0.3f);
                R36StickLightsOff();
                R36FlashStickLights(RED, 0.15f, 4);
                R36CameraShake(0.3f, 12);
                R36CameraFade(1.2f, BLACK);
                R36After(1.4f, BackToTitle, nullptr);
            });
        w.system<const r36::Events<Won>>("WinParty").kind(flecs::OnStore)
            .each([](const r36::Events<Won> &ev) {
                for (const Won &won : ev.items) {
                    if (won.score > best) best = won.score;
                    R36PlaySfx(R36_SFX_POWERUP);
                    R36StickLightEffect(R36_LIGHTS_RAINBOW, WHITE, 1.5f);   // a party
                    R36Text *t = ScreenText(W / 2, H / 2 - 80, "", BIG);
                    R36SetText(t, "YOU WIN!\n%d points", won.score);
                    t->originX = 0.5f;
                    t->scaleX = t->scaleY = 0.2f / ZOOM;
                    R36TweenTo(&t->scaleX, 1 / ZOOM, 0.5f, R36_EASE_ELASTIC_OUT);
                    R36TweenTo(&t->scaleY, 1 / ZOOM, 0.5f, R36_EASE_ELASTIC_OUT);
                    sparks->emitting = true;
                    R36After(3, BackToTitle, nullptr);
                }
            });
    }
};

void GameCreate() {
    onTitle = false;
    R36SetAllStickLights(Color{20, 70, 25, 255});   // a dim green while playing; events flash over it
    R36MainCamera()->background = SKY;
    R36MainCamera()->zoom = ZOOM;
    sparks = R36AddEmitter(0, 0, {.width = 6, .height = 6, .speedMin = 80, .speedMax = 240, .lifespan = 0.5f,
                                  .gravityY = 400, .tints = {{255, 230, 90, 255}, {255, 255, 255, 255}}});
    sparks->depth = 6;
    sparks->blend = R36_BLEND_ADD;
    dust = R36AddEmitter(0, 0, {.width = 8, .height = 8, .speedMin = 40, .speedMax = 140, .angleMin = 180,
                                .angleMax = 360, .lifespan = 0.6f, .scaleStart = 1.5f, .scaleEnd = 0.3f,
                                .tint = {120, 210, 90, 255}});
    dust->depth = 6;
    scoreText = ScreenText(24, 20, "", SMALL);
    pauseText = ScreenText(W / 2, H / 2 - 40, "PAUSED", BIG);
    pauseText->originX = 0.5f;
    pauseText->visible = false;

    world = std::make_unique<flecs::world>();
    world->import<looks>();   // (imports r36::sim, r36::drawing and the rules)
    if (!StartLevel(*world, "assets/level1.tmj")) return;
    const Level &level = world->get<Level>();
    AddHills(level.map->widthPixels, ZOOM);
    R36CameraDeadzone(kDeadW, kDeadH);
    R36CameraBounds(0, 0, level.map->widthPixels, level.map->heightPixels);
    R36MainCamera()->x = world->query_builder().with<Player>().build().first().get<r36::Position>().x - W / 2;

    R36Text *name = ScreenText(W / 2, 120, R36PropString(R36MapProps(level.map), "title", "Level 1"), BIG);
    name->originX = 0.5f;
    R36Tween *t = R36TweenTo(&name->alpha, 0, 0.6f, R36_EASE_LINEAR);
    t->delay = 1.2f;
    t->onComplete = R36Destroy;
    t->data = name;
    R36CameraFadeIn(0.5f, BLACK);
}

void GameUpdate(float dt) {
    if (!world || !world->get<Level>().map) return;
    const Level &level = world->get<Level>();
    if (R36ButtonPressed(R36_START) && !level.lost && !level.won) {
        R36Pause(!R36Paused());
        pauseText->visible = R36Paused();
    }
    if (!R36Paused()) r36::Simulate(*world, dt);
    R36SetText(scoreText, "score %d   coins left %d", level.score, level.coinsLeft);
    if (level.won) {   // fireworks around the hero
        const r36::Position &p = world->query_builder().with<Player>().build().first().get<r36::Position>();
        sparks->x = p.x + GetRandomValue(-160, 160);
        sparks->y = p.y - GetRandomValue(40, 180);
    }
}

// On top of everything: the title's button hint, blinking.
void DrawHud() {
    if (!onTitle || fmodf((float)GetTime(), 1.2f) > 0.8f) return;
    const char *hint = "press {A} to start";
    float w = (float)R36MeasureHint(hint, 32), x = (R36_SCREEN_WIDTH - w) / 2;
    DrawRectangleRounded({x - 24, 486, w + 48, 64}, 0.5f, 8, Fade({20, 30, 60, 255}, 0.7f));
    R36DrawHint(hint, x, 502, 32, WHITE);
}

// ------------------------------------------------------------------------------------------------ setup
void Init() {
    R36LoadSheet("hero", "assets/hero.png", 32, 44);
    R36LoadSheet("slime", "assets/slime.png", 36, 20);
    R36LoadSheet("coin", "assets/coin.png", 32, 32);
    clouds = LoadTexture("assets/clouds.png");
    R36AddAnim("idle", "hero", 0, 1, 2, R36_LOOP);
    R36AddAnim("run", "hero", 2, 7, 14, R36_LOOP);
    R36AddAnim("jump", "hero", 8, 8, 1, 0);
    R36AddAnim("hurt", "hero", 9, 9, 1, 0);
    R36AddAnim("wobble", "slime", 0, 1, 3, R36_LOOP);
    const int spin[] = {0, 1, 2, 3, 2, 1};
    R36AddAnimFrames("spin", "coin", spin, 6, 10, R36_LOOP);
    R36StartScene(&TitleScene, nullptr);
}

}  // namespace

int main() {
    R36Run({.title = "Hill Hopper", .init = Init, .drawHud = DrawHud});
    return 0;
}
