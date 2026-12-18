// The rules of Snails Vs Slugs, played without a window (`r36 test`), with the real levels and Box2D. Each test
// runs fixed steps of 1/60 s.
#include <gtest/gtest.h>
#include "rules/rules.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

using namespace snails;

namespace {

struct Game {
    flecs::world world;
    int fired = 0, armorLost = 0, squashed = 0, won = 0, lost = 0, broken = 0, exploded = 0, taunts = 0;   // events seen so far

    explicit Game(int level = 1) {
        world.import<rules>();
        EXPECT_TRUE(StartLevel(world, level)) << "level " << level << " did not load";
    }
    template <typename E>
    int Seen() { return (int)world.get<r36::Events<E>>().items.size(); }
    template <typename T>
    std::vector<flecs::entity> All() {
        std::vector<flecs::entity> out;
        world.query_builder().with<T>().build().each([&](flecs::entity e) { out.push_back(e); });
        return out;
    }
    flecs::entity CannonEntity() { return All<Cannon>().at(0); }
    void Fire(float elevation, float power) {   // as if aimed and let go
        Cannon &c = CannonEntity().get_mut<Cannon>();
        c.elevation = elevation;
        c.power = power;
        c.charging = true;
    }
    const r36::Position &Pos(flecs::entity e) { return e.get<r36::Position>(); }
    const Level &Lv() { return world.get<Level>(); }
    void Steps(int n) {   // (event buffers hold one step's events: count them after each step)
        for (int i = 0; i < n; i++) {
            r36::Step(world);
            fired += Seen<Fired>();
            armorLost += Seen<ArmorLost>();
            broken += Seen<PieceBroken>();
            exploded += Seen<Exploded>();
            taunts += Seen<Taunt>();
            squashed += Seen<SlugSquashed>();
            won += Seen<LevelWon>();
            lost += Seen<LevelLost>();
        }
    }
    void Hold(R36Button b, bool on = true) { world.get_mut<r36::Pad>().Hold(b, on); }
    // A thing made like a Tiled object of that prefab: centred at x, standing on `bottom`.
    flecs::entity Spawn(const char *prefab, float x, float bottom, float w, float h) {
        return world.entity().is_a(world.lookup(prefab))
            .set(r36::Position{x, bottom - h / 2}).set(r36::ObjectSize{w, h});
    }
};

constexpr float kGround = 672;      // the top of the meadow in level 1
constexpr float kOpenField = 400;   // an x with nothing around in level 1

}  // namespace

TEST(SnailsVsSlugs, LevelOneHasACannonThreeSlugsAndFourBalls) {
    Game g;
    EXPECT_EQ(g.Lv().title, "Slug Hill");
    EXPECT_EQ(g.Lv().slugs, 3);
    EXPECT_EQ(g.Lv().balls, 4);
    EXPECT_EQ(g.Lv().width, 36 * 32);
    EXPECT_EQ(g.All<Cannon>().size(), 1u);
    EXPECT_GT(g.All<Piece>().size(), 8u);
    g.Steps(1);
    for (flecs::entity p : g.All<Piece>()) EXPECT_TRUE(p.has<vphysics::Body>());
    for (flecs::entity s : g.All<Slug>()) EXPECT_TRUE(s.has<vphysics::Body>());
}

TEST(SnailsVsSlugs, ThereIsNoLevelNinetyNine) {
    EXPECT_TRUE(LevelExists(1));
    EXPECT_FALSE(LevelExists(99));
    flecs::world world;
    world.import<rules>();
    EXPECT_FALSE(StartLevel(world, 99));
}

// Every building stands still until a ball hits it, and no slug gets hurt by the level starting.
TEST(SnailsVsSlugs, TheBuildingsStandStill) {
    for (int level = 1; LevelExists(level); level++) {
        Game g(level);
        std::vector<flecs::entity> pieces = g.All<Piece>();
        std::vector<r36::Position> start;
        for (flecs::entity p : pieces) start.push_back(g.Pos(p));
        g.Steps(300);
        EXPECT_EQ(g.armorLost, 0) << "level " << level;
        EXPECT_EQ(g.Lv().squashed, 0) << "level " << level;
        ASSERT_EQ(g.All<Piece>().size(), pieces.size()) << "level " << level << ": a piece fell off the world";
        for (size_t i = 0; i < pieces.size(); i++) {
            EXPECT_NEAR(g.Pos(pieces[i]).x, start[i].x, 2.0f) << "level " << level << ", piece " << i;
            EXPECT_NEAR(g.Pos(pieces[i]).y, start[i].y, 2.0f) << "level " << level << ", piece " << i;
        }
    }
}

TEST(SnailsVsSlugs, AFallingStoneSquashesASlug) {
    Game g;
    g.Spawn("slug", kOpenField, kGround, 44, 30);
    g.Spawn("stone", kOpenField, kGround - 250, 48, 48);
    g.Steps(90);
    EXPECT_EQ(g.squashed, 1);
    EXPECT_EQ(g.Lv().squashed, 1);
    EXPECT_EQ(g.All<Squashed>().size(), 1u) << "the squashed slug shows for a moment";
    g.Steps(60);
    EXPECT_EQ(g.All<Squashed>().size(), 0u) << "then it goes";
}

TEST(SnailsVsSlugs, AGentleLandingDoesNotHurt) {
    Game g;
    flecs::entity slug = g.Spawn("slug", kOpenField, kGround - 4, 44, 30);
    g.Spawn("wood", kOpenField, kGround - 38, 100, 20);   // a plank laid on it from a little above
    g.Steps(120);
    EXPECT_EQ(g.squashed, 0);
    ASSERT_TRUE(slug.is_alive());
    EXPECT_FALSE(slug.get<Slug>().smashed);
}

// Armor: each hard hit knocks off one piece; the hit after the last piece squashes. (Falling crates: a stone
// would also crush the slug once it has no armor left, see AStoneRestingOnAPlainSlugCrushesIt.)
TEST(SnailsVsSlugs, AHelmetSlugNeedsTwoHits) {
    Game g;
    flecs::entity slug = g.Spawn("helmet_slug", kOpenField, kGround, 44, 30);
    EXPECT_EQ(slug.get<Slug>().armor, 1);
    g.Spawn("crate", kOpenField, kGround - 250, 48, 48);
    g.Steps(120);
    EXPECT_EQ(g.armorLost, 1) << "the helmet flew off";
    EXPECT_EQ(g.squashed, 0);
    ASSERT_TRUE(slug.is_alive());
    EXPECT_EQ(slug.get<Slug>().armor, 0);
    g.Spawn("crate", g.Pos(slug).x, kGround - 300, 48, 48);
    g.Steps(120);
    EXPECT_EQ(g.squashed, 1);
}

TEST(SnailsVsSlugs, AKnightNeedsThreeHits) {
    Game g;
    flecs::entity slug = g.Spawn("knight_slug", kOpenField, kGround, 44, 30);
    EXPECT_EQ(slug.get<Slug>().armor, 2);
    for (int hit = 1; hit <= 3; hit++) {
        ASSERT_TRUE(slug.is_alive()) << "hit " << hit;
        g.Spawn("crate", g.Pos(slug).x, kGround - 300, 48, 48);
        g.Steps(120);
    }
    EXPECT_EQ(g.armorLost, 2);
    EXPECT_EQ(g.squashed, 1);
}

// One crash is one hit: a stone that lands and bounces on a knight takes one piece, not all of them.
TEST(SnailsVsSlugs, OneCrashTakesOnePiece) {
    Game g;
    g.Spawn("knight_slug", kOpenField, kGround, 44, 30);
    g.Spawn("stone", kOpenField, kGround - 250, 48, 48);
    g.Steps(120);
    EXPECT_EQ(g.armorLost, 1);
    EXPECT_EQ(g.squashed, 0);
}

// The player meets tougher slugs gradually: plain ones first, helmets from level 4, knights from level 6.
TEST(SnailsVsSlugs, ArmorComesGradually) {
    auto toughest = [](int level) {
        Game g(level);
        int most = 0;
        for (flecs::entity s : g.All<Slug>()) most = std::max(most, s.get<Slug>().armor);
        return most;
    };
    for (int level = 1; level <= 3; level++) EXPECT_EQ(toughest(level), 0) << "level " << level;
    EXPECT_EQ(toughest(4), 1) << "helmets start at level 4";
    EXPECT_EQ(toughest(5), 1);
    EXPECT_EQ(toughest(6), 2) << "knights start at level 6";
}

// Breaking: each kind of piece takes hits up to its strength.
TEST(SnailsVsSlugs, GlassBreaksFromAShortFall) {
    Game g;
    g.Spawn("glass", kOpenField, kGround - 100, 80, 20);
    g.Steps(60);
    EXPECT_EQ(g.broken, 1);
}

TEST(SnailsVsSlugs, StoneNeverBreaks) {
    Game g;
    flecs::entity stone = g.Spawn("stone", kOpenField, kGround - 300, 48, 48);
    g.Steps(90);
    EXPECT_EQ(g.broken, 0);
    EXPECT_TRUE(stone.is_alive());
}

TEST(SnailsVsSlugs, AShortFallDoesNotBreakAPlankButACannonBallDoes) {
    Game g;
    flecs::entity plank = g.Spawn("wood", kOpenField, kGround - 40, 120, 20);
    g.Steps(60);
    EXPECT_TRUE(plank.is_alive());
    g.world.entity().is_a(g.world.lookup("ball"))
        .set(r36::Position{kOpenField - 200, kGround - 30}).set(r36::RigidBody{.bullet = true, .vx = 1100});
    g.Steps(60);
    EXPECT_FALSE(plank.is_alive());
    EXPECT_GE(g.broken, 1) << "(the ball may go on to break the level's own pieces)";
}

// Explosions: TNT goes off when knocked hard; the blast breaks, throws and hits what is near.
TEST(SnailsVsSlugs, KnockedTntExplodesAndHitsWhatIsNear) {
    Game g;
    g.Spawn("tnt", kOpenField, kGround, 48, 48);
    flecs::entity crate = g.Spawn("crate", kOpenField + 90, kGround, 48, 48);
    g.Spawn("slug", kOpenField - 90, kGround, 44, 30);
    g.Spawn("stone", kOpenField, kGround - 300, 48, 48);   // dropped on the TNT
    g.Steps(90);
    EXPECT_EQ(g.exploded, 1);
    EXPECT_FALSE(crate.is_alive()) << "the blast breaks the crate";
    EXPECT_EQ(g.squashed, 1) << "and squashes the slug";
}

TEST(SnailsVsSlugs, TntSetsOffTntNearItOneAfterAnother) {
    Game g;
    std::vector<flecs::entity> tnt;
    for (int i = 0; i < 3; i++) tnt.push_back(g.Spawn("tnt", kOpenField + i * 130.0f, kGround, 48, 48));
    flecs::entity farTnt = g.Spawn("tnt", kOpenField + 2 * 130 + 400, kGround, 48, 48);
    g.Steps(1);
    tnt[0].get_mut<Explosive>().fuse = 0;   // lit
    g.Steps(2);
    EXPECT_EQ(g.exploded, 1) << "the next one waits a moment (kChainDelay)";
    g.Steps(30);
    EXPECT_EQ(g.exploded, 3) << "a chain reaction";
    EXPECT_TRUE(farTnt.is_alive()) << "TNT out of reach stays";
}

TEST(SnailsVsSlugs, LevelThreeHasGlassAndTnt) {
    Game g(3);
    int glass = 0, tnt = 0;
    for (flecs::entity p : g.All<Piece>()) {
        glass += p.get<Piece>().material == PieceKind::Glass;
        tnt += p.get<Piece>().material == PieceKind::Tnt;
    }
    EXPECT_EQ(glass, 2);
    EXPECT_EQ(tnt, 2);
    EXPECT_EQ(g.Lv().slugs, 4);
}

// Level 3's TNT crates are out of each other's reach: one blast never sets off the other.
TEST(SnailsVsSlugs, LevelThreesTntIsTooFarApartForAChain) {
    Game g(3);
    std::vector<flecs::entity> tnt;
    for (flecs::entity p : g.All<Piece>())
        if (p.get<Piece>().material == PieceKind::Tnt) tnt.push_back(p);
    ASSERT_EQ(tnt.size(), 2u);
    EXPECT_GT(std::fabs(g.Pos(tnt[0]).x - g.Pos(tnt[1]).x), kBlastRadius + 100);
}

// A plank lying on a slug does not hurt it, but a ball landing hard on the plank does: the blow goes through.
TEST(SnailsVsSlugs, ABallLandingOnARoofHitsTheSlugUnderIt) {
    Game g;
    flecs::entity slug = g.Spawn("helmet_slug", kOpenField, kGround, 44, 30);
    g.Spawn("stone", kOpenField, kGround - 30, 120, 30);   // a heavy slab resting on the slug: it never breaks
    g.Steps(60);
    ASSERT_EQ(slug.get<Slug>().armor, 1) << "resting on it does not hurt";
    g.world.entity().is_a(g.world.lookup("ball"))
        .set(r36::Position{kOpenField, kGround - 400}).set(r36::RigidBody{.bullet = true, .vy = 300});
    g.Steps(60);
    EXPECT_EQ(g.armorLost, 1) << "the ball's blow knocked the helmet off through the slab";
}

// Weight: a stone block set down gently on a plain slug crushes it; a helmet slug holds it up.
TEST(SnailsVsSlugs, AStoneRestingOnAPlainSlugCrushesIt) {
    Game g;
    g.Spawn("slug", kOpenField, kGround, 44, 30);
    g.Steps(30);
    g.Spawn("stone", kOpenField, kGround - 31, 48, 48);   // just above it: it settles without a hard hit
    g.Steps(30);
    EXPECT_EQ(g.squashed, 1);
}

TEST(SnailsVsSlugs, AHelmetSlugHoldsUpAStone) {
    Game g;
    g.Spawn("helmet_slug", kOpenField, kGround, 44, 30);
    g.Steps(30);
    g.Spawn("stone", kOpenField, kGround - 31, 48, 48);
    g.Steps(30);
    EXPECT_EQ(g.squashed, 0);
    EXPECT_EQ(g.armorLost, 0);
}

TEST(SnailsVsSlugs, AFallFromHighSquashesTheSlugItself) {
    Game g;
    g.Spawn("slug", kOpenField, kGround - 200, 44, 30);
    g.Steps(90);
    EXPECT_EQ(g.squashed, 1);
}

TEST(SnailsVsSlugs, UpRaisesTheBarrelUntilItsHighest) {
    Game g;
    const float start = g.CannonEntity().get<Cannon>().elevation;
    g.Hold(R36_UP);
    g.Steps(30);
    EXPECT_NEAR(g.CannonEntity().get<Cannon>().elevation, start + kAimSpeed * 0.5f, 1.0f);
    g.Steps(200);
    EXPECT_EQ(g.CannonEntity().get<Cannon>().elevation, kAimHighest);
}

TEST(SnailsVsSlugs, ACannonFacingLeftShootsLeft) {
    const Cannon right{.elevation = 30}, left{.elevation = 30, .facing = -1};
    EXPECT_GT(ShotVelocity(right).x, 0);
    EXPECT_LT(ShotVelocity(left).x, 0);
    EXPECT_LT(ShotVelocity(left).y, 0) << "upwards";
    EXPECT_NEAR(ShotVelocity(left).x, -ShotVelocity(right).x, 0.01f);
}

TEST(SnailsVsSlugs, HoldingAChargesAndLettingGoFiresOneBall) {
    Game g;
    g.Steps(1);   // (a press already held when the level starts is ignored: AStillHeldWhenALevelStartsDoesNotShoot)
    g.Hold(R36_A);
    g.Steps(36);   // 0.6 s: half power
    EXPECT_NEAR(g.CannonEntity().get<Cannon>().power, 0.5f, 0.03f);
    EXPECT_EQ(g.All<Ball>().size(), 0u);
    g.Hold(R36_A, false);
    g.Steps(1);
    EXPECT_EQ(g.fired, 1);
    EXPECT_EQ(g.Lv().BallsLeft(), 3);
    ASSERT_EQ(g.All<Ball>().size(), 1u);
    g.Steps(1);
    EXPECT_GT(g.All<Ball>()[0].get<r36::RigidBody>().vx, 0);
}

// The game sets waitForRelease when A only brought the cannon into view: that press does not shoot.
TEST(SnailsVsSlugs, APressThatOnlyBringsTheCannonIntoViewDoesNotShoot) {
    Game g;
    g.CannonEntity().get_mut<Cannon>().waitForRelease = true;
    g.Hold(R36_A);
    g.Steps(20);
    g.Hold(R36_A, false);
    g.Steps(2);
    EXPECT_EQ(g.fired, 0);
    g.Hold(R36_A);   // the next press does
    g.Steps(20);
    g.Hold(R36_A, false);
    g.Steps(2);
    EXPECT_EQ(g.fired, 1);
}

// The press of A that starts the next level is still held when it begins: letting go must not fire.
TEST(SnailsVsSlugs, AStillHeldWhenALevelStartsDoesNotShoot) {
    Game g;
    g.Hold(R36_A);
    StartLevel(g.world, 2);
    g.Steps(20);
    g.Hold(R36_A, false);
    g.Steps(2);
    EXPECT_EQ(g.fired, 0);
}

// Taunts: a shot that hurts no slug makes some of them laugh (the Taunt event), once its ball is gone.
TEST(SnailsVsSlugs, AShotThatHurtsNoSlugMakesThemLaugh) {
    Game g;
    g.Steps(30);
    g.Fire(85, 0);   // straight up: it lands by the cannon
    g.Steps(240);
    EXPECT_EQ(g.fired, 1);
    EXPECT_EQ(g.squashed, 0);
    EXPECT_EQ(g.taunts, 1);
    EXPECT_FALSE(g.Lv().lost);
}

TEST(SnailsVsSlugs, AShotThatWinsIsNoTaunt) {
    Game g;
    g.Steps(30);
    g.Fire(20, 0.75f);   // (a shot that clears level 1: see DISABLED_FindShots)
    g.Steps(480);
    EXPECT_EQ(g.won, 1);
    EXPECT_EQ(g.taunts, 0);
}

TEST(SnailsVsSlugs, MissingWithTheLastBallLosesInsteadOfTaunting) {
    Game g;
    g.Steps(30);
    g.world.get_mut<Level>().shots = g.Lv().balls - 1;
    g.Fire(85, 0);
    g.Steps(480);
    EXPECT_EQ(g.taunts, 0);
    EXPECT_EQ(g.lost, 1) << "(then every slug laughs: the looks do it on LevelLost)";
}

TEST(SnailsVsSlugs, WithNoBallsLeftTheCannonDoesNotFire) {
    Game g;
    g.world.get_mut<Level>().shots = 4;
    g.Hold(R36_A);
    g.Steps(30);
    g.Hold(R36_A, false);
    g.Steps(2);
    EXPECT_EQ(g.fired, 0);
    EXPECT_EQ(g.All<Ball>().size(), 0u);
}

TEST(SnailsVsSlugs, ABallThatComesToRestGoes) {
    Game g;
    g.world.entity().is_a(g.world.lookup("ball")).set(r36::Position{kOpenField, kGround - 14});
    g.Steps(30);
    EXPECT_EQ(g.All<Ball>().size(), 1u);
    g.Steps(60);
    EXPECT_EQ(g.All<Ball>().size(), 0u);
}

TEST(SnailsVsSlugs, OutOfBallsTheLevelIsLostOnceThingsSettle) {
    Game g;
    g.world.get_mut<Level>().shots = 4;
    g.Steps((int)(kSettleTime * 60) - 10);
    EXPECT_FALSE(g.Lv().lost) << "it waits for falling pieces first";
    g.Steps(20);
    EXPECT_TRUE(g.Lv().lost);
    g.Steps(60);
    EXPECT_EQ(g.lost, 1);
}

TEST(SnailsVsSlugs, SquashingEverySlugWinsOnce) {
    Game g;
    for (flecs::entity s : g.All<Slug>()) s.get_mut<Slug>().smashed = true;
    g.Steps(1);
    EXPECT_EQ(g.squashed, 3);
    EXPECT_TRUE(g.Lv().won);
    g.world.get_mut<Level>().shots = 4;   // the last ball does not lose a won level
    g.Steps(300);
    EXPECT_EQ(g.won, 1);
    EXPECT_FALSE(g.Lv().lost);
}

TEST(SnailsVsSlugs, ASlugKnockedOffTheWorldIsSquashed) {
    Game g;
    g.Steps(1);   // (bodies are made at the start of a step)
    r36::Teleport(g.All<Slug>()[0], -500, 300);
    g.Steps(1);
    EXPECT_EQ(g.squashed, 1);
}

// The log bridge's tile has a collision shape (Tiled's tile collision editor): the crate tower stands on the
// logs, 3 pixels into the tile, not on the tile's top edge.
TEST(SnailsVsSlugs, TheLogBridgeCollidesOnlyWhereItsLogsAre) {
    Game g;
    const R36TileLayer *layer = g.world.lookup("ground").get<r36::TileLayer>().layer;
    R36TileShape shapes[4];
    ASSERT_EQ(R36TileShapes(layer, 31, 17, shapes, 4), 1);
    EXPECT_EQ(shapes[0].shape, R36_SHAPE_RECT);
    EXPECT_EQ(shapes[0].y, 3);
    EXPECT_EQ(shapes[0].height, 11);
    EXPECT_EQ(R36TileShapes(layer, 2, 21, shapes, 4), 0) << "grass collides as its whole square";
    g.Steps(60);
    float lowest = 0;
    for (flecs::entity c : g.All<Piece>())
        if (g.Pos(c).x > 950) lowest = std::max(lowest, g.Pos(c).y);
    EXPECT_NEAR(lowest, 17 * 32 + 3 - 24, 1.5f) << "the bottom crate's centre, on the logs";
}

// Not a test: searches for shots that clear each level, to check new levels can be won and how many balls they
// take (r36 test -- --gtest_also_run_disabled_tests --gtest_filter=*FindShots*). Greedy: the best first shot,
// then the best second one after it, and so on. Prints the shots (elevation, power) and the slugs each leaves.
TEST(SnailsVsSlugs, DISABLED_FindShots) {
    for (int level = 1; LevelExists(level); level++) {
        auto play = [level](const std::vector<std::pair<float, float>> &shots, int &left) {
            Game g(level);
            g.Steps(30);
            for (auto [elevation, power] : shots) {
                Cannon &c = g.CannonEntity().get_mut<Cannon>();
                c.elevation = elevation;
                c.power = power;
                c.charging = true;
                g.Steps(480);
            }
            left = 10 * (g.Lv().slugs - g.Lv().squashed);   // (armor left counts too: knocking off a helmet is progress)
            for (flecs::entity s : g.All<Slug>()) left += s.get<Slug>().armor;
            if (getenv("SHOW")) for (flecs::entity s : g.All<Slug>())
                printf("  left: armor %d at %.0f, %.0f\n", s.get<Slug>().armor, g.Pos(s).x, g.Pos(s).y);
        };
        std::vector<std::pair<float, float>> plan;
        for (int shot = 0; shot < Game(level).Lv().balls; shot++) {
            int best = 99;
            std::pair<float, float> pick{};
            for (float e = kAimLowest; e <= kAimHighest; e += 5)
                for (float p = 0; p <= 1.001f; p += 0.05f) {
                    auto tryPlan = plan;
                    tryPlan.push_back({e, p});
                    int left = 0;
                    play(tryPlan, left);
                            if (left < best) best = left, pick = {e, p};
                }
            plan.push_back(pick);
            printf("level %d shot %d: elevation %.0f power %.2f -> %d slugs left\n", level, shot + 1, pick.first,
                   pick.second, (best + 9) / 10);
            if (best == 0) break;
        }
        int left = 0;
        setenv("SHOW", "1", 1);
        play(plan, left);
        unsetenv("SHOW");
    }
}
