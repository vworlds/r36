#include "rules.hpp"

namespace hopper {
namespace {

// The hero loses: it jumps up and falls through everything (the Fall system moves it). `hero` must be a stage
// handle (from the iterator, or stored_handle.stage(it)).
void Lose(flecs::entity hero, r36::Body &body, Level &level, r36::Events<Died> &died) {
    if (level.won || level.lost) return;
    level.lost = true;
    hero.add<Dead>();
    body.vy = -kDeathJump;
    body.vx = 0;
    body.enabled = false;   // out of the physics
    died.items.push_back({});
}

}  // namespace

rules::rules(flecs::world &world) {
    world.module<rules>();
    world.import<r36::sim>();

    world.component<Player>();
    world.component<Coin>();
    world.component<Slime>();
    world.component<Goal>();
    world.component<Dead>();
    world.component<Squashed>();
    world.component<Patrol>().member(&Patrol::speed, "speed").member(&Patrol::dir, "dir");
    world.component<Level>().add(flecs::Singleton);
    world.component<Level>()
        .member(&Level::score, "score").member(&Level::coinsLeft, "coinsLeft")
        .member(&Level::won, "won").member(&Level::lost, "lost");
    world.set(Level{});
    r36::RegisterEvent<Jumped>(world);
    r36::RegisterEvent<CoinTaken>(world);
    r36::RegisterEvent<Stomped>(world);
    r36::RegisterEvent<Died>(world);
    r36::RegisterEvent<Won>(world);

    // Prefabs, named like the classes of the map's objects (prefabs live outside the module: plain names).
    flecs::entity scope = world.set_scope(0);
    world.prefab("hero").add<Player>().set(r36::Body{
        .w = 20, .h = 34, .offsetY = 5, .dragX = kRunDrag, .maxVx = kRunSpeed, .maxVy = kFallLimit,
        .worldBounds = true});
    world.prefab("coin").add<Coin>().set(r36::Body{
        .w = 24, .h = 24, .gravity = false, .immovable = true, .sensor = true, .tiles = false});
    world.prefab("slime").add<Slime>().set(Patrol{}).set(r36::Body{
        .w = 28, .h = 16, .offsetY = 2, .sensor = true, .worldBounds = true});   // turns at the level's ends too
    world.prefab("goal").add<Goal>().set(r36::Body{   // its size comes from the map object
        .gravity = false, .immovable = true, .sensor = true, .tiles = false});
    world.set_scope(scope);

    // ---- OnUpdate: what the hero and the slimes want to do

    // The hero runs and jumps with the buttons; spikes and falling off the map lose.
    world.system<const r36::Position, r36::Body, const r36::Pad, Level, r36::Events<Jumped>, r36::Events<Died>>("Run")
        .with<Player>().without<Dead>()
        .each([](flecs::entity hero, const r36::Position &p, r36::Body &b, const r36::Pad &pad, Level &level,
                 r36::Events<Jumped> &jumped, r36::Events<Died> &died) {
            if (level.won) {
                b.ax = 0;
                b.vx = 0;
                return;
            }
            float move = pad.stickX;
            if (pad.Down(R36_LEFT)) move = -1;
            if (pad.Down(R36_RIGHT)) move = 1;
            b.ax = move * kRunAccel;
            if (pad.Pressed(R36_A) && b.onFloor) {
                b.vy = -kJumpSpeed;
                jumped.items.push_back({p.x, p.y});
            }
            if (!pad.Down(R36_A) && b.vy < -kShortHopSpeed) b.vy = -kShortHopSpeed;   // let go early: short hop
            bool spikes = level.decor && R36TileAt(level.decor, p.x, p.y + 12) == kSpikeTile;
            bool fell = level.map && p.y > level.map->heightPixels + 40;
            if (spikes || fell) Lose(hero, b, level, died);
        });

    // Slimes walk until they hit a wall, then turn around.
    world.system<r36::Body, Patrol>("Patrol")
        .without<Squashed>()
        .each([](r36::Body &b, Patrol &patrol) {
            if (b.blocked.left) patrol.dir = 1;
            if (b.blocked.right) patrol.dir = -1;
            b.vx = patrol.dir * patrol.speed;
        });

    // A hero who lost jumps up and falls off the screen.
    world.system<r36::Position, r36::Body>("Fall")
        .with<Dead>()
        .each([](flecs::iter &it, size_t, r36::Position &p, r36::Body &b) {
            float dt = (float)it.delta_time();
            b.vy += kGravity * dt;
            p.y += b.vy * dt;
        });

    // ---- PostUpdate: what the contacts of this step cause (the physics ran in OnValidate)

    world.system<const r36::Contacts, Level, r36::Events<CoinTaken>>("TakeCoins").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t, const r36::Contacts &contacts, Level &level, r36::Events<CoinTaken> &taken) {
            if (level.lost) return;
            for (const r36::Contact &c : contacts.Between<Player, Coin>()) {
                const r36::Position &coin = c.b.get<r36::Position>();
                level.score += kCoinPoints;
                level.coinsLeft--;
                taken.items.push_back({coin.x, coin.y});
                c.b.stage(it).destruct();
            }
        });

    world.system<const r36::Contacts, Level, r36::Events<Stomped>, r36::Events<Died>>("TouchSlimes").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t, const r36::Contacts &contacts, Level &level, r36::Events<Stomped> &stomped,
                 r36::Events<Died> &died) {
            for (const r36::Contact &c : contacts.Between<Player, Slime>()) {
                r36::Body &hero = c.a.get_mut<r36::Body>(), &slime = c.b.get_mut<r36::Body>();
                if (level.lost || !slime.enabled) continue;   // (squashed this step: still a Slime until the merge)
                const r36::Position &h = c.a.get<r36::Position>(), &s = c.b.get<r36::Position>();
                bool stomp = hero.vy > 0 && h.y < s.y - 12;   // falling onto it
                if (!stomp) {
                    Lose(c.a.stage(it), hero, level, died);
                    continue;
                }
                hero.vy = -kStompBounce;
                slime.enabled = false;
                c.b.stage(it).add<Squashed>().set(r36::Lifetime{0.5f});
                level.score += kStompPoints;
                stomped.items.push_back({s.x, s.y});
            }
        });

    world.system<const r36::Contacts, Level, r36::Events<Won>>("ReachGoal").kind(flecs::PostUpdate)
        .each([](const r36::Contacts &contacts, Level &level, r36::Events<Won> &won) {
            if (level.won || level.lost || contacts.Between<Player, Goal>().empty()) return;
            level.won = true;
            won.items.push_back({level.score});
        });
}

bool StartLevel(flecs::world &world, const char *path) {
    R36Tilemap *map = R36LoadTilemap(path);
    if (!map) return false;
    world.set(r36::Gravity{0, kGravity});
    world.set(r36::WorldBounds{0, -200, map->widthPixels, map->heightPixels + 400});
    r36::SpawnTileLayer(world, map, "ground", true);
    flecs::entity decor = r36::SpawnTileLayer(world, map, "decor", false);
    decor.get_mut<r36::TileLayer>().depth = 1;
    r36::SpawnMapObjects(world, map, "objects");
    Level level;
    level.map = map;
    level.decor = decor.get<r36::TileLayer>().layer;
    level.coinsLeft = world.query_builder().with<Coin>().build().count();   // (once, at load)
    world.set(level);
    return true;
}

}  // namespace hopper
