// Crate Tumble
// Aim the cannon with up and down, hold A to charge a shot, let go to fire. Knock every crate off the cliff.
//   src/rules/  what happens (module `rules`, physics by Box2D): runs in the tests too (tests/, `r36 test`)
//   this file   how it looks and sounds (module `looks`), and the screen it plays on
// Guides: r36 docs box2d, r36 docs ecs, r36 docs flecs.
#include <memory>

#include "r36.h"
#include "rules/rules.hpp"

using namespace crates;

namespace {

const R36TextStyle HUD = {.size = 32, .color = WHITE, .outline = {30, 40, 70, 255}, .outlineWidth = 3};
const R36TextStyle BIG = {.size = 64, .color = GOLD, .outline = {30, 40, 70, 255}, .outlineWidth = 5};
std::unique_ptr<flecs::world> world;
R36Text *scoreText, *winText;

// The power bar above the cannon while A is held.
void DrawPower(R36Drawing *) {
    world->query<const r36::Position, const Cannon>().each([](const r36::Position &p, const Cannon &c) {
        if (!c.charging) return;
        const float x = p.x - 40, y = p.y - 70;
        DrawRectangle((int)x, (int)y, 80, 12, Fade(BLACK, 0.5f));
        DrawRectangle((int)x + 2, (int)y + 2, (int)(76 * c.power), 8, c.power < 1 ? ORANGE : RED);
    });
}

// How things look and sound. Only in the game: the tests run the rules without it.
struct looks {
    explicit looks(flecs::world &w) {
        w.module<looks>();
        w.import<r36::drawing>();
        w.import<rules>();
        w.lookup("crate").set(r36::Sprite{.sheet = "crate", .depth = 2, .scaleX = kCrateSize / 70,
                                          .scaleY = kCrateSize / 70});
        w.lookup("ball").set(r36::Sprite{.sheet = "ball", .depth = 3});
        w.lookup("cannon").set(r36::Sprite{.sheet = "barrel", .depth = 4});

        // The barrel points where the cannon aims; hit crates warm up.
        w.system<const Cannon, r36::Sprite>("PointBarrel").kind(flecs::PreStore)
            .each([](const Cannon &c, r36::Sprite &s) { s.angle = c.aim; });
        w.system<const Crate, r36::Sprite>("WarmCrates").kind(flecs::PreStore)
            .each([](const Crate &c, r36::Sprite &s) { s.tint = c.hit ? Color{255, 210, 170, 255} : WHITE; });

        // Sounds and buzzes.
        w.system<const r36::Events<Fired>>("ShotSounds").kind(flecs::OnStore)
            .each([](const r36::Events<Fired> &ev) {
                if (ev.items.empty()) return;
                R36PlaySfx(R36_SFX_EXPLOSION);
                R36Vibrate(0.12f);
            });
        w.system<const r36::Events<CrateDown>>("CrateSounds").kind(flecs::OnStore)
            .each([](const r36::Events<CrateDown> &ev) {
                for (size_t i = 0; i < ev.items.size(); i++) R36PlaySfx(R36_SFX_COIN);
            });
        w.system<const r36::Events<TowerDown>, const Level>("WinSound").kind(flecs::OnStore)
            .each([](const r36::Events<TowerDown> &ev, const Level &level) {
                if (ev.items.empty()) return;
                R36PlaySfx(R36_SFX_POWERUP);
                R36SetText(winText, "Tower down in %d shots!", level.shots);
                winText->visible = true;
            });
    }
};

// Pictures made in code (the crates and tiles are Kenney's, in assets/).
void MakePictures() {
    Image ball = GenImageColor((int)kBallSize, (int)kBallSize, BLANK);
    ImageDrawCircle(&ball, 14, 14, 13, {40, 44, 56, 255});
    ImageDrawCircle(&ball, 10, 10, 4, {120, 128, 150, 255});
    R36AddSheet("ball", ball, 0, 0);
    UnloadImage(ball);
    // The barrel, drawn on the right half: turning the sprite about its centre turns it about the cannon.
    Image barrel = GenImageColor(2 * (int)kMuzzle, 40, BLANK);
    ImageDrawRectangle(&barrel, (int)kMuzzle - 6, 11, (int)kMuzzle + 4, 18, {60, 64, 80, 255});
    ImageDrawRectangle(&barrel, 2 * (int)kMuzzle - 8, 9, 8, 22, {40, 44, 56, 255});
    ImageDrawCircle(&barrel, (int)kMuzzle, 20, 18, {90, 60, 40, 255});
    ImageDrawCircle(&barrel, (int)kMuzzle, 20, 7, {200, 170, 90, 255});
    R36AddSheet("barrel", barrel, 0, 0);
    UnloadImage(barrel);
}

void PlayCreate() {
    R36MainCamera()->background = {150, 205, 240, 255};
    scoreText = R36AddText(24, 20, "", HUD);
    scoreText->depth = 100;
    winText = R36AddText(R36_SCREEN_WIDTH / 2.0f, 260, "", BIG);
    winText->originX = 0.5f;
    winText->depth = 100;
    winText->visible = false;
    R36AddDrawing(50, DrawPower);
    world = std::make_unique<flecs::world>();
    world->import<looks>();   // (imports r36::sim, r36::box2d, r36::drawing and the rules)
    StartLevel(*world);
}

void PlayUpdate(float dt) {
    r36::Simulate(*world, dt);
    const Level &level = world->get<Level>();
    R36SetText(scoreText, "crates down: %d / %d    shots: %d", level.knocked, level.crates, level.shots);
    if (R36ButtonPressed(R36_B) || (level.won && R36ButtonPressed(R36_A))) R36RestartScene();
}

const R36Scene PlayScene = {"play", PlayCreate, PlayUpdate};

void Init() {
    R36LoadSheet("crate", "assets/crate.png", 0, 0);
    MakePictures();
    R36StartScene(&PlayScene, nullptr);
}

}  // namespace

int main() {
    R36Run({.title = "Crate Tumble", .init = Init});
    return 0;
}
