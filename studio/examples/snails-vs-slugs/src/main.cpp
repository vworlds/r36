// Snails Vs Slugs
// A grumpy snail works a cannon; slugs hide in buildings and laugh at its misses. Knock the buildings down on them:
// squash every slug to finish the level. Left and right look around the level, up and down aim (the snail turns
// the crank), hold A to charge, let go to fire, X looks back at the cannon (the camera also goes back by itself
// after each shot), B starts the level again, START goes to the title's menu (go on, new game, choose a level, reset).
// Testing cheat, only on the laptop: hold L1 (Q) and press R1 (W) to skip to the next level.
//   src/rules/  what happens (module `rules`, physics by Box2D): runs in the tests too (tests/, `r36 test`)
//   this file   how it looks and sounds (module `looks`), the camera, and the screen it plays on
//   art/        make_assets.sh draws the pieces and writes the levels (assets/levels/NN.tmj, Tiled maps)
// Guides: r36 docs box2d, r36 docs ecs, r36 docs flecs.
#include <cmath>
#include <memory>
#include <vector>

#include "r36.h"
#include "rules/menu.hpp"
#include "rules/rules.hpp"

using namespace snails;

namespace {

const Color INK = {30, 40, 70, 255};
// Sizes are multiples of 8 (the studio's pixel font is sharp at those); big text shrinks to fit (FitStyle).
const R36TextStyle HUD = {.size = 24, .color = WHITE, .outline = INK, .outlineWidth = 3};
const R36TextStyle BIG = {.size = 48, .color = GOLD, .outline = INK, .outlineWidth = 5};
const R36TextStyle TITLE = {.size = 40, .color = WHITE, .outline = INK, .outlineWidth = 5};
constexpr int kTextRoom = R36_SCREEN_WIDTH - 64;   // the widest a line of text may be
constexpr int kHintSize = 16;
constexpr const char *kHint = "{LEFT}{RIGHT} look  {UP}{DOWN} aim  hold {A} to shoot  {X} cannon  {START} menu";

constexpr float kPanSpeed = 900;      // pixels per second, looking around
constexpr float kIntroHold = 1.2f;    // seconds looking at the buildings when a level starts
constexpr float kIntroGlide = 1.8f;   // seconds gliding back to the cannon
constexpr float kAfterShot = 1.0f;    // seconds looking at the damage after a shot, before going back
constexpr float kQuickGlide = 0.6f;   // seconds gliding back when A is pressed with the cannon out of sight

std::unique_ptr<flecs::world> world;
int levelNumber = 1;                  // the level being played, or to go on from (saved as "level")
int levelCount = 0;                   // how many there are (assets/levels/NN.tmj)
R36Text *countText, *bigText, *subText, *titleText;
float hintAlpha = 1;            // the controls hint fades out after a while
const char *prompt = nullptr;   // a button prompt under the win/lose text ("{A} next"), or none

// --- Looks-only components (the rules never see them).
struct Laughing {                     // a slug laughing at the player: bouncing, "HA HA!", its laughing picture
    float t = 0;                      // seconds so far
    float length = 2.2f;              // how long it laughs (out of balls: until the level restarts)
};
struct Snail {                        // the snail who works the cannon's crank; not happy about the slugs
    flecs::entity cannon;
    float baseX = 0;                  // where it stands (it shakes when angry)
    float crank = 0;                  // the crank's angle (degrees): turns as the cannon aims
    float lastElevation = -1;
    float cranking = 0;               // seconds it has been cranking (it bobs)
    float angry = 0;                  // seconds left being angry (red, steaming, shaking)
};
constexpr float kCrankTurns = 10;     // crank degrees per degree of aim
constexpr float kAngryTime = 2.5f;

bool AnyLaughing() { return world->query<const Laughing>().count() > 0; }

// --- The camera: looks at the buildings first, then glides to the cannon; follows a fired ball, looks at the
// damage a moment and glides back to the cannon for the next shot. Left and right look around (and stop the
// glide); A with the cannon out of sight goes back at once. It never leaves the map.
enum class View { Intro, Free, Follow, Watch, Home };
struct Camera {
    View view = View::Intro;
    float x = 0;                      // the screen's left edge in the world
    float clock = 0;                  // seconds in the current view
    float from = 0;                   // where a glide started
    float glide = kIntroGlide;        // how long it takes
    int shotsSeen = 0;
} cam;

float MaxCameraX() { return std::max(0.0f, world->get<Level>().width - R36_SCREEN_WIDTH); }

// Where the camera looks at the cannon from (the cannon near the edge it shoots from).
float HomeX() {
    float x = 0;
    world->query<const r36::Position, const Cannon>().each([&](const r36::Position &p, const Cannon &c) {
        x = c.facing >= 0 ? p.x - 200 : p.x - (R36_SCREEN_WIDTH - 200);
    });
    return Clamp(x, 0, MaxCameraX());
}

// Where a level starts looking: the far side, where the cannon shoots to.
float IntroX() {
    float x = MaxCameraX();
    world->query<const Cannon>().each([&](const Cannon &c) { x = c.facing >= 0 ? MaxCameraX() : 0; });
    return x;
}

// The newest ball still flying (its x), or false.
bool NewestBall(float &x) {
    flecs::entity_t newest = 0;
    world->query<const r36::Position, const Ball>().each([&](flecs::entity e, const r36::Position &p, const Ball &) {
        if (e.id() > newest) newest = e.id(), x = p.x;
    });
    return newest != 0;
}

bool CannonInSight() {
    bool seen = false;
    world->query<const r36::Position, const Cannon>().each([&](const r36::Position &p, const Cannon &) {
        seen = p.x > cam.x + 40 && p.x < cam.x + R36_SCREEN_WIDTH - 40;
    });
    return seen;
}

void GoHome(float seconds) {
    cam.view = View::Home;
    cam.clock = 0;
    cam.from = cam.x;
    cam.glide = seconds;
}

void UpdateCamera(float dt) {
    cam.clock += dt;
    const float pan = R36Stick(0).x + R36Stick(1).x;   // (the left stick follows the d-pad too)
    if (std::fabs(pan) > 0.25f) {
        cam.view = View::Free;
        cam.x += Clamp(pan, -1, 1) * kPanSpeed * dt;
    }
    if (R36ButtonPressed(R36_X)) GoHome(kIntroGlide);
    const Level &level = world->get<Level>();
    if (level.shots > cam.shotsSeen) {                 // a ball was fired: follow it
        cam.shotsSeen = level.shots;
        cam.view = View::Follow;
    }
    switch (cam.view) {
        case View::Intro:
            if (cam.clock > kIntroHold) GoHome(kIntroGlide);
            else cam.x = IntroX();
            break;
        case View::Home: {
            const float t = std::min(1.0f, cam.clock / cam.glide);
            const float ease = t * t * (3 - 2 * t);
            cam.x = cam.from + (HomeX() - cam.from) * ease;
            if (t >= 1) cam.view = View::Free;
            break;
        }
        case View::Follow: {
            float bx = 0;
            if (NewestBall(bx)) cam.x += (bx - R36_SCREEN_WIDTH * 0.45f - cam.x) * std::min(1.0f, 6 * dt);
            else cam.view = View::Watch, cam.clock = 0;   // the ball came to rest or fell off
            break;
        }
        case View::Watch:
            if (cam.clock > kAfterShot && !AnyLaughing() && !level.won && !level.lost) GoHome(kIntroGlide);
            break;
        case View::Free:
            break;
    }
    cam.x = Clamp(cam.x, 0, MaxCameraX());
    R36MainCamera()->x = std::round(cam.x);
    R36MainCamera()->y = 0;
}

// --- Drawings in the world: the power bar above the cannon, and arrows at the screen's edges pointing at slugs
// out of sight.
void DrawWorldExtras(R36Drawing *) {
    world->query<const r36::Position, const Cannon>().each([](const r36::Position &p, const Cannon &c) {
        if (!c.charging) return;
        const float x = p.x - 40, y = p.y - 70;
        DrawRectangle((int)x, (int)y, 80, 12, Fade(BLACK, 0.5f));
        DrawRectangle((int)x + 2, (int)y + 2, (int)(76 * c.power), 8, c.power < 1 ? ORANGE : RED);
    });
    // The crank on the cannon's back, turned by the snail.
    world->query<const Snail>().each([](const Snail &sn) {
        const r36::Position &p = sn.cannon.get<r36::Position>();
        const int facing = sn.cannon.get<Cannon>().facing;
        const Vector2 at = {p.x - facing * 26.0f, p.y + 12};   // (the snail's nose touches it)
        DrawCircleV(at, 12, {90, 60, 40, 255});
        DrawCircleV(at, 8, {200, 170, 90, 255});
        const float a = sn.crank * DEG2RAD;
        const Vector2 end = {at.x + std::cos(a) * 11, at.y + std::sin(a) * 11};
        DrawLineEx(at, end, 4, {60, 64, 80, 255});
        DrawCircleV(end, 4, {150, 40, 40, 255});
    });
    // Laughing slugs say so.
    world->query<const r36::Position, const Laughing>().each([](const r36::Position &p, const Laughing &l) {
        const char *ha = std::fmod(l.t, 0.6f) < 0.3f ? "HA HA!" : "HA!";
        const int w = MeasureText(ha, 16);
        const int x = (int)p.x - w / 2, y = (int)(p.y - 52 - 6 * std::fabs(std::sin(l.t * 12)));
        for (int dx = -2; dx <= 2; dx += 2)
            for (int dy = -2; dy <= 2; dy += 2) DrawText(ha, x + dx, y + dy, 16, INK);
        DrawText(ha, x, y, 16, {255, 230, 90, 255});
    });
    const float left = cam.x, right = cam.x + R36_SCREEN_WIDTH;
    world->query<const r36::Position, const Slug>().each([&](const r36::Position &p, const Slug &) {
        if (p.x > left - 20 && p.x < right + 20) return;
        const float y = Clamp(p.y, 60, R36_SCREEN_HEIGHT - 20);
        if (p.x >= right) DrawTriangle({right - 6, y}, {right - 24, y - 12}, {right - 24, y + 12}, {120, 200, 60, 230});
        else DrawTriangle({left + 6, y}, {left + 24, y + 12}, {left + 24, y - 12}, {120, 200, 60, 230});
    });
}

// The slug sheet (assets/slug.png, 64x64 frames): the slug with its armor, squashed, and the pieces alone.
enum SlugFrame { kPlain, kHelmet, kKnight, kSquashed, kHelmetPiece, kShieldPiece, kLaughing };   // kLaughing + armor

bool CannonIsRightOf(const flecs::query<const r36::Position, const Cannon> &cannons, float x) {
    bool right = false;
    cannons.each([&](const r36::Position &p, const Cannon &) { right = p.x > x; });
    return right;
}

// A lost piece of armor flying off (looks only: the rules never see it).
struct Flying {
    float vx, vy, spin;
};
constexpr float kPieceGravity = 900;

// An explosion's flash: it grows and fades (looks only).
struct Boom {
    float age = 0;
};
constexpr float kBoomTime = 0.35f;

// The "bits" sheet (made in MakePictures): splinters of each kind of piece, 12x8.
int BitFrame(PieceKind kind) {
    switch (kind) {
        case PieceKind::Glass: return 1;
        case PieceKind::Crate: return 2;
        case PieceKind::Stone:
        case PieceKind::Tnt: return 3;
        case PieceKind::Wood: break;
    }
    return 0;
}

// Splinters flying from (x, y), spread over a w x h piece.
void Splinters(flecs::world stage, float x, float y, float w, float h, int frame, int count, float speed) {
    for (int i = 0; i < count; i++) {
        const float fx = (float)GetRandomValue(-50, 50) / 100.0f, fy = (float)GetRandomValue(-50, 50) / 100.0f;
        stage.entity()
            .set(r36::Position{x + fx * w, y + fy * h})
            .set(r36::Sprite{.sheet = "bits", .frame = frame, .depth = 5, .angle = (float)GetRandomValue(0, 360)})
            .set(Flying{fx * 2 * speed + (float)GetRandomValue(-60, 60), -speed * (0.5f + (float)GetRandomValue(0, 50) / 100.0f),
                        (float)GetRandomValue(-720, 720)})
            .set(r36::Lifetime{1.2f});
    }
}

// --- How things look and sound. Only in the game: the tests run the rules without it.
struct looks {
    explicit looks(flecs::world &w) {
        w.module<looks>();
        w.import<r36::drawing>();
        w.import<rules>();
        w.lookup("wood").set(r36::Sprite{.sheet = "wood", .depth = 2});
        w.lookup("stone").set(r36::Sprite{.sheet = "stone", .depth = 2});
        w.lookup("crate").set(r36::Sprite{.sheet = "crate", .depth = 2});
        w.lookup("glass").set(r36::Sprite{.sheet = "glass", .depth = 2});
        w.lookup("tnt").set(r36::Sprite{.sheet = "tnt", .depth = 2});
        w.component<Boom>();
        w.lookup("slug").set(r36::Sprite{.sheet = "slug", .depth = 1});
        w.lookup("squashed").set(r36::Sprite{.sheet = "slug", .frame = kSquashed, .depth = 1});
        w.component<Flying>();
        w.lookup("ball").set(r36::Sprite{.sheet = "ball", .depth = 3});
        w.lookup("cannon").set(r36::Sprite{.sheet = "barrel", .depth = 4});

        // Pieces are stretched to the size of their Tiled object; tall wood is a post.
        w.system<const r36::ObjectSize, r36::Sprite>("FitPieces").kind(flecs::PreStore).with<Piece>()
            .each([](const r36::ObjectSize &size, r36::Sprite &s) {
                if (s.sheet && TextIsEqual(s.sheet, "wood") && size.h > size.w) s.sheet = "woodV";
                float fw = 0, fh = 0;
                if (!R36SheetFrameSize(s.sheet, &fw, &fh)) return;
                s.scaleX = size.w / fw;
                s.scaleY = size.h / fh;
            });
        // The barrel points where the cannon aims; slugs wear the armor they have left.
        w.system<const Cannon, r36::Sprite>("PointBarrel").kind(flecs::PreStore)
            .each([](const Cannon &c, r36::Sprite &s) { s.angle = AimAngle(c); });
        w.system<const Slug, r36::Sprite>("HurtSlugs").kind(flecs::PreStore)
            .each([](const Slug &slug, r36::Sprite &s) { s.frame = slug.armor >= 2 ? kKnight : slug.armor; });
        // Slugs look at the cannon (the picture looks left: turned when the cannon is to their right), squashed
        // ones too.
        flecs::query<const r36::Position, const Cannon> cannons = w.query<const r36::Position, const Cannon>();
        w.system<const r36::Position, r36::Sprite>("FaceTheCannon").kind(flecs::PreStore)
            .with<Slug>().oper(flecs::Or).with<Squashed>()
            .each([cannons](const r36::Position &p, r36::Sprite &s) { s.flipX = CannonIsRightOf(cannons, p.x); });

        // A missed shot: one or two of the slugs the player can see laugh (any, if none is in sight). Out of
        // balls: all of them, until the level restarts. The snail gets angry either way.
        w.component<Laughing>();
        w.component<Snail>();
        flecs::query<const r36::Position, const Slug> slugs = w.query<const r36::Position, const Slug>();
        w.system<const r36::Events<Taunt>, const r36::Events<LevelLost>>("SlugsLaugh").kind(flecs::PostUpdate)
            .each([slugs](flecs::iter &it, size_t, const r36::Events<Taunt> &taunt,
                          const r36::Events<LevelLost> &lost) {
                if (taunt.items.empty() && lost.items.empty()) return;
                const bool all = !lost.items.empty();
                std::vector<flecs::entity> inSight, others;
                slugs.each([&](flecs::entity e, const r36::Position &p, const Slug &) {
                    (p.x > cam.x && p.x < cam.x + R36_SCREEN_WIDTH ? inSight : others).push_back(e);
                });
                std::vector<flecs::entity> laughers;
                if (all) {                                   // every slug
                    laughers = inSight;
                    laughers.insert(laughers.end(), others.begin(), others.end());
                } else {                                     // one or two, of those in sight if any
                    laughers = inSight.empty() ? others : inSight;
                    for (size_t i = laughers.size(); i > 1; i--)
                        std::swap(laughers[i - 1], laughers[GetRandomValue(0, (int)i - 1)]);
                    laughers.resize(std::min(laughers.size(), (size_t)GetRandomValue(1, 2)));
                }
                int voices = 0;
                for (flecs::entity e : laughers) {
                    flecs::entity(it.stage(), e.id()).set(Laughing{.length = all ? 1e9f : 2.2f});
                    if (voices++ < 3) R36PlaySoundPitch("laugh", 0.85f + 0.12f * (float)voices);
                }
                it.world().query<Snail>().each([all](Snail &sn) { sn.angry = all ? 1e9f : kAngryTime; });
                R36PlaySound("grumble");
            });
        w.system<Laughing, const Slug, r36::Sprite>("LaughBounce").kind(flecs::PreStore)
            .each([](flecs::iter &it, size_t i, Laughing &l, const Slug &slug, r36::Sprite &s) {
                l.t += (float)it.delta_time();
                if (l.t > l.length) {
                    s.scaleX = s.scaleY = 1;
                    it.entity(i).remove<Laughing>();
                    return;
                }
                const float bounce = std::fabs(std::sin(l.t * 12));
                s.frame = kLaughing + std::min(slug.armor, 2);
                s.scaleY = 1 + 0.14f * bounce;
                s.scaleX = 1 - 0.06f * bounce;
            });
        // The snail turns the crank as the cannon aims (and bobs), and shakes, red and steaming, when angry.
        w.system<Snail, r36::Position, r36::Sprite>("SnailWorks").kind(flecs::PreStore)
            .each([](flecs::iter &it, size_t, Snail &sn, r36::Position &p, r36::Sprite &s) {
                const float dt = (float)it.delta_time();
                const float elevation = sn.cannon.get<Cannon>().elevation;
                const float turned = sn.lastElevation < 0 ? 0 : elevation - sn.lastElevation;
                sn.lastElevation = elevation;
                sn.crank += turned * kCrankTurns;
                sn.cranking = turned != 0 ? sn.cranking + dt : 0;
                sn.angry = std::max(0.0f, sn.angry - dt);
                s.frame = sn.angry > 0 ? 1 : 0;
                s.scaleY = 1 - 0.05f * std::fabs(std::sin(sn.cranking * 14));
                p.x = sn.baseX + (sn.angry > 0 ? (float)GetRandomValue(-2, 2) : 0);
            });

        // A lost piece of armor flies off the slug, spinning, and falls out of sight.
        w.system<const r36::Events<ArmorLost>>("KnockOffArmor").kind(flecs::PostUpdate)
            .each([cannons](flecs::iter &it, size_t, const r36::Events<ArmorLost> &ev) {
                for (const ArmorLost &a : ev.items) {
                    const bool helmet = a.piece == 1;
                    const float m = CannonIsRightOf(cannons, a.x) ? -1.0f : 1.0f;   // (mirrored when turned)
                    const float side = GetRandomValue(0, 1) ? 1.0f : -1.0f;
                    it.stage().entity()
                        .set(r36::Position{a.x + m * (helmet ? -11 : 4), a.y + (helmet ? -9 : 3)})
                        .set(r36::Sprite{.sheet = "slug", .frame = helmet ? kHelmetPiece : kShieldPiece, .depth = 5})
                        .set(Flying{side * (float)GetRandomValue(90, 180), -380, side * 500})
                        .set(r36::Lifetime{1.5f});
                }
            });
        // Broken pieces shatter into splinters; TNT flashes and throws dark bits.
        w.system<const r36::Events<PieceBroken>>("Shatter").kind(flecs::PostUpdate)
            .each([](flecs::iter &it, size_t, const r36::Events<PieceBroken> &ev) {
                for (const PieceBroken &b : ev.items)
                    Splinters(it.stage(), b.x, b.y, b.w, b.h, BitFrame(b.material), 6, 320);
            });
        w.system<const r36::Events<Exploded>>("Flash").kind(flecs::PostUpdate)
            .each([](flecs::iter &it, size_t, const r36::Events<Exploded> &ev) {
                for (const Exploded &e : ev.items) {
                    it.stage().entity()
                        .set(r36::Position{e.x, e.y})
                        .set(r36::Sprite{.sheet = "boom", .depth = 6, .blend = R36_BLEND_ADD})
                        .add<Boom>()
                        .set(r36::Lifetime{kBoomTime});
                    Splinters(it.stage(), e.x, e.y, 48, 48, 3, 10, 520);
                }
            });
        w.system<Boom, r36::Sprite>("GrowBooms").kind(flecs::PreStore)
            .each([](flecs::iter &it, size_t, Boom &b, r36::Sprite &s) {
                b.age += (float)it.delta_time();
                const float t = std::min(1.0f, b.age / kBoomTime);
                s.scaleX = s.scaleY = (0.4f + 0.6f * t) * 2 * kBlastRadius / 128;
                s.alpha = 1 - t;
            });
        w.system<Flying, r36::Position, r36::Sprite>("FlyPieces").kind(flecs::PreStore)
            .each([](flecs::iter &it, size_t, Flying &f, r36::Position &p, r36::Sprite &s) {
                const float dt = (float)it.delta_time();
                f.vy += kPieceGravity * dt;
                p.x += f.vx * dt;
                p.y += f.vy * dt;
                s.angle += f.spin * dt;
            });

        // Sounds (assets/sounds.ini, chosen on the sound board) and buzzes.
        w.system<const r36::Events<Fired>>("ShotSounds").kind(flecs::OnStore)
            .each([](const r36::Events<Fired> &ev) {
                if (ev.items.empty()) return;
                R36PlaySound("fire");
                R36Vibrate(0.12f);
            });
        w.system<const r36::Events<Crash>>("CrashSounds").kind(flecs::OnStore)
            .each([](const r36::Events<Crash> &ev) {
                if (!ev.items.empty()) R36PlaySound("crash");
            });
        w.system<const r36::Events<ArmorLost>>("ArmorSounds").kind(flecs::OnStore)
            .each([](const r36::Events<ArmorLost> &ev) {
                if (ev.items.empty()) return;
                R36PlaySound("armor");
                R36Vibrate(0.06f);
            });
        w.system<const r36::Events<SlugSquashed>>("SquashSounds").kind(flecs::OnStore)
            .each([](const r36::Events<SlugSquashed> &ev) {
                if (ev.items.empty()) return;
                R36PlaySound("squash");
                R36Vibrate(0.08f);
            });
        w.system<const r36::Events<PieceBroken>>("BreakSounds").kind(flecs::OnStore)
            .each([](const r36::Events<PieceBroken> &ev) {
                bool glass = false, other = false;   // (one of each a step, however many break)
                for (const PieceBroken &b : ev.items) (b.material == PieceKind::Glass ? glass : other) = true;
                if (glass) R36PlaySound("shatter");
                if (other) R36PlaySound("break");
            });
        w.system<const r36::Events<Exploded>>("BoomSounds").kind(flecs::OnStore)
            .each([](const r36::Events<Exploded> &ev) {
                if (ev.items.empty()) return;
                R36PlaySound("explode");
                R36Vibrate(0.3f);
            });
        w.system<const r36::Events<LevelWon>>("WinSound").kind(flecs::OnStore)
            .each([](const r36::Events<LevelWon> &ev) {
                if (!ev.items.empty()) R36PlaySound("win");
            });
        w.system<const r36::Events<LevelLost>>("LoseSound").kind(flecs::OnStore)
            .each([](const r36::Events<LevelLost> &ev) {
                if (!ev.items.empty()) R36PlaySound("lose");
            });
    }
};

// Pictures made in code (the pieces and slugs are in assets/, drawn by art/make_assets.sh).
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
    // Splinters: wood, glass, crate, dark (stone and TNT), 12x8 each.
    Image bits = GenImageColor(48, 8, BLANK);
    const Color colors[4] = {{214, 150, 86, 255}, {196, 232, 248, 230}, {180, 120, 60, 255}, {70, 70, 80, 255}};
    for (int i = 0; i < 4; i++) {
        ImageDrawRectangle(&bits, i * 12 + 1, 1, 10, 6, colors[i]);
        ImageDrawRectangle(&bits, i * 12 + 1, 1, 10, 2, Fade(WHITE, 0.4f));
    }
    R36AddSheet("bits", bits, 12, 8);
    UnloadImage(bits);
    // An explosion's flash: a hot centre fading out (drawn added, so it glows).
    Image boom = GenImageGradientRadial(128, 128, 0.0f, {255, 240, 160, 255}, {255, 90, 0, 0});
    R36AddSheet("boom", boom, 0, 0);
    UnloadImage(boom);
}

R36TextStyle FitStyle(R36TextStyle style, const char *text) {
    style.size = (float)R36FitText(text, (int)style.size, kTextRoom);
    return style;
}

// The controls hint and the win/lose prompt, with the console's button glyphs (on the screen, not the world).
void DrawPrompts(R36Drawing *) {
    if (hintAlpha > 0.01f) {
        const int w = R36MeasureHint(kHint, kHintSize), x = (R36_SCREEN_WIDTH - w) / 2, y = R36_SCREEN_HEIGHT - 44;
        DrawRectangleRounded({(float)x - 14, (float)y - 12, (float)w + 28, kHintSize + 24.0f}, 0.4f, 6,
                             Fade(INK, 0.55f * hintAlpha));
        R36DrawHint(kHint, (float)x, (float)y, kHintSize, Fade(WHITE, hintAlpha));
    }
    if (prompt) {
        const int w = R36MeasureHint(prompt, 24);
        R36DrawHint(prompt, (R36_SCREEN_WIDTH - w) / 2.0f, 390, 24, WHITE);
    }
}

R36Text *ScreenText(float x, float y, const char *text, R36TextStyle style, float originX) {
    R36Text *t = R36AddText(x, y, text, style);
    t->originX = originX;
    t->scrollFactorX = t->scrollFactorY = 0;   // fixed on the screen
    t->depth = 100;
    return t;
}

// The furthest level reached (saves from before levels could be chosen only have "level").
int UnlockedLevels() { return std::max((int)R36LoadNumber("unlocked", 1), levelNumber); }

void PlayCreate() {
    R36MainCamera()->background = {150, 205, 240, 255};
    world = std::make_unique<flecs::world>();
    world->import<looks>();   // (imports r36::sim, r36::box2d, r36::drawing and the rules)
    if (!StartLevel(*world, levelNumber)) {
        levelNumber = 1;
        StartLevel(*world, levelNumber);
    }
    cam = Camera{};
    cam.x = IntroX();
    const Level &level = world->get<Level>();
    ScreenText(24, 18, TextFormat("Level %d", level.number), HUD, 0);
    countText = ScreenText(R36_SCREEN_WIDTH - 24, 18, "", HUD, 1);
    const char *title = TextFormat("Level %d: %s", level.number, level.title.c_str());
    titleText = ScreenText(R36_SCREEN_WIDTH / 2.0f, 200, title, FitStyle(TITLE, title), 0.5f);
    bigText = subText = nullptr;   // made when the level is won or lost
    prompt = nullptr;
    hintAlpha = 1;
    R36TweenTo(&titleText->alpha, 0, 0.6f, R36_EASE_SINE_IN_OUT)->delay = 2.2f;
    R36TweenTo(&hintAlpha, 0, 1.0f, R36_EASE_SINE_IN_OUT)->delay = 8;
    world->query<const r36::Position, const Cannon>().each([](flecs::entity c, const r36::Position &p, const Cannon &cn) {
        const float x = p.x - cn.facing * 80.0f;   // behind the cannon, on the ground it stands on
        world->entity()
            .set(Snail{.cannon = c, .baseX = x})
            .set(r36::Position{x, p.y + 24 - 32})
            .set(r36::Sprite{.sheet = "snail", .depth = 4, .flipX = cn.facing > 0});
    });
    R36AddDrawing(50, DrawWorldExtras);
    R36Drawing *prompts = R36AddDrawing(101, DrawPrompts);
    prompts->scrollFactorX = prompts->scrollFactorY = 0;
}

extern const R36Scene TitleScene;

void PlayUpdate(float dt) {
    if (R36ButtonPressed(R36_A) && !CannonInSight()) {   // this press only brings the cannon into view
        GoHome(kQuickGlide);
        world->query<Cannon>().each([](Cannon &c) { c.waitForRelease = true; });
    }
    r36::Simulate(*world, dt);
    UpdateCamera(dt);
    const Level &level = world->get<Level>();
    R36SetText(countText, "balls: %d    slugs: %d", level.BallsLeft(), level.slugs - level.squashed);
    if (level.won && !bigText) {
        R36SaveNumber("level", menu::NextLevel(level.number, levelCount));
        R36SaveNumber("unlocked", menu::Reached(UnlockedLevels(), level.number, levelCount));
        const char *big = LevelExists(level.number + 1) ? "Level complete!" : "You beat every level!";
        bigText = ScreenText(R36_SCREEN_WIDTH / 2.0f, 250, big, FitStyle(BIG, big), 0.5f);
        subText = ScreenText(R36_SCREEN_WIDTH / 2.0f, 330,
                             level.shots == 1 ? "with 1 ball" : TextFormat("with %d balls", level.shots), HUD, 0.5f);
        prompt = "{A} next";
    } else if (level.lost && !bigText) {
        bigText = ScreenText(R36_SCREEN_WIDTH / 2.0f, 250, "Out of balls!", BIG, 0.5f);
        prompt = "{A} try again";
    }
#if defined(R36_TARGET_DESKTOP)
    if (R36ButtonDown(R36_L1) && R36ButtonPressed(R36_R1)) {   // the testing cheat: skip this level
        levelNumber = menu::NextLevel(level.number, levelCount);
        R36Log("cheat: skipping to level %d", levelNumber);
        R36RestartScene();
        return;
    }
#endif
    if (R36ButtonPressed(R36_START)) {   // the title's menu (its Continue comes back to this level)
        if (level.won) levelNumber = menu::NextLevel(level.number, levelCount);
        R36StartScene(&TitleScene, nullptr);
    } else if (level.won && R36ButtonPressed(R36_A)) {
        levelNumber = menu::NextLevel(level.number, levelCount);
        R36RestartScene();
    } else if (R36ButtonPressed(R36_B) || (level.lost && R36ButtonPressed(R36_A))) {
        R36RestartScene();
    }
}

const R36Scene PlayScene = {"play", PlayCreate, PlayUpdate};

// --- The title screen: level 1's buildings, with the menu over the middle.
constexpr float kMenuTop = 264, kMenuGap = 64, kMenuWidth = 536;     // the menu's first line, line spacing, panel
constexpr float kGridTop = 330, kGridStepX = 128, kGridStepY = 112;  // the grid of levels: its first row's middle

struct Title {
    std::vector<menu::Item> items;
    std::vector<R36Text *> lines;     // one per item
    std::vector<R36Text *> numbers;   // the grid's levels
    R36Text *gridInfo = nullptr;
    int selected = 0;
    int level = 1;                    // the level picked in the grid
    bool confirming = false;          // Reset progress was chosen: A resets, B keeps
    bool choosing = false;            // the grid of levels is showing
} title;

const char *ItemLabel(menu::Item item) {
    switch (item) {
        case menu::Item::Continue: return TextFormat("Continue: level %d", levelNumber);
        case menu::Item::NewGame: return UnlockedLevels() > 1 ? "New game" : "Start";
        case menu::Item::ChooseLevel: return "Choose a level";
        case menu::Item::ResetProgress: return title.confirming ? "Lock levels again?" : "Reset progress";
        case menu::Item::Exit: return "Exit";
    }
    return "";
}

void PlayLevel(int number) {
    R36SaveNumber("unlocked", UnlockedLevels());   // (before going back to an earlier level)
    levelNumber = number;
    R36SaveNumber("level", number);
    R36StartScene(&PlayScene, nullptr);
}

Vector2 GridCell(int level) {
    const int i = level - 1;
    return {R36_SCREEN_WIDTH / 2.0f + ((float)(i % menu::kGridColumns) - (menu::kGridColumns - 1) / 2.0f) * kGridStepX,
            kGridTop + (float)(i / menu::kGridColumns) * kGridStepY};
}
int GridRows() { return (levelCount + menu::kGridColumns - 1) / menu::kGridColumns; }

void ShowTitlePage() {
    const int unlocked = UnlockedLevels();
    for (int i = 0; i < (int)title.lines.size(); i++) {
        title.lines[i]->visible = !title.choosing;
        title.lines[i]->tint = i != title.selected ? WHITE : title.confirming ? Color{255, 120, 90, 255} : GOLD;
        R36SetText(title.lines[i], "%s", ItemLabel(title.items[i]));
    }
    for (int l = 1; l <= (int)title.numbers.size(); l++) {
        R36Text *t = title.numbers[l - 1];
        t->visible = title.choosing;
        t->tint = l == title.level ? GOLD : WHITE;
        t->alpha = menu::Unlocked(l, unlocked) ? 1 : 0.35f;
    }
    title.gridInfo->visible = title.choosing;
    R36SetText(title.gridInfo, menu::Unlocked(title.level, unlocked) ? "Level %d" : "Level %d: not reached yet", title.level);
}

void DrawTitleMenu(R36Drawing *) {
    const Color panel = Fade(INK, 0.7f);
    const char *keys;
    float keysY;
    if (title.choosing) {
        const float w = menu::kGridColumns * kGridStepX + 48, h = (float)GridRows() * kGridStepY + 128;
        DrawRectangleRounded({(R36_SCREEN_WIDTH - w) / 2, kGridTop - 72, w, h}, 0.08f, 8, panel);
        const int unlocked = UnlockedLevels();
        for (int l = 1; l <= levelCount; l++) {
            const Vector2 c = GridCell(l);
            const Rectangle cell = {c.x - 48, c.y - 40, 96, 80};
            const bool open = menu::Unlocked(l, unlocked);
            DrawRectangleRounded(cell, 0.25f, 6, l == title.level ? Fade(GOLD, 0.35f) : Fade(WHITE, open ? 0.18f : 0.06f));
        }
        keys = menu::Unlocked(title.level, unlocked) ? "{DPAD} choose   {A} play   {B} back" : "{DPAD} choose   {B} back";
        keysY = kGridTop + (float)GridRows() * kGridStepY + 16;
    } else {
        const float h = (float)title.items.size() * kMenuGap + 72;
        DrawRectangleRounded({(R36_SCREEN_WIDTH - kMenuWidth) / 2, kMenuTop - 32, kMenuWidth, h}, 0.12f, 8, panel);
        DrawRectangleRounded({(R36_SCREEN_WIDTH - kMenuWidth) / 2 + 16, kMenuTop + (float)title.selected * kMenuGap - 16,
                              kMenuWidth - 32, 56}, 0.4f, 8, Fade(GOLD, 0.25f));
        const bool canQuit = R36GetPlatform() != R36_PLATFORM_WEB;
        keys = title.confirming ? "{A} yes, lock them   {B} no" : canQuit ? "{DPAD} choose  {A} select  {B} exit" : "{DPAD} choose   {A} select";
        keysY = kMenuTop - 32 + h - 36;
    }
    R36DrawHint(keys, (float)(R36_SCREEN_WIDTH - R36MeasureHint(keys, kHintSize)) / 2, keysY, kHintSize, WHITE);
}

void TitleCreate() {
    R36MainCamera()->background = {150, 205, 240, 255};
    world = std::make_unique<flecs::world>();
    world->import<looks>();
    StartLevel(*world, 1);   // (it stands still: nothing simulates it, so the buttons only move the menu)
    r36::Step(*world);
    cam = Camera{};
    R36MainCamera()->x = IntroX();
    R36MainCamera()->y = 0;
    title = Title{};
    title.items = menu::Items(levelNumber, UnlockedLevels(), R36GetPlatform() != R36_PLATFORM_WEB);
    title.level = levelNumber;
    const R36TextStyle logo = {.size = 64, .color = GOLD, .outline = INK, .outlineWidth = 6};
    const char *name = "Snails Vs Slugs";
    ScreenText(R36_SCREEN_WIDTH / 2.0f, 104, name, FitStyle(logo, name), 0.5f);
    for (int i = 0; i < (int)title.items.size(); i++)
        title.lines.push_back(ScreenText(R36_SCREEN_WIDTH / 2.0f, kMenuTop + (float)i * kMenuGap, ItemLabel(title.items[i]), HUD, 0.5f));
    for (int l = 1; l <= levelCount; l++) {
        const Vector2 c = GridCell(l);
        title.numbers.push_back(ScreenText(c.x, c.y - 12, TextFormat("%d", l), HUD, 0.5f));
    }
    title.gridInfo = ScreenText(R36_SCREEN_WIDTH / 2.0f, kGridTop + (float)GridRows() * kGridStepY - 40, "", HUD, 0.5f);
    ShowTitlePage();
    R36Drawing *panel = R36AddDrawing(99, DrawTitleMenu);   // under the texts
    panel->scrollFactorX = panel->scrollFactorY = 0;
}

void TitleUpdate(float) {
    const bool a = R36ButtonPressed(R36_A) || R36ButtonPressed(R36_START), b = R36ButtonPressed(R36_B);
    const int dx = R36ButtonPressed(R36_RIGHT) - R36ButtonPressed(R36_LEFT);
    const int dy = R36ButtonPressed(R36_DOWN) - R36ButtonPressed(R36_UP);
    if (dx || dy) R36PlaySfx(R36_SFX_BLIP);
    if (title.confirming) {
        if (R36ButtonPressed(R36_A)) {   // back to a fresh game: only level 1 open
            levelNumber = 1;
            R36SaveNumber("level", 1);
            R36SaveNumber("unlocked", 1);
            R36RestartScene();
            return;
        }
        if (b || dy) title.confirming = false;
    } else if (title.choosing) {
        title.level = menu::GridMove(title.level, dx, dy, levelCount);
        if (b) title.choosing = false;
        else if (a && menu::Unlocked(title.level, UnlockedLevels())) {
            PlayLevel(title.level);
            return;
        }
    } else {
        title.selected = menu::Step(title.selected, (int)title.items.size(), dy);
        if (a) {
            switch (title.items[title.selected]) {
                case menu::Item::Continue: PlayLevel(levelNumber); return;
                case menu::Item::NewGame: PlayLevel(1); return;
                case menu::Item::ChooseLevel: title.choosing = true; break;
                case menu::Item::ResetProgress: title.confirming = true; break;
                case menu::Item::Exit: R36Quit(); return;
            }
        } else if (b && R36GetPlatform() != R36_PLATFORM_WEB) {   // out of the game (on the console: the launcher)
            R36Quit();
            return;
        }
    }
    ShowTitlePage();
}

const R36Scene TitleScene = {"title", TitleCreate, TitleUpdate};

void Init() {
    R36LoadSheet("crate", "assets/crate.png", 0, 0);
    R36LoadSheet("wood", "assets/wood.png", 0, 0);
    R36LoadSheet("woodV", "assets/woodV.png", 0, 0);
    R36LoadSheet("stone", "assets/stone.png", 0, 0);
    R36LoadSheet("glass", "assets/glass.png", 0, 0);
    R36LoadSheet("tnt", "assets/tnt.png", 0, 0);
    R36LoadSheet("slug", "assets/slug.png", 64, 64);
    R36LoadSheet("snail", "assets/snail.png", 96, 72);
    MakePictures();
    levelNumber = R36LoadNumber("level", 1);
    if (!LevelExists(levelNumber)) levelNumber = 1;
    while (LevelExists(levelCount + 1)) levelCount++;
    R36StartScene(&TitleScene, nullptr);
}

}  // namespace

int main() {
    R36Run({.title = "Snails Vs Slugs", .init = Init});
    return 0;
}
