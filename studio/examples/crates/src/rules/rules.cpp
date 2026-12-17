#include "rules.hpp"

#include <cmath>

namespace crates {

Vector2 Muzzle(const r36::Position &p, const Cannon &c) {
    const float a = c.aim * DEG2RAD;
    return {p.x + std::cos(a) * kMuzzle, p.y + std::sin(a) * kMuzzle};
}

Vector2 ShotVelocity(const Cannon &c) {
    const float a = c.aim * DEG2RAD, speed = kSlowestShot + (kFastestShot - kSlowestShot) * c.power;
    return {std::cos(a) * speed, std::sin(a) * speed};
}

rules::rules(flecs::world &world) {
    world.module<rules>();
    world.import<r36::box2d>();   // (imports r36::sim)

    world.component<Crate>().member(&Crate::hit, "hit");
    world.component<Ball>();
    world.component<Cannon>()
        .member(&Cannon::aim, "aim").member(&Cannon::power, "power").member(&Cannon::charging, "charging");
    world.component<Level>().add(flecs::Singleton);
    world.component<Level>()
        .member(&Level::crates, "crates").member(&Level::knocked, "knocked")
        .member(&Level::shots, "shots").member(&Level::won, "won");
    world.set(Level{});
    r36::RegisterEvent<Fired>(world);
    r36::RegisterEvent<CrateDown>(world);
    r36::RegisterEvent<TowerDown>(world);

    // Prefabs (outside the module, so their names are plain: the Tiled objects' classes say "cannon", "crate").
    flecs::entity scope = world.set_scope(0);
    world.prefab("cannon").add<Cannon>();
    world.prefab("crate").add<Crate>()
        .set(r36::RigidBody{})
        .set(r36::Collider{.w = kCrateSize, .h = kCrateSize, .density = 1, .friction = 0.7f});
    world.prefab("ball").add<Ball>()
        .set(r36::RigidBody{.bullet = true})
        .set(r36::Lifetime{12})   // a ball resting somewhere goes after a while
        .set(r36::Collider{.shape = r36::ColliderShape::Circle, .w = kBallSize, .density = kBallDensity,
                           .friction = 0.4f, .bounce = 0.3f});
    world.set_scope(scope);

    // OnUpdate: up and down aim; holding A charges, letting go fires a ball.
    world.system<const r36::Position, Cannon, const r36::Pad, Level, r36::Events<Fired>>("Aim")
        .each([](flecs::iter &it, size_t, const r36::Position &p, Cannon &c, const r36::Pad &pad, Level &level,
                 r36::Events<Fired> &fired) {
            const float dt = (float)it.delta_time();
            float turn = pad.stickY;
            if (pad.Down(R36_UP)) turn = -1;
            if (pad.Down(R36_DOWN)) turn = 1;
            c.aim = Clamp(c.aim + turn * kAimSpeed * dt, kAimHighest, kAimLowest);
            if (pad.Down(R36_A) && !level.won) {
                c.charging = true;
                c.power = std::min(1.0f, c.power + dt / kChargeTime);
            } else if (c.charging) {
                const Vector2 at = Muzzle(p, c), v = ShotVelocity(c);
                it.stage().entity().is_a(it.world().lookup("ball"))   // (it.stage(): changes inside systems)
                    .set(r36::Position{at.x, at.y})
                    .set(r36::RigidBody{.bullet = true, .vx = v.x, .vy = v.y});
                fired.items.push_back({at.x, at.y});
                level.shots++;
                c.charging = false;
                c.power = 0;
            }
        });

    // PostUpdate: a crate a ball touches is hit (Box2D contacts come in r36::Contacts, like the basic physics').
    world.system<const r36::Contacts>("Hits").kind(flecs::PostUpdate)
        .each([](const r36::Contacts &contacts) {
            for (const r36::Contact &c : contacts.Between<Crate, Ball>()) c.a.get_mut<Crate>().hit = true;
        });

    // PostUpdate: what falls off the world is gone; the tower is down when every crate is.
    world.system<const r36::Position, const Crate, Level, r36::Events<CrateDown>, r36::Events<TowerDown>>(
            "CratesFall").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t i, const r36::Position &p, const Crate &, Level &level,
                 r36::Events<CrateDown> &down, r36::Events<TowerDown> &tower) {
            if (p.y < kGone) return;
            level.knocked++;
            down.items.push_back({p.x});
            if (level.knocked == level.crates && !level.won) {
                level.won = true;
                tower.items.push_back({});
            }
            it.entity(i).destruct();
        });
    world.system<const r36::Position>("BallsFall").kind(flecs::PostUpdate).with<Ball>()
        .each([](flecs::iter &it, size_t i, const r36::Position &p) {
            if (p.y > kGone || p.x < -200 || p.x > R36_SCREEN_WIDTH + 200) it.entity(i).destruct();
        });
}

bool StartLevel(flecs::world &world, const char *path) {
    R36Tilemap *map = R36LoadTilemap(path);
    if (!map) return false;
    world.set(r36::Gravity{0, kGravity});
    world.set(Level{});
    r36::SpawnTileLayer(world, map, "ground", true);
    r36::SpawnMapObjects(world, map, "objects");
    world.get_mut<Level>().crates = world.query<const Crate>().count();   // (queries skip the prefab)
    return true;
}

}  // namespace crates
