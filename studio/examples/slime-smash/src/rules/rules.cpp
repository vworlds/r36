#include "rules.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace snails {

namespace {

void LevelPath(int number, char *out, size_t size) { std::snprintf(out, size, "assets/levels/%02d.tmj", number); }

bool OffTheWorld(const r36::Position &p, const Level &level) {
    return p.y > level.height + kMargin || p.x < -kMargin || p.x > level.width + kMargin;
}

// One hard hit on a slug: it loses a piece of armor, or is smashed when it has none (not again while safe).
void HitSlug(Slug &s, const r36::Position &p, r36::Events<ArmorLost> &lost) {
    if (s.safe > 0 || s.smashed) return;
    if (s.armor == 0) {
        s.smashed = true;
        return;
    }
    lost.items.push_back({p.x, p.y, s.armor});
    s.armor--;
    s.safe = kArmorSafe;
}

// Explosions of this step, applied together after the fuses burn (internal).
struct Blasts {
    std::vector<Vector2> at;
};

}  // namespace

float AimAngle(const Cannon &c) { return c.facing >= 0 ? -c.elevation : -180 + c.elevation; }

Vector2 Muzzle(const r36::Position &p, const Cannon &c) {
    const float a = AimAngle(c) * DEG2RAD;
    return {p.x + std::cos(a) * kMuzzle, p.y + std::sin(a) * kMuzzle};
}

Vector2 ShotVelocity(const Cannon &c) {
    const float a = AimAngle(c) * DEG2RAD, speed = kSlowestShot + (kFastestShot - kSlowestShot) * c.power;
    return {std::cos(a) * speed, std::sin(a) * speed};
}

rules::rules(flecs::world &world) {
    world.module<rules>();
    world.import<r36::box2d>();   // (imports r36::sim)

    world.component<Cannon>()
        .member(&Cannon::elevation, "elevation").member(&Cannon::facing, "facing")
        .member(&Cannon::power, "power").member(&Cannon::charging, "charging")
        .member(&Cannon::waitForRelease, "waitForRelease");
    world.component<Ball>().member(&Ball::still, "still");
    world.component<Slug>()
        .member(&Slug::armor, "armor").member(&Slug::safe, "safe").member(&Slug::smashed, "smashed");
    world.component<Squashed>();
    world.component<PieceKind>();
    world.component<Piece>().member(&Piece::material, "material");
    world.component<Breakable>().member(&Breakable::strength, "strength").member(&Breakable::broken, "broken");
    world.component<Explosive>().member(&Explosive::fuse, "fuse");
    world.component<Blasts>().add(flecs::Singleton);
    world.set(Blasts{});
    world.component<Level>().add(flecs::Singleton);
    world.component<Level>()
        .member(&Level::number, "number").member(&Level::balls, "balls").member(&Level::shots, "shots")
        .member(&Level::slugs, "slugs").member(&Level::squashed, "squashed")
        .member(&Level::width, "width").member(&Level::height, "height").member(&Level::waiting, "waiting")
        .member(&Level::won, "won").member(&Level::lost, "lost");
    world.set(Level{});
    r36::RegisterEvent<Fired>(world);
    r36::RegisterEvent<ArmorLost>(world);
    r36::RegisterEvent<SlugSquashed>(world);
    r36::RegisterEvent<Crash>(world);
    r36::RegisterEvent<PieceBroken>(world);
    r36::RegisterEvent<Taunt>(world);
    r36::RegisterEvent<Exploded>(world);
    r36::RegisterEvent<LevelWon>(world);
    r36::RegisterEvent<LevelLost>(world);

    // Prefabs (outside the module, so their names are plain: the Tiled objects' classes say "wood", "slug").
    // Pieces and slugs take the size of their Tiled object (r36::ObjectSize).
    flecs::entity scope = world.set_scope(0);
    world.prefab("cannon").add<Cannon>();
    world.prefab("wood").set(Piece{PieceKind::Wood}).set(Breakable{kWoodStrength})
        .set(r36::RigidBody{})
        .set(r36::Collider{.density = 0.6f, .friction = 0.7f});
    world.prefab("stone").set(Piece{PieceKind::Stone})
        .set(r36::RigidBody{})
        .set(r36::Collider{.density = 2.5f, .friction = 0.8f});
    world.prefab("crate").set(Piece{PieceKind::Crate}).set(Breakable{kCrateStrength})
        .set(r36::RigidBody{})
        .set(r36::Collider{.density = 1, .friction = 0.7f});
    world.prefab("glass").set(Piece{PieceKind::Glass}).set(Breakable{kGlassStrength})
        .set(r36::RigidBody{})
        .set(r36::Collider{.density = 0.5f, .friction = 0.3f});
    world.prefab("tnt").set(Piece{PieceKind::Tnt}).set(Explosive{})
        .set(r36::RigidBody{})
        .set(r36::Collider{.density = 1, .friction = 0.7f});
    world.prefab("slug").set(Slug{})
        .set(r36::RigidBody{.angularDamping = 2})
        .set(r36::Collider{.density = 0.8f, .friction = 0.9f});
    world.prefab("helmet_slug").is_a(world.lookup("slug")).set(Slug{.armor = 1});
    world.prefab("knight_slug").is_a(world.lookup("slug")).set(Slug{.armor = 2});
    world.prefab("squashed").add<Squashed>().set(r36::Lifetime{kSquashTime});
    world.prefab("ball").set(Ball{})
        .set(r36::RigidBody{.bullet = true})
        .set(r36::Lifetime{15})
        .set(r36::Collider{.shape = r36::ColliderShape::Circle, .w = kBallSize, .density = kBallDensity,
                           .friction = 0.4f, .bounce = 0.3f});
    world.set_scope(scope);

    // OnUpdate: up raises the barrel, down lowers it; holding A charges, letting go fires a ball.
    world.system<const r36::Position, Cannon, const r36::Pad, Level, r36::Events<Fired>>("Aim")
        .each([](flecs::iter &it, size_t, const r36::Position &p, Cannon &c, const r36::Pad &pad, Level &level,
                 r36::Events<Fired> &fired) {
            const float dt = (float)it.delta_time();
            float raise = -pad.stickY;
            if (pad.Down(R36_UP)) raise = 1;
            if (pad.Down(R36_DOWN)) raise = -1;
            c.elevation = Clamp(c.elevation + raise * kAimSpeed * dt, kAimLowest, kAimHighest);
            const bool canShoot = !level.won && !level.lost && level.BallsLeft() > 0;
            if (c.waitForRelease) {
                c.waitForRelease = pad.Down(R36_A);
            } else if (pad.Down(R36_A) && canShoot) {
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

    // PostUpdate: a hard hit (a ball, a falling piece, or the slug's own fall) knocks off a piece of armor, or
    // smashes a slug that has none left. Pieces crash.
    world.system<Slug>("ArmorWearsOff").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t, Slug &s) { s.safe = std::max(0.0f, s.safe - (float)it.delta_time()); });
    world.system<const r36::Impacts, const r36::Contacts, r36::Events<ArmorLost>, r36::Events<Crash>>("Hurt")
        .kind(flecs::PostUpdate)
        .each([](const r36::Impacts &impacts, const r36::Contacts &contacts, r36::Events<ArmorLost> &lost,
                 r36::Events<Crash> &crash) {
            for (const r36::Impact &i : impacts.On<Slug>()) {
                if (i.speed > kHurtSpeed) HitSlug(i.a.get_mut<Slug>(), i.a.get<r36::Position>(), lost);
            }
            // A heavy piece (a stone) resting on a plain slug crushes it; armor takes hits, not weight.
            for (const r36::Contact &c : contacts.Between<Slug, Piece>()) {
                if (c.side != r36::Side::Top || r36::Mass(c.b) < kCrushMass) continue;
                Slug &s = c.a.get_mut<Slug>();
                if (s.armor == 0) s.smashed = true;
            }
            // A ball landing hard on a piece: the blow goes through it to the slugs it lies on (a roof, a pile
            // of planks: resting pieces would never hit them again by themselves).
            for (const r36::Impact &i : impacts.Between<Ball, Piece>()) {
                if (i.speed <= kThroughSpeed) continue;
                for (const r36::Contact &c : contacts.Between<Slug, Piece>()) {
                    if (c.b == i.b) HitSlug(c.a.get_mut<Slug>(), c.a.get<r36::Position>(), lost);
                }
            }
            for (const r36::Impact &i : impacts.On<Piece>()) {
                if (i.speed > 2 * kHurtSpeed && crash.items.size() < 4) crash.items.push_back({i.x, i.y, i.speed});
            }
            // Hits break pieces harder than they can take, and set TNT off.
            for (const r36::Impact &i : impacts.On<Breakable>()) {
                Breakable &b = i.a.get_mut<Breakable>();
                if (i.speed > b.strength) b.broken = true;
            }
            for (const r36::Impact &i : impacts.On<Explosive>()) {
                Explosive &e = i.a.get_mut<Explosive>();
                if (i.speed > kTntTrigger && e.fuse < 0) e.fuse = 0;
            }
        });

    // PostUpdate: lit TNT burns down and explodes. The blast throws what is near, breaks pieces, hits slugs and
    // lights the TNT it reaches (which goes off a moment later: chain reactions).
    world.system<Explosive, const r36::Position, Blasts, r36::Events<Exploded>>("Fuses").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t i, Explosive &e, const r36::Position &p, Blasts &blasts,
                 r36::Events<Exploded> &exploded) {
            if (e.fuse < 0) return;
            e.fuse -= (float)it.delta_time();
            if (e.fuse > 0) return;
            blasts.at.push_back({p.x, p.y});
            exploded.items.push_back({p.x, p.y});
            it.entity(i).destruct();
        });
    flecs::query<const r36::Position> bodies = world.query_builder<const r36::Position>().with<r36::RigidBody>().build();
    flecs::query<const r36::Position, Slug> slugs = world.query<const r36::Position, Slug>();
    flecs::query<const r36::Position, Breakable> breakables = world.query<const r36::Position, Breakable>();
    flecs::query<const r36::Position, Explosive> explosives = world.query<const r36::Position, Explosive>();
    world.system<Blasts, r36::Events<ArmorLost>>("Blast").kind(flecs::PostUpdate)
        .each([=](flecs::iter &it, size_t, Blasts &blasts, r36::Events<ArmorLost> &lost) {
            for (const Vector2 at : blasts.at) {
                auto reach = [at](const r36::Position &p, float &d) {   // 1 at the centre .. 0 at the edge
                    d = std::hypot(p.x - at.x, p.y - at.y);
                    return d < kBlastRadius ? 1 - d / kBlastRadius : 0.0f;
                };
                float d = 0;
                bodies.each([&](flecs::entity e, const r36::Position &p) {
                    const float k = reach(p, d);
                    if (k <= 0) return;
                    const float dx = d > 1 ? (p.x - at.x) / d : 0, dy = d > 1 ? (p.y - at.y) / d : -1;
                    r36::Push(flecs::entity(it.world(), e.id()), dx * kBlastSpeed * k, (dy - 0.3f) * kBlastSpeed * k);
                });
                slugs.each([&](const r36::Position &p, Slug &s) {
                    if (reach(p, d) > 0) HitSlug(s, p, lost);
                });
                breakables.each([&](const r36::Position &p, Breakable &b) {
                    if (reach(p, d) > 0) b.broken = true;
                });
                explosives.each([&](const r36::Position &p, Explosive &e) {
                    if (reach(p, d) > 0 && e.fuse < 0) e.fuse = kChainDelay;
                });
            }
            blasts.at.clear();
        });

    // PostUpdate: broken pieces go (the looks show them shattering).
    world.system<const Breakable, const Piece, const r36::Position, const r36::ObjectSize *, const r36::RigidBody *,
                 r36::Events<PieceBroken>>("Breaks").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t i, const Breakable &b, const Piece &piece, const r36::Position &p,
                 const r36::ObjectSize *size, const r36::RigidBody *rb, r36::Events<PieceBroken> &broken) {
            if (!b.broken) return;
            broken.items.push_back({p.x, p.y, size ? size->w : 48, size ? size->h : 48, rb ? rb->angle : 0,
                                    piece.material});
            it.entity(i).destruct();
        });

    // PostUpdate: a smashed slug, or one off the world, is squashed; the level is won when all are.
    world.system<const r36::Position, const Slug, Level, r36::Events<SlugSquashed>, r36::Events<LevelWon>>(
            "Squash").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t i, const r36::Position &p, const Slug &slug, Level &level,
                 r36::Events<SlugSquashed> &squashed, r36::Events<LevelWon> &won) {
            if (!slug.smashed && !OffTheWorld(p, level)) return;
            it.stage().entity().is_a(it.world().lookup("squashed")).set(p);
            it.entity(i).destruct();
            squashed.items.push_back({p.x, p.y});
            level.squashed++;
            if (level.squashed == level.slugs && !level.won && !level.lost) {
                level.won = true;
                won.items.push_back({});
            }
        });

    // PostUpdate: pieces that fall off the world go; a ball slows down while it rolls (Box2D balls would roll on
    // forever), and goes when it falls off or comes to rest.
    world.system<const r36::Position, const Level>("PiecesFall").kind(flecs::PostUpdate).with<Piece>()
        .each([](flecs::iter &it, size_t i, const r36::Position &p, const Level &level) {
            if (OffTheWorld(p, level)) it.entity(i).destruct();
        });
    world.system<const r36::Position, const r36::RigidBody, Ball, const Level>("BallsRest").kind(flecs::PostUpdate)
        .each([](flecs::iter &it, size_t i, const r36::Position &p, const r36::RigidBody &rb, Ball &ball,
                 const Level &level) {
            const float dt = (float)it.delta_time();
            if (rb.onFloor) {
                const float keep = std::max(0.0f, 1 - kBallRolling * dt);
                r36::SetVelocity(it.entity(i), rb.vx * keep, rb.vy);
            }
            ball.still = std::hypot(rb.vx, rb.vy) < 30 ? ball.still + dt : 0;
            if (OffTheWorld(p, level) || ball.still > kBallRests) it.entity(i).destruct();
        });

    // PostUpdate: once a shot's ball is gone (and a moment more for things to fall), the shot is judged: if it
    // squashed no slug and knocked off no armor, it missed, and the slugs laugh (unless it was the last ball:
    // then the level is lost, and they all laugh).
    flecs::query<const Ball> balls = world.query<const Ball>();
    flecs::query<const Slug> allSlugs = world.query<const Slug>();
    auto progress = [allSlugs](const Level &level) {   // goes up with every squash and every piece of armor lost
        int armor = 0;
        allSlugs.each([&](const Slug &s) { armor += s.armor; });
        return 10 * level.squashed - armor;
    };
    world.system<Level, r36::Events<Taunt>>("JudgeShot").kind(flecs::PostUpdate)
        .each([balls, progress](flecs::iter &it, size_t, Level &level, r36::Events<Taunt> &taunt) {
            if (level.won || level.lost) {
                level.judging = false;
                return;
            }
            if (level.shots > level.judgedShots) {      // a new shot: remember how things stood
                level.judgedShots = level.shots;
                level.progressAtShot = progress(level);
                level.judging = true;
                level.judgeWait = 0;
            }
            if (!level.judging || balls.count() > 0) return;
            level.judgeWait += (float)it.delta_time();
            if (level.judgeWait < kTauntWait) return;
            level.judging = false;
            if (progress(level) == level.progressAtShot && level.BallsLeft() > 0) taunt.items.push_back({});
        });

    // PostUpdate: no balls left and none flying: once things have settled, the level is lost.
    world.system<Level, r36::Events<LevelLost>>("OutOfBalls").kind(flecs::PostUpdate)
        .each([balls](flecs::iter &it, size_t, Level &level, r36::Events<LevelLost> &lost) {
            if (level.won || level.lost || level.BallsLeft() > 0 || balls.count() > 0) {
                level.waiting = 0;
                return;
            }
            level.waiting += (float)it.delta_time();
            if (level.waiting > kSettleTime) {
                level.lost = true;
                lost.items.push_back({});
            }
        });
}

bool LevelExists(int number) {
    char path[64];
    LevelPath(number, path, sizeof path);
    return FileExists(path);
}

bool StartLevel(flecs::world &world, int number) {
    char path[64];
    LevelPath(number, path, sizeof path);
    R36Tilemap *map = R36LoadTilemap(path);
    if (!map) return false;
    world.set(r36::Gravity{0, kGravity});
    Level level;
    level.number = number;
    level.title = R36PropString(R36MapProps(map), "title", "");
    level.balls = R36PropInt(R36MapProps(map), "balls", 4);
    level.width = (float)(map->width * map->tileWidth);
    level.height = (float)(map->height * map->tileHeight);
    world.set(level);
    r36::SpawnTileLayer(world, map, "ground", true);
    r36::SpawnMapObjects(world, map, "objects");
    world.get_mut<Level>().slugs = world.query<const Slug>().count();   // (queries skip the prefab)
    return true;
}

}  // namespace snails
