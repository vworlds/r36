// @TITLE@
// Move the blob with the d-pad or the stick and catch the stars.
//   src/rules/  what happens (module `rules`): runs in the tests too (tests/, `r36 test`)
//   this file   how it looks and sounds (module `looks`), and the screen it plays on
// Follow the Flecs guide: r36 docs flecs, and r36 docs ecs.
#include <memory>

#include "r36.h"
#include "rules/rules.hpp"

using namespace game;

namespace {

const R36TextStyle HUD = {.size = 32, .color = WHITE, .outline = {20, 24, 50, 255}, .outlineWidth = 3};
std::unique_ptr<flecs::world> world;
R36Text *scoreText;

// How things look and sound. Only in the game: the tests run the rules without it.
struct looks {
    explicit looks(flecs::world &w) {
        w.module<looks>();
        w.import<r36::drawing>();
        w.import<rules>();
        w.lookup("player").set(r36::Sprite{.sheet = "blob", .depth = 2});
        w.lookup("star").set(r36::Sprite{.sheet = "star"});

        // Stars spin.
        w.system<r36::Sprite>("Spin").kind(flecs::PreStore).with<Star>()
            .each([](flecs::iter &it, size_t, r36::Sprite &s) { s.angle += 90 * (float)it.delta_time(); });
        // A taken star rings.
        w.system<const r36::Events<StarTaken>>("StarSounds").kind(flecs::OnStore)
            .each([](const r36::Events<StarTaken> &ev) {
                for (size_t i = 0; i < ev.items.size(); i++) R36PlaySfx(R36_SFX_COIN);
            });
    }
};

// Pictures made in code (replace them with PNGs in assets/ and R36LoadSheet).
void MakePictures() {
    Image blob = GenImageColor(40, 40, BLANK);
    ImageDrawCircle(&blob, 20, 20, 19, ORANGE);
    ImageDrawCircle(&blob, 13, 15, 5, WHITE);
    ImageDrawCircle(&blob, 27, 15, 5, WHITE);
    ImageDrawCircle(&blob, 14, 16, 2, BLACK);
    ImageDrawCircle(&blob, 28, 16, 2, BLACK);
    R36AddSheet("blob", blob, 0, 0);   // (it keeps a copy)
    UnloadImage(blob);
    Image star = GenImageColor(24, 24, BLANK);
    ImageDrawRectangle(&star, 9, 0, 6, 24, GOLD);
    ImageDrawRectangle(&star, 0, 9, 24, 6, GOLD);
    ImageDrawCircle(&star, 12, 12, 6, YELLOW);
    R36AddSheet("star", star, 0, 0);
    UnloadImage(star);
}

void PlayCreate() {
    R36MainCamera()->background = {30, 34, 60, 255};
    scoreText = R36AddText(24, 20, "", HUD);
    scoreText->depth = 100;
    world = std::make_unique<flecs::world>();
    world->import<looks>();   // (imports r36::sim, r36::drawing and the rules)
    StartGame(*world);
}

void PlayUpdate(float dt) {
    r36::Simulate(*world, dt);
    R36SetText(scoreText, "stars: %d", world->get<Score>().points);
}

const R36Scene PlayScene = {"play", PlayCreate, PlayUpdate};

void Init() {
    MakePictures();
    R36StartScene(&PlayScene, nullptr);
}

}  // namespace

int main() {
    R36Run({.title = "@TITLE@", .init = Init});
    return 0;
}
