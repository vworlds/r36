#include "rules.hpp"

namespace game {
namespace {

flecs::entity SpawnStar(flecs::world &world, float x, float y) {
    return world.entity().is_a(world.lookup("star")).set(r36::Position{x, y});
}

}  // namespace

rules::rules(flecs::world &world) {
    world.module<rules>();
    world.import<r36::sim>();

    world.component<Player>();
    world.component<Star>();
    world.component<Score>().add(flecs::Singleton);
    world.component<Score>().member(&Score::points, "points");
    world.set(Score{});
    r36::RegisterEvent<StarTaken>(world);

    // Prefabs (outside the module, so their names are plain: "player", "star")
    flecs::entity scope = world.set_scope(0);
    world.prefab("player").add<Player>().set(r36::Body{.w = 40, .h = 40, .gravity = false, .worldBounds = true});
    world.prefab("star").add<Star>().set(r36::Body{
        .w = 24, .h = 24, .gravity = false, .immovable = true, .sensor = true, .tiles = false});
    world.set_scope(scope);

    // OnUpdate: the player moves with the stick or the d-pad.
    world.system<r36::Body, const r36::Pad>("Move").with<Player>()
        .each([](r36::Body &b, const r36::Pad &pad) {
            float x = pad.stickX, y = pad.stickY;
            if (pad.Down(R36_LEFT)) x = -1;
            if (pad.Down(R36_RIGHT)) x = 1;
            if (pad.Down(R36_UP)) y = -1;
            if (pad.Down(R36_DOWN)) y = 1;
            b.vx = x * kSpeed;
            b.vy = y * kSpeed;
        });

    // PostUpdate: a star the player touches gives points and moves somewhere else.
    world.system<const r36::Contacts, Score, r36::Events<StarTaken>>("TakeStars").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t, const r36::Contacts &contacts, Score &score, r36::Events<StarTaken> &taken) {
            for (const r36::Contact &c : contacts.Between<Player, Star>()) {
                r36::Position &star = c.b.get_mut<r36::Position>();
                score.points += kStarPoints;
                taken.items.push_back({star.x, star.y});
                star.x = (float)GetRandomValue(40, R36_SCREEN_WIDTH - 40);
                star.y = (float)GetRandomValue(120, R36_SCREEN_HEIGHT - 40);
            }
        });
}

void StartGame(flecs::world &world) {
    world.set(r36::WorldBounds{0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT});
    world.entity("Blob").is_a(world.lookup("player")).set(r36::Position{R36_SCREEN_WIDTH / 2, R36_SCREEN_HEIGHT / 2});
    for (int i = 0; i < kStars; i++)
        SpawnStar(world, (float)GetRandomValue(40, R36_SCREEN_WIDTH - 40), (float)GetRandomValue(120, R36_SCREEN_HEIGHT - 40));
}

}  // namespace game
