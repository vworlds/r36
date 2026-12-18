// r36_ecs.hpp: games as Flecs worlds, following the Flecs guide (docs/flecs). r36::sim runs without a window
// (tests); r36::drawing bridges Sprite/Label/CameraTarget to 2D-layer objects with the guide's resource
// pattern: spec component -> OnStore system creates a handle -> the handle's on_remove hook destroys it.
#include "r36_ecs.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "r36_internal.h"

namespace r36 {
namespace {

// ------------------------------------------------------------------------------------------- 2D-layer handles
// A handle remembers the 2D layer's generation: a scene start (R36StartScene) removes every object, and then
// the handle's object must not be touched again.

struct SpriteHandle {
    R36Sprite *object = nullptr;
    long generation = 0;
    const char *sheet = nullptr;     // the sheet it shows (to notice a change)
    const char *anim = nullptr;      // the animation asked for last (to notice a change)
};
struct TextHandle {
    R36Text *object = nullptr;
    long generation = 0;
};

bool Live(long generation) { return generation == R36InternalWorldGeneration(); }

// Objects made this frame. CreateSprites/CreateLabels make the object at once but set its handle with a command;
// if the entity was destroyed by a command queued earlier in the frame, that set is dropped and nothing would ever
// destroy the object. Next frame (everything merged) an object whose entity does not hold it is destroyed.
struct NewObject {
    const ecs_world_t *world;
    flecs::entity_t entity;
    void *object;
    long generation;
    bool text;
};
std::vector<NewObject> newObjects;

flecs::world_t *drawWorld;           // the world that draws (r36 ecs asks it)
R36Sprite *following;                // the sprite the camera follows (CameraTarget)

// ------------------------------------------------------------------------------------------------- physics

struct Box {
    float x, y, w, h;   // top-left and size
};

Box BodyBox(const Position &p, const Body &b, const Sprite *sprite) {
    float w = b.w, h = b.h;
    if ((w <= 0 || h <= 0) && sprite && sprite->sheet) {
        float fw = 0, fh = 0;
        if (R36SheetFrameSize(sprite->sheet, &fw, &fh)) {
            if (w <= 0) w = fw * std::fabs(sprite->scaleX);
            if (h <= 0) h = fh * std::fabs(sprite->scaleY);
        }
    }
    w = std::max(w, 1.0f);
    h = std::max(h, 1.0f);
    return {p.x + b.offsetX - w / 2, p.y + b.offsetY - h / 2, w, h};
}

float Approach(float v, float target, float amount) {
    return v < target ? std::min(v + amount, target) : std::max(v - amount, target);
}

void Block(Sides &s, Side side) {
    if (side == Side::Top) s.top = true;
    if (side == Side::Bottom) s.bottom = true;
    if (side == Side::Left) s.left = true;
    if (side == Side::Right) s.right = true;
}

// Pushes the box out of solid tiles along one axis after it moved `delta` along it. Returns the side stopped.
Side CollideTiles(Position &p, Body &b, Box box, R36TileLayer *layer, bool xAxis, float delta) {
    if (delta == 0 || !layer) return Side::None;
    const R36Tilemap *m = layer->map;
    float tw = (float)m->tileWidth, th = (float)m->tileHeight, lx = layer->x, ly = layer->y;
    int c0 = std::max(0, (int)std::floor((box.x - lx) / tw));
    int c1 = std::min(m->width - 1, (int)std::floor((box.x + box.w - 0.001f - lx) / tw));
    int r0 = std::max(0, (int)std::floor((box.y - ly) / th));
    int r1 = std::min(m->height - 1, (int)std::floor((box.y + box.h - 0.001f - ly) / th));
    float push = 0;
    bool hit = false;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) {
            if (!R36TileSolid(layer, c, r)) continue;
            float tx = lx + c * tw, ty = ly + r * th, q;
            if (xAxis) q = delta > 0 ? (box.x + box.w) - tx : -((tx + tw) - box.x);
            else q = delta > 0 ? (box.y + box.h) - ty : -((ty + th) - box.y);
            if (!hit || std::fabs(q) > std::fabs(push)) push = q;
            hit = true;
        }
    if (!hit) return Side::None;
    if (xAxis) {
        p.x -= push;
        b.vx = -b.vx * b.bounce;
        return delta > 0 ? Side::Right : Side::Left;
    }
    p.y -= push;
    b.vy = -b.vy * b.bounce;
    return delta > 0 ? Side::Bottom : Side::Top;
}

// Whether the box touches any non-empty tile of the layer.
bool OverlapsAnyTile(Box box, const R36TileLayer *layer) {
    const R36Tilemap *m = layer->map;
    float tw = (float)m->tileWidth, th = (float)m->tileHeight;
    int c0 = std::max(0, (int)std::floor((box.x - layer->x) / tw));
    int c1 = std::min(m->width - 1, (int)std::floor((box.x + box.w - 0.001f - layer->x) / tw));
    int r0 = std::max(0, (int)std::floor((box.y - layer->y) / th));
    int r1 = std::min(m->height - 1, (int)std::floor((box.y + box.h - 0.001f - layer->y) / th));
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++)
            if (R36GetTile(layer, c, r) != 0) return true;
    return false;
}

struct Mover {
    flecs::entity e;
    Position *p;
    Body *b;
    const Sprite *sprite;
    Box box;
};

struct Layer {
    flecs::entity e;
    R36TileLayer *layer;
};

// One physics step: move the bodies, stop them at tiles and the world bounds, push solid bodies apart, and
// record every contact. (Entity handles here come from world queries: world handles, stored in Contacts.)
void Physics(float h, const Gravity *g, const WorldBounds *wb, Contacts &out,
             const flecs::query<const TileLayer, const TileCollider> &colliders,
             const flecs::query<const TileLayer> &scenery,
             const flecs::query<Position, Body, const Sprite *> &bodies) {
    static std::vector<Layer> layers;   // scratch, kept between steps (clear() keeps the capacity)
    layers.clear();
    colliders.each([&](flecs::entity e, const TileLayer &tl, const TileCollider &tc) {
        if (!tl.layer || !Live(tl.generation_)) return;
        R36SetTileCollision(tl.layer, tc.all);
        layers.push_back({e, tl.layer});
    });
    static std::vector<Layer> touchable;   // tile layers without TileCollider: bodies overlapping a tile are reported
    touchable.clear();
    scenery.each([&](flecs::entity e, const TileLayer &tl) {
        if (tl.layer && Live(tl.generation_)) touchable.push_back({e, tl.layer});
    });
    static std::vector<Mover> movers;
    movers.clear();
    bodies.each([&](flecs::entity e, Position &p, Body &b, const Sprite *sprite) {
        if (!b.enabled) return;
        b.onFloor = false;
        b.blocked = b.touching = Sides{};
        bool still = b.immovable && b.vx == 0 && b.vy == 0 && b.ax == 0 && b.ay == 0;
        if (!still) {
            bool pulled = g && b.gravity && !b.immovable;
            b.vx += (b.ax + (pulled ? g->x : 0)) * h;
            b.vy += (b.ay + (pulled ? g->y : 0)) * h;
            if (b.ax == 0 && b.dragX > 0) b.vx = Approach(b.vx, 0, b.dragX * h);
            if (b.ay == 0 && b.dragY > 0) b.vy = Approach(b.vy, 0, b.dragY * h);
            if (b.maxVx > 0) b.vx = std::clamp(b.vx, -b.maxVx, b.maxVx);
            if (b.maxVy > 0) b.vy = std::clamp(b.vy, -b.maxVy, b.maxVy);
            for (int axis = 0; axis < 2; axis++) {
                float d = (axis == 0 ? b.vx : b.vy) * h;
                (axis == 0 ? p.x : p.y) += d;
                if (!b.tiles) continue;
                for (const Layer &l : layers) {
                    Side side = CollideTiles(p, b, BodyBox(p, b, sprite), l.layer, axis == 0, d);
                    if (side == Side::None) continue;
                    Block(b.blocked, side);
                    if (side == Side::Bottom) b.onFloor = true;
                    out.items.push_back({e, l.e, side});
                }
            }
            if (b.worldBounds && wb && wb->w > 0) {
                Box x = BodyBox(p, b, sprite);
                if (x.x < wb->x) { p.x += wb->x - x.x; b.blocked.left = true; b.vx = -b.vx * b.bounce; }
                if (x.x + x.w > wb->x + wb->w) { p.x -= x.x + x.w - wb->x - wb->w; b.blocked.right = true; b.vx = -b.vx * b.bounce; }
                if (x.y < wb->y) { p.y += wb->y - x.y; b.blocked.top = true; b.vy = -b.vy * b.bounce; }
                if (x.y + x.h > wb->y + wb->h) {
                    p.y -= x.y + x.h - wb->y - wb->h;
                    b.blocked.bottom = true;
                    b.vy = -b.vy * b.bounce;
                    b.onFloor = true;
                }
            }
        }
        if (b.tiles)
            for (const Layer &l : touchable)
                if (OverlapsAnyTile(BodyBox(p, b, sprite), l.layer)) out.items.push_back({e, l.e, Side::None});
        movers.push_back({e, &p, &b, sprite, {}});
    });
    // bodies against bodies: sweep along x
    for (Mover &m : movers) m.box = BodyBox(*m.p, *m.b, m.sprite);
    std::sort(movers.begin(), movers.end(), [](const Mover &a, const Mover &b) {
        return a.box.x != b.box.x ? a.box.x < b.box.x : a.e.id() < b.e.id();
    });
    for (size_t i = 0; i < movers.size(); i++) {
        Mover &a = movers[i];
        for (size_t j = i + 1; j < movers.size(); j++) {
            Mover &b = movers[j];
            if (b.box.x >= a.box.x + a.box.w) break;
            Box ra = a.box, rb = b.box;
            float ox = std::min(ra.x + ra.w, rb.x + rb.w) - std::max(ra.x, rb.x);
            float oy = std::min(ra.y + ra.h, rb.y + rb.h) - std::max(ra.y, rb.y);
            if (ox <= 0 || oy <= 0) continue;
            bool horizontal = ox < oy;
            Side sa, sb;
            if (horizontal) {
                bool aLeft = ra.x + ra.w / 2 < rb.x + rb.w / 2;
                sa = aLeft ? Side::Right : Side::Left;
                sb = aLeft ? Side::Left : Side::Right;
            } else {
                bool aAbove = ra.y + ra.h / 2 < rb.y + rb.h / 2;
                sa = aAbove ? Side::Bottom : Side::Top;
                sb = aAbove ? Side::Top : Side::Bottom;
            }
            out.items.push_back({a.e, b.e, sa});
            Body &ba = *a.b, &bb = *b.b;
            bool ia = ba.immovable, ib = bb.immovable;
            if (ba.sensor || bb.sensor || (ia && ib)) continue;
            float shareA = ia ? 0 : ib ? 1 : 0.5f, shareB = 1 - shareA;
            float dir = (sa == Side::Right || sa == Side::Bottom) ? -1 : 1;   // a moves away from b
            if (horizontal) {
                a.p->x += dir * ox * shareA;
                b.p->x -= dir * ox * shareB;
                float va = ba.vx, vb = bb.vx;
                if (!ia) ba.vx = ib ? vb - va * ba.bounce : (va + vb) / 2;
                if (!ib) bb.vx = ia ? va - vb * bb.bounce : (va + vb) / 2;
            } else {
                a.p->y += dir * oy * shareA;
                b.p->y -= dir * oy * shareB;
                float va = ba.vy, vb = bb.vy;
                if (!ia) ba.vy = ib ? vb - va * ba.bounce : (va + vb) / 2;
                if (!ib) bb.vy = ia ? va - vb * bb.bounce : (va + vb) / 2;
            }
            Block(ba.touching, sa);
            Block(bb.touching, sb);
            if (sa == Side::Bottom) ba.onFloor = true;
            if (sb == Side::Bottom) bb.onFloor = true;
            a.box = BodyBox(*a.p, ba, a.sprite);
            b.box = BodyBox(*b.p, bb, b.sprite);
        }
    }
}

// ------------------------------------------------------------------------------------------------ r36 ecs

// `r36 ecs "<query>"` (or "entity <name>"): the answer as JSON, malloc'd. Runs between frames, outside systems.
char *Answer(const char *request) {
    if (!drawWorld) return nullptr;
    flecs::world world(drawWorld);
    while (*request == ' ') request++;
    char *json = nullptr;
    if (strncmp(request, "entity ", 7) == 0) {
        flecs::entity e = world.lookup(request + 7);
        if (!e) return strdup("{\"error\": \"no entity with that name (use its path, e.g. game.Level)\"}");
        ecs_entity_to_json_desc_t desc = ECS_ENTITY_TO_JSON_INIT;
        desc.serialize_inherited = true;
        json = ecs_entity_to_json(world, e, &desc);
    } else {
        ecs_query_desc_t qd = {};
        qd.expr = request;
        ecs_query_t *q = ecs_query_init(world, &qd);
        if (!q) return strdup("{\"error\": \"the query does not parse (the game's log says why)\"}");
        ecs_iter_t it = ecs_query_iter(world, q);
        ecs_iter_to_json_desc_t desc = ECS_ITER_TO_JSON_INIT;
        desc.serialize_entity_ids = true;
        json = ecs_iter_to_json(&it, &desc);
        ecs_query_fini(q);
    }
    char *out = json ? strdup(json) : nullptr;
    ecs_os_free(json);
    return out;
}

// ------------------------------------------------------------------------------------------------- spawning

flecs::entity FindComponent(flecs::world &world, const std::string &name) {
    flecs::entity c = world.lookup(name.c_str());
    if (c && c.has<flecs::Component>()) return c;
    flecs::entity found;
    world.each([&](flecs::entity e, const flecs::Component &) {
        if (!found && name == e.name().c_str()) found = e;
    });
    return found;
}

// Sets "Component.field" properties of a map object on the entity (through reflection).
void ApplyProps(flecs::world &world, flecs::entity e, const R36MapObject &o) {
    for (int i = 0;; i++) {
        const char *key = R36PropName(o.props, i);
        if (!key) break;
        const char *dot = strchr(key, '.');
        if (!dot) continue;
        std::string comp(key, dot - key);
        flecs::entity c = FindComponent(world, comp);
        if (!c) {
            R36Log("ecs: map object '%s': no component '%s' (property %s)", o.name, comp.c_str(), key);
            continue;
        }
        void *ptr = ecs_ensure_id(world, e, c, ecs_get_type_info(world, c)->size);
        flecs::cursor cur = world.cursor(c, ptr);
        if (cur.push() != 0 || cur.member(dot + 1) != 0) {
            R36Log("ecs: map object '%s': %s has no reflected field '%s'", o.name, comp.c_str(), dot + 1);
            continue;
        }
        const char *type = R36PropType(o.props, key);
        if (!type) continue;
        if (!strcmp(type, "bool")) cur.set_bool(R36PropBool(o.props, key, false));
        else if (!strcmp(type, "int") || !strcmp(type, "object")) cur.set_int(R36PropInt(o.props, key, 0));
        else if (!strcmp(type, "float")) cur.set_float(R36PropFloat(o.props, key, 0));
        else cur.set_string(R36PropString(o.props, key, ""));
        e.modified(c);
    }
}

}  // namespace

// ------------------------------------------------------------------------------------------------ r36::sim

sim::sim(flecs::world &world) {
    world.module<sim>();

    // Components, with reflection (r36 ecs, Tiled properties). The drawing specs are registered here too, so
    // the physics can read a Sprite's size in tests that never import r36::drawing.
    world.component<Side>();
    world.component<Sides>()
        .member(&Sides::top, "top").member(&Sides::bottom, "bottom")
        .member(&Sides::left, "left").member(&Sides::right, "right");
    world.component<Position>().member(&Position::x, "x").member(&Position::y, "y");
    world.component<Body>()
        .member(&Body::w, "w").member(&Body::h, "h")
        .member(&Body::offsetX, "offsetX").member(&Body::offsetY, "offsetY")
        .member(&Body::vx, "vx").member(&Body::vy, "vy")
        .member(&Body::ax, "ax").member(&Body::ay, "ay")
        .member(&Body::dragX, "dragX").member(&Body::dragY, "dragY")
        .member(&Body::maxVx, "maxVx").member(&Body::maxVy, "maxVy")
        .member(&Body::bounce, "bounce")
        .member(&Body::gravity, "gravity").member(&Body::immovable, "immovable")
        .member(&Body::sensor, "sensor").member(&Body::tiles, "tiles")
        .member(&Body::worldBounds, "worldBounds").member(&Body::enabled, "enabled")
        .member(&Body::onFloor, "onFloor").member(&Body::blocked, "blocked").member(&Body::touching, "touching");
    world.component<Gravity>().add(flecs::Singleton);
    world.component<Gravity>().member(&Gravity::x, "x").member(&Gravity::y, "y");
    world.component<WorldBounds>().add(flecs::Singleton);
    world.component<WorldBounds>()
        .member(&WorldBounds::x, "x").member(&WorldBounds::y, "y")
        .member(&WorldBounds::w, "w").member(&WorldBounds::h, "h");
    world.component<TileLayer>()
        .on_remove([](TileLayer &t) {   // the entity owns its 2D-layer tile layer
            if (t.layer && Live(t.generation_)) R36Destroy(t.layer);
            t.layer = nullptr;
        })
        .member(&TileLayer::depth, "depth").member(&TileLayer::visible, "visible");
    world.component<TileCollider>().member(&TileCollider::all, "all");
    world.component<Contacts>().add(flecs::Singleton);
    world.component<Lifetime>().member(&Lifetime::seconds, "seconds");
    world.component<ObjectSize>().member(&ObjectSize::w, "w").member(&ObjectSize::h, "h")
        .member(&ObjectSize::angle, "angle");
    world.component<Pad>().add(flecs::Singleton);
    world.component<Pad>().member(&Pad::stickX, "stickX").member(&Pad::stickY, "stickY");
    world.component<Clock>().add(flecs::Singleton);
    world.component<Clock>().member(&Clock::time, "time").member(&Clock::steps, "steps");
    world.component<Sprite>()
        .member(&Sprite::frame, "frame").member(&Sprite::depth, "depth")
        .member(&Sprite::offsetX, "offsetX").member(&Sprite::offsetY, "offsetY")
        .member(&Sprite::flipX, "flipX").member(&Sprite::flipY, "flipY")
        .member(&Sprite::angle, "angle").member(&Sprite::scaleX, "scaleX").member(&Sprite::scaleY, "scaleY")
        .member(&Sprite::alpha, "alpha").member(&Sprite::visible, "visible")
        .member(&Sprite::scrollFactor, "scrollFactor");
    world.component<Label>()
        .member(&Label::depth, "depth").member(&Label::centerX, "centerX")
        .member(&Label::scrollFactor, "scrollFactor").member(&Label::alpha, "alpha")
        .member(&Label::visible, "visible");
    world.component<CameraTarget>()
        .member(&CameraTarget::lerpX, "lerpX").member(&CameraTarget::lerpY, "lerpY")
        .member(&CameraTarget::offsetX, "offsetX").member(&CameraTarget::offsetY, "offsetY");
    world.set(Pad{});
    world.set(Clock{});
    world.set(Contacts{});

    auto colliders = world.query_builder<const TileLayer, const TileCollider>().cached().build();
    auto scenery = world.query_builder<const TileLayer>().without<TileCollider>().cached().build();
    auto bodies = world.query_builder<Position, Body, const Sprite *>().cached().build();

    world.system<Clock>("Clock").kind(flecs::OnLoad).each([](flecs::iter &it, size_t, Clock &c) {
        c.time += it.delta_time();
        c.steps++;
    });
    world.system<Contacts>("ClearContacts").kind(flecs::PostLoad).each([](Contacts &c) { c.items.clear(); });
    world.system<Contacts>("Physics").kind(flecs::OnValidate)
        .each([colliders, scenery, bodies](flecs::iter &it, size_t, Contacts &contacts) {
            flecs::world w = it.world();
            Physics((float)it.delta_time(), w.try_get<Gravity>(), w.try_get<WorldBounds>(), contacts, colliders, scenery, bodies);
        });
    world.system<Lifetime>("Lifetimes").kind(flecs::PostUpdate).each([](flecs::iter &it, size_t i, Lifetime &l) {
        l.seconds -= (float)it.delta_time();
        if (l.seconds <= 0) it.entity(i).destruct();
    });
    world.system<Pad>("ForgetPresses").kind(flecs::PostFrame).each([](Pad &pad) {
        std::fill(std::begin(pad.pressed), std::end(pad.pressed), false);
    });
}

void Step(flecs::world &world, int steps) {
    for (int i = 0; i < steps; i++) world.progress(kStep);
}

void Simulate(flecs::world &world, float dt) {
    Pad &pad = world.get_mut<Pad>();
    for (int b = 0; b < R36_BUTTON_COUNT; b++) {
        pad.down[b] = R36ButtonDown((R36Button)b);
        if (R36ButtonPressed((R36Button)b)) pad.pressed[b] = true;   // kept until a step has seen it
    }
    Vector2 stick = R36Stick(0);
    pad.stickX = stick.x;
    pad.stickY = stick.y;
    Clock &c = world.get_mut<Clock>();
    c.pending += dt;
    int n = (int)(c.pending / kStep);
    c.pending -= n * (double)kStep;
    if (n > 15) n = 15;   // after a long stall, catch up only a little
    Step(world, n);
}

flecs::entity SpawnTileLayer(flecs::world &world, R36Tilemap *map, const char *name, bool collide, bool show) {
    R36TileLayer *layer = R36AddTileLayer(map, name);
    if (!layer) return flecs::entity();
    layer->visible = show && layer->visible;
    flecs::entity e = world.lookup(name) ? world.entity() : world.entity(name);
    e.set(TileLayer{layer, 0, layer->visible, R36InternalWorldGeneration()});
    if (collide) e.set(TileCollider{});
    return e;
}

int SpawnMapObjects(flecs::world &world, R36Tilemap *map, const char *objectLayer) {
    static R36MapObject objs[1024];
    int n = R36MapObjects(map, objectLayer, objs, 1024), made = 0;
    if (n >= 1024) R36Log("ecs: SpawnMapObjects: reads at most 1024 objects from '%s', the rest are dropped", objectLayer);
    for (int i = 0; i < n; i++) {
        const R36MapObject &o = objs[i];
        if (!o.className[0]) continue;
        flecs::entity prefab = world.lookup(o.className);
        if (!prefab || !prefab.has(flecs::Prefab)) {
            R36Log("ecs: map object '%s': no prefab named '%s'", o.name, o.className);
            continue;
        }
        flecs::entity e = world.entity().is_a(prefab);
        if (o.name[0] && !world.lookup(o.name)) e.set_name(o.name);
        e.set(Position{o.x + o.width / 2, o.y + o.height / 2});
        if (o.width > 0 && o.height > 0) e.set(ObjectSize{o.width, o.height, o.rotation});
        if (o.rotation != 0) {
            if (const Sprite *s = e.try_get<Sprite>()) {   // drawn turned, like in Tiled
                Sprite turned = *s;
                turned.angle = o.rotation;
                e.set(turned);
            }
        }
        if (const Body *b = e.try_get<Body>(); b && b->w == 0 && b->h == 0 && o.width > 0 && o.height > 0) {
            Body sized = *b;
            sized.w = o.width;
            sized.h = o.height;
            e.set(sized);
        }
        ApplyProps(world, e, o);
        made++;
    }
    return made;
}

// -------------------------------------------------------------------------------------------- r36::drawing

drawing::drawing(flecs::world &world) {
    world.module<drawing>();
    world.import<sim>();
    drawWorld = world.c_ptr();
    R36InternalSetQueryHook(Answer);
    ecs_atfini(world, [](ecs_world_t *w, void *) {   // after every entity is gone
        std::erase_if(newObjects, [w](const NewObject &n) { return n.world == w; });
        if (drawWorld == w) {
            drawWorld = nullptr;
            following = nullptr;
        }
    }, nullptr);

    world.component<SpriteHandle>().on_remove([](SpriteHandle &h) {
        if (h.object && Live(h.generation)) {
            if (following == h.object) R36CameraFollow(nullptr, 0);
            R36Destroy(h.object);
        }
        if (following == h.object) following = nullptr;
        h.object = nullptr;
    });
    world.component<TextHandle>().on_remove([](TextHandle &h) {
        if (h.object && Live(h.generation)) R36Destroy(h.object);
        h.object = nullptr;
    });
    // A spec removed: its handle goes too (guide: bridging an external resource).
    world.observer<Sprite>("DropSprite").event(flecs::OnRemove).each([](flecs::entity e, Sprite &) {
        e.remove<SpriteHandle>();
    });
    world.observer<Label>("DropLabel").event(flecs::OnRemove).each([](flecs::entity e, Label &) {
        e.remove<TextHandle>();
    });

    // First thing each frame: last frame's new objects whose entity never got them (destroyed meanwhile) go.
    world.system("DropOrphanObjects").kind(flecs::OnLoad).run([](flecs::iter &it) {
        const flecs::world w = it.world().get_world();
        std::vector<NewObject> others;   // another world's (tests can have several)
        for (const NewObject &n : newObjects) {
            if (n.world != w.c_ptr()) { others.push_back(n); continue; }
            if (!Live(n.generation)) continue;   // a scene start removed it already
            bool held = false;
            if (w.is_alive(n.entity)) {
                const flecs::entity e(w, n.entity);
                if (n.text) held = e.has<TextHandle>() && e.get<TextHandle>().object == n.object;
                else held = e.has<SpriteHandle>() && e.get<SpriteHandle>().object == n.object;
            }
            if (!held) R36Destroy(n.object);
        }
        newObjects.swap(others);
    });

    // OnStore: new specs get their objects (.write: merged before the syncs below see them), then every object
    // takes its entity's state.
    world.system<const Position, const Sprite>("CreateSprites").kind(flecs::OnStore)
        .without<SpriteHandle>().write<SpriteHandle>()
        .each([](flecs::entity e, const Position &p, const Sprite &s) {
            R36Sprite *o = R36AddSprite(p.x, p.y, s.sheet);
            newObjects.push_back({e.world().get_world().c_ptr(), e.id(), o, R36InternalWorldGeneration(), false});
            e.set(SpriteHandle{o, R36InternalWorldGeneration(), s.sheet});
        });
    world.system<const Position, const Label>("CreateLabels").kind(flecs::OnStore)
        .without<TextHandle>().write<TextHandle>()
        .each([](flecs::entity e, const Position &p, const Label &l) {
            R36Text *o = R36AddText(p.x, p.y, l.text.c_str(), l.style);
            newObjects.push_back({e.world().get_world().c_ptr(), e.id(), o, R36InternalWorldGeneration(), true});
            e.set(TextHandle{o, R36InternalWorldGeneration()});
        });
    world.system<const Position, const Sprite, SpriteHandle>("SyncSprites").kind(flecs::OnStore)
        .each([](const Position &p, const Sprite &s, SpriteHandle &h) {
            if (!h.object || !Live(h.generation)) return;
            R36Sprite *o = h.object;
            if (s.sheet && s.sheet != h.sheet && (!h.sheet || strcmp(s.sheet, h.sheet) != 0)) R36SetSheet(o, s.sheet);
            h.sheet = s.sheet;
            o->x = p.x + s.offsetX;
            o->y = p.y + s.offsetY;
            // Only a change of key starts an animation: R36Play every frame would start a finished one-shot
            // animation again (it must stay on its last frame), and log an unknown key 60 times a second.
            if (s.anim) {
                if (s.anim != h.anim && (!h.anim || strcmp(s.anim, h.anim) != 0)) R36Play(o, s.anim);
            } else {
                if (o->anim) R36StopAnim(o);
                o->frame = s.frame;
            }
            h.anim = s.anim;
            o->angle = s.angle;
            o->scaleX = s.scaleX;
            o->scaleY = s.scaleY;
            o->alpha = s.alpha;
            o->tint = s.tint;
            o->visible = s.visible;
            o->flipX = s.flipX;
            o->flipY = s.flipY;
            o->depth = s.depth;
            o->scrollFactorX = o->scrollFactorY = s.scrollFactor;
            o->blend = s.blend;
        });
    world.system<const Position, const Label, const TextHandle>("SyncLabels").kind(flecs::OnStore)
        .each([](const Position &p, const Label &l, const TextHandle &h) {
            if (!h.object || !Live(h.generation)) return;
            R36Text *t = h.object;
            R36SetText(t, "%s", l.text.c_str());
            t->x = p.x;
            t->y = p.y;
            t->originX = l.centerX ? 0.5f : 0;
            t->depth = l.depth;
            t->scrollFactorX = t->scrollFactorY = l.scrollFactor;
            t->alpha = l.alpha;
            t->visible = l.visible;
        });
    world.system<const TileLayer>("SyncTileLayers").kind(flecs::OnStore).each([](const TileLayer &t) {
        if (!t.layer || !Live(t.generation_)) return;
        t.layer->depth = t.depth;
        t.layer->visible = t.visible;
    });
    world.system<const CameraTarget, const SpriteHandle>("FollowCamera").kind(flecs::OnStore)
        .run([](flecs::iter &it) {
            R36Sprite *target = nullptr;
            CameraTarget ct;
            while (it.next()) {
                auto c = it.field<const CameraTarget>(0);
                auto h = it.field<const SpriteHandle>(1);
                for (auto i : it)
                    if (!target && h[i].object && Live(h[i].generation)) {
                        target = h[i].object;
                        ct = c[i];
                    }
            }
            if (target && target != following) R36CameraFollowEx(target, ct.lerpX, ct.lerpY, ct.offsetX, ct.offsetY);
            else if (!target && following) R36CameraFollow(nullptr, 0);
            following = target;
        });
}

R36Sprite *SpriteOf(flecs::entity e) {
    const SpriteHandle *h = e.try_get<SpriteHandle>();
    return h && h->object && Live(h->generation) ? h->object : nullptr;
}

}  // namespace r36
