// r36::box2d: Box2D bodies (vphysics) for r36 entities, in pixels. See r36_box2d.hpp and docs/box2d.md.
#include "r36_box2d.hpp"

#include "vphysics/module.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace r36 {

namespace {

constexpr double kDegrees = 180.0 / 3.14159265358979323846;

double Ppm(const flecs::world &world) {
    const PhysicsScale *s = world.try_get<PhysicsScale>();
    return s && s->pixelsPerMetre > 0 ? s->pixelsPerMetre : 32.0;
}

vphysics::BodyType TypeOf(BodyKind kind) {
    switch (kind) {
        case BodyKind::Static: return vphysics::BodyType::STATIC;
        case BodyKind::Kinematic: return vphysics::BodyType::KINEMATIC;
        case BodyKind::Dynamic: break;
    }
    return vphysics::BodyType::DYNAMIC;
}

// The collider's size: its own, or its Tiled object's, or the Sprite frame's (scaled), at least one pixel.
void ColliderSize(const Collider &c, const ObjectSize *object, const Sprite *sprite, float &w, float &h) {
    w = c.w;
    h = c.h;
    if (object) {
        if (w <= 0) w = object->w;
        if (h <= 0) h = object->h;
    }
    if ((w <= 0 || h <= 0) && sprite && sprite->sheet) {
        float fw = 0, fh = 0;
        if (R36SheetFrameSize(sprite->sheet, &fw, &fh)) {
            if (w <= 0) w = fw * std::fabs(sprite->scaleX);
            if (h <= 0) h = fh * std::fabs(sprite->scaleY);
        }
    }
    w = std::max(w, 1.0f);
    h = std::max(h, 1.0f);
}

struct TiledTurnApplied {};   // the Tiled object's rotation is in RigidBody.angle (added once, not on a remake)

void MakeBody(flecs::entity e, const Position &p, const RigidBody &rb, const Collider &c, const ObjectSize *object,
              const Sprite *sprite, double ppm) {
    float angle = rb.angle;
    if (object && object->angle != 0 && !e.has<TiledTurnApplied>()) {   // turned in Tiled: starts turned
        angle += object->angle;
        RigidBody turned = rb;
        turned.angle = angle;
        e.set(turned);
        e.add<TiledTurnApplied>();
    }
    vphysics::create_body(e, {.type = TypeOf(rb.kind),
                              .position = {p.x / ppm, p.y / ppm},
                              .angle = angle / kDegrees,
                              .velocity = {rb.vx / ppm, rb.vy / ppm},
                              .angular_velocity = rb.spin / kDegrees,
                              .linear_damping = rb.linearDamping,
                              .angular_damping = rb.angularDamping,
                              .gravity_scale = rb.gravityScale,
                              .fixed_rotation = rb.fixedRotation,
                              .bullet = rb.bullet});
    // Every collider lets sensors see it, and sensors report what is inside them (touching() reads both).
    const vphysics::ShapeDef def{.filter = {.category = c.category, .mask = c.mask},
                                 .density = c.density,
                                 .friction = c.friction,
                                 .restitution = c.bounce,
                                 .sensor = c.sensor,
                                 .sensor_events = true,
                                 .hit_events = !c.sensor};
    float w = 0, h = 0;
    ColliderSize(c, object, sprite, w, h);
    const vphysics::Vec2 centre{c.offsetX / ppm, c.offsetY / ppm};
    switch (c.shape) {
        case ColliderShape::Circle:
            vphysics::add_circle(e, def, w / 2 / ppm, centre);
            break;
        case ColliderShape::Capsule: {
            const double radius = w / 2 / ppm;
            const double half = std::max(0.0, h / 2 / ppm - radius);
            if (half <= 0) {
                vphysics::add_circle(e, def, radius, centre);
            } else {
                vphysics::add_capsule(e, def, {centre.x, centre.y - half}, {centre.x, centre.y + half}, radius);
            }
            break;
        }
        case ColliderShape::Box:
            vphysics::add_box(e, def, w / 2 / ppm, h / 2 / ppm, centre);
            break;
    }
}

// --- Tile layers: the outlines of the solid tiles as closed chains (no seams for bodies to catch on).

struct Edge {
    int x0, y0, x1, y1;
    bool used = false;
};

// Solid tiles whose collision is the whole square (no shapes of their own in the tileset).
// "Has no shape of its own" is asked once per tile id while a layer is built (R36TileShapes walks the tileset's
// JSON, and logs every rotated shape it meets), so a rotated shape is logged once per tile id, not once per cell.
std::unordered_map<int, bool> gNoShapes;   // tile id -> no shapes; cleared when a layer's body is made

bool SquareTile(const R36TileLayer *layer, int c, int r) {
    if (!R36TileSolid(layer, c, r)) return false;
    const int id = R36GetTile(layer, c, r);
    auto it = gNoShapes.find(id);
    if (it == gNoShapes.end()) {
        R36TileShape none[1];
        it = gNoShapes.emplace(id, R36TileShapes(layer, c, r, none, 1) == 0).first;
    }
    return it->second;
}

// Edges around every square solid tile that borders another kind of tile, directed so that the solid side is on the left
// (x towards y): each region's outline is a closed loop that keeps bodies out, and holes wind the other way.
std::vector<std::vector<vphysics::Vec2>> TileOutlines(const R36TileLayer *layer, double ppm) {
    const R36Tilemap *m = layer->map;
    auto solid = [&](int c, int r) {
        return c >= 0 && r >= 0 && c < m->width && r < m->height && SquareTile(layer, c, r);
    };
    std::vector<Edge> edges;
    for (int r = 0; r < m->height; r++)
        for (int c = 0; c < m->width; c++) {
            if (!solid(c, r)) continue;
            if (!solid(c, r - 1)) edges.push_back({c, r, c + 1, r});               // top: towards +x
            if (!solid(c + 1, r)) edges.push_back({c + 1, r, c + 1, r + 1});       // right: towards +y
            if (!solid(c, r + 1)) edges.push_back({c + 1, r + 1, c, r + 1});       // bottom: towards -x
            if (!solid(c - 1, r)) edges.push_back({c, r + 1, c, r});               // left: towards -y
        }
    std::unordered_multimap<long long, size_t> from;   // start vertex -> edges
    auto key = [](int x, int y) { return ((long long)x << 32) ^ (unsigned)y; };
    for (size_t i = 0; i < edges.size(); i++) from.emplace(key(edges[i].x0, edges[i].y0), i);

    std::vector<std::vector<vphysics::Vec2>> loops;
    const double tw = m->tileWidth, th = m->tileHeight;
    for (size_t first = 0; first < edges.size(); first++) {
        if (edges[first].used) continue;
        std::vector<std::pair<int, int>> points;
        size_t at = first;
        while (!edges[at].used) {
            Edge &e = edges[at];
            e.used = true;
            points.push_back({e.x0, e.y0});
            const int dx = e.x1 - e.x0, dy = e.y1 - e.y0;
            // Where two outlines meet at a corner, turn left first: each region keeps its own loop.
            size_t next = SIZE_MAX;
            int best = 3;
            auto range = from.equal_range(key(e.x1, e.y1));
            for (auto it = range.first; it != range.second; ++it) {
                const Edge &n = edges[it->second];
                if (n.used && it->second != first) continue;
                const int nx = n.x1 - n.x0, ny = n.y1 - n.y0;
                const int rank = (nx == -dy && ny == dx) ? 0 : (nx == dx && ny == dy) ? 1 : 2;   // left, ahead, right
                if (rank < best) best = rank, next = it->second;
            }
            if (next == SIZE_MAX) break;
            at = next;
        }
        // Straight runs become one segment.
        std::vector<vphysics::Vec2> loop;
        const size_t n = points.size();
        for (size_t i = 0; i < n; i++) {
            const auto &prev = points[(i + n - 1) % n], &cur = points[i], &next = points[(i + 1) % n];
            const int ax = cur.first - prev.first, ay = cur.second - prev.second;
            const int bx = next.first - cur.first, by = next.second - cur.second;
            if (ax * by - ay * bx == 0) continue;
            loop.push_back({(layer->x + cur.first * tw) / ppm, (layer->y + cur.second * th) / ppm});
        }
        if (loop.size() >= 4) loops.push_back(std::move(loop));
    }
    return loops;
}

// The shapes a solid tile has in Tiled's tile collision editor, as Box2D shapes of the layer's body.
void AddTileShapes(flecs::entity e, const R36TileLayer *layer, int c, int r, double ppm) {
    R36TileShape shapes[16];
    const int n = R36TileShapes(layer, c, r, shapes, 16);
    const R36Tilemap *m = layer->map;
    const double tx = layer->x + c * m->tileWidth, ty = layer->y + r * m->tileHeight;
    for (int i = 0; i < n; i++) {
        const R36TileShape &s = shapes[i];
        const vphysics::Vec2 centre{(tx + s.x + s.width / 2) / ppm, (ty + s.y + s.height / 2) / ppm};
        if (s.shape == R36_SHAPE_POLYGON) {
            std::vector<vphysics::Vec2> points;
            for (int k = 0; k < s.pointCount; k++) points.push_back({(tx + s.points[k].x) / ppm, (ty + s.points[k].y) / ppm});
            vphysics::add_polygon(e, {}, points);
        } else if (s.shape == R36_SHAPE_ELLIPSE && std::fabs(s.width - s.height) < 0.5f) {
            vphysics::add_circle(e, {}, s.width / 2 / ppm, centre);
        } else if (s.shape == R36_SHAPE_ELLIPSE) {   // an oval: 8 points around it
            std::vector<vphysics::Vec2> points;
            for (int k = 0; k < 8; k++) {
                const double a = k * 3.14159265358979323846 / 4;
                points.push_back({centre.x + std::cos(a) * s.width / 2 / ppm, centre.y + std::sin(a) * s.height / 2 / ppm});
            }
            vphysics::add_polygon(e, {}, points);
        } else {
            vphysics::add_box(e, {}, s.width / 2 / ppm, s.height / 2 / ppm, centre);
        }
    }
}

void MakeTileBody(flecs::entity e, const R36TileLayer *layer, double ppm) {
    gNoShapes.clear();
    vphysics::create_body(e, {.type = vphysics::BodyType::STATIC});
    for (const auto &loop : TileOutlines(layer, ppm)) vphysics::add_chain(e, {}, loop);
    const R36Tilemap *m = layer->map;
    for (int r = 0; r < m->height; r++)
        for (int c = 0; c < m->width; c++)
            if (R36TileSolid(layer, c, r) && !SquareTile(layer, c, r)) AddTileShapes(e, layer, c, r, ppm);
}

Side SideOf(vphysics::Vec2 n) {
    if (n.x == 0 && n.y == 0) return Side::None;
    if (std::fabs(n.y) >= std::fabs(n.x)) return n.y > 0 ? Side::Bottom : Side::Top;
    return n.x > 0 ? Side::Right : Side::Left;
}

}  // namespace

box2d::box2d(flecs::world &world) {
    world.module<box2d>();
    world.import<sim>();
    world.import<vphysics::Module>();

    world.component<BodyKind>();
    world.component<ColliderShape>();
    world.component<PhysicsScale>().add(flecs::Singleton);
    world.component<Impacts>().add(flecs::Singleton);
    world.set(Impacts{});
    world.component<PhysicsScale>().member(&PhysicsScale::pixelsPerMetre, "pixelsPerMetre");
    if (!world.has<PhysicsScale>()) world.set(PhysicsScale{});
    world.component<RigidBody>()
        .member(&RigidBody::kind, "kind")
        .member(&RigidBody::linearDamping, "linearDamping").member(&RigidBody::angularDamping, "angularDamping")
        .member(&RigidBody::gravityScale, "gravityScale").member(&RigidBody::fixedRotation, "fixedRotation")
        .member(&RigidBody::bullet, "bullet")
        .member(&RigidBody::vx, "vx").member(&RigidBody::vy, "vy")
        .member(&RigidBody::angle, "angle").member(&RigidBody::spin, "spin")
        .member(&RigidBody::onFloor, "onFloor");
    world.component<Collider>()
        .member(&Collider::shape, "shape")
        .member(&Collider::w, "w").member(&Collider::h, "h")
        .member(&Collider::offsetX, "offsetX").member(&Collider::offsetY, "offsetY")
        .member(&Collider::density, "density").member(&Collider::friction, "friction")
        .member(&Collider::bounce, "bounce").member(&Collider::sensor, "sensor")
        .member(&Collider::category, "category").member(&Collider::mask, "mask");
    // vphysics' own data, readable with `r36 ecs` (metres, radians).
    world.component<vphysics::Vec2>().member(&vphysics::Vec2::x, "x").member(&vphysics::Vec2::y, "y");
    world.component<vphysics::Motion>()
        .member(&vphysics::Motion::position, "position").member(&vphysics::Motion::angle, "angle")
        .member(&vphysics::Motion::velocity, "velocity")
        .member(&vphysics::Motion::angular_velocity, "angular_velocity");

    // A spec removed: its body goes too (it is made again from RigidBody + Collider while both are there:
    // removing vphysics::Body remakes the body, after a change of Collider).
    world.observer<RigidBody>("DropRigidBody").event(flecs::OnRemove).each([](flecs::entity e, RigidBody &) {
        e.remove<vphysics::Body>();
    });
    world.observer<Collider>("DropCollider").event(flecs::OnRemove).each([](flecs::entity e, Collider &) {
        e.remove<vphysics::Body>();
    });

    // r36::Gravity (pixels/s²) is the world's gravity for Box2D too.
    world.system<const Gravity, const PhysicsScale, vphysics::Settings>("BoxGravity")
        .kind(flecs::PreUpdate)
        .each([](const Gravity &g, const PhysicsScale &s, vphysics::Settings &settings) {
            const double ppm = s.pixelsPerMetre > 0 ? s.pixelsPerMetre : 32.0;
            settings.gravity = {g.x / ppm, g.y / ppm};
        });

    // New entities get their bodies before the rules run (OnUpdate), so rules can push them at once.
    world.system<const Position, const RigidBody, const Collider, const ObjectSize *, const Sprite *>("MakeBodies")
        .kind(flecs::PreUpdate)
        .without<vphysics::Body>()
        .each([](flecs::iter &it, size_t i, const Position &p, const RigidBody &rb, const Collider &c,
                 const ObjectSize *object, const Sprite *sprite) {
            MakeBody(it.entity(i), p, rb, c, object, sprite, Ppm(it.world()));
        });
    world.system<const TileLayer>("MakeTileBodies")
        .kind(flecs::PreUpdate)
        .with<TileCollider>()
        .without<vphysics::Body>()
        .each([](flecs::iter &it, size_t i, const TileLayer &t) {
            if (t.layer) MakeTileBody(it.entity(i), t.layer, Ppm(it.world()));
        });

    // After the step (vphysics' systems come first in OnValidate): the bodies that moved write their pose.
    world.system<const vphysics::StepEvents>("SyncBodies")
        .kind(flecs::OnValidate)
        .each([](flecs::iter &it, size_t, const vphysics::StepEvents &events) {
            const flecs::world w = it.world();
            const double ppm = Ppm(w);
            for (flecs::entity_t id : events.moved) {
                if (!w.is_alive(id)) continue;
                const flecs::entity e(w, id);
                const vphysics::Motion *m = e.try_get<vphysics::Motion>();
                RigidBody *rb = e.try_get_mut<RigidBody>();
                if (!m || !rb) continue;
                if (Position *p = e.try_get_mut<Position>()) {
                    p->x = (float)(m->position.x * ppm);
                    p->y = (float)(m->position.y * ppm);
                }
                rb->vx = (float)(m->velocity.x * ppm);
                rb->vy = (float)(m->velocity.y * ppm);
                rb->angle = (float)(m->angle * kDegrees);
                rb->spin = (float)(m->angular_velocity * kDegrees);
            }
        });

    // What touches what now: into r36::Contacts (each pair once), and onFloor.
    world.system<RigidBody, Contacts>("BoxContacts")
        .kind(flecs::OnValidate)
        .with<vphysics::Body>()
        .run([](flecs::iter &it) {
            static std::unordered_set<unsigned long long> seen;   // scratch, kept between steps
            seen.clear();
            while (it.next()) {
                auto rb = it.field<RigidBody>(0);
                auto &contacts = it.field<Contacts>(1)[0];
                const flecs::world w = it.world().get_world();   // the buffer holds world handles (like the basic physics')
                for (auto i : it) {
                    const flecs::entity e(w, it.entity(i).id());
                    rb[i].onFloor = false;
                    for (const vphysics::Touch &t : vphysics::touching(e)) {
                        if (!t.other || !w.is_alive(t.other)) continue;
                        if (!t.sensor && t.normal.y > 0.7) rb[i].onFloor = true;
                        const flecs::entity_t a = std::min<flecs::entity_t>(e.id(), t.other);
                        const flecs::entity_t b = std::max<flecs::entity_t>(e.id(), t.other);
                        if (!seen.insert(((unsigned long long)(uint32_t)a << 32) | (uint32_t)b).second) continue;
                        contacts.items.push_back({e, flecs::entity(w, t.other), SideOf(t.normal)});
                    }
                }
            }
        });

    // The step's hard hits, in pixels.
    world.system<const vphysics::StepEvents, Impacts>("BoxImpacts")
        .kind(flecs::OnValidate)
        .each([](flecs::iter &it, size_t, const vphysics::StepEvents &events, Impacts &impacts) {
            const flecs::world w = it.world().get_world();
            const double ppm = Ppm(w);
            impacts.items.clear();
            for (const vphysics::Hit &h : events.hits) {
                if (!h.a || !h.b || !w.is_alive(h.a) || !w.is_alive(h.b)) continue;
                impacts.items.push_back({flecs::entity(w, h.a), flecs::entity(w, h.b), (float)(h.point.x * ppm),
                                         (float)(h.point.y * ppm), (float)(h.speed * ppm)});
            }
        });

    // The Sprite turns with its body (looks only; nothing in the rules reads it).
    world.system<const RigidBody, Sprite>("TurnSprites")
        .kind(flecs::PreStore)
        .each([](const RigidBody &rb, Sprite &s) {
            if (!rb.fixedRotation) s.angle = rb.angle;
        });
}

void SetVelocity(flecs::entity e, float vx, float vy) {
    const double ppm = Ppm(e.world());
    const vphysics::Motion *m = e.try_get<vphysics::Motion>();
    vphysics::set_velocity(e, {vx / ppm, vy / ppm}, m ? m->angular_velocity : 0.0);
}

void Push(flecs::entity e, float dvx, float dvy) {
    const double ppm = Ppm(e.world()), mass = vphysics::mass(e);
    vphysics::apply_impulse(e, {mass * dvx / ppm, mass * dvy / ppm});
}

void Accelerate(flecs::entity e, float ax, float ay) {
    const double ppm = Ppm(e.world()), mass = vphysics::mass(e);
    vphysics::apply_force(e, {mass * ax / ppm, mass * ay / ppm});
}

void SetSpin(flecs::entity e, float degreesPerSecond) {
    const vphysics::Motion *m = e.try_get<vphysics::Motion>();
    if (!m) return;
    vphysics::set_velocity(e, m->velocity, degreesPerSecond / kDegrees);
}

void Teleport(flecs::entity e, float x, float y) {
    const double ppm = Ppm(e.world());
    if (vphysics::set_position(e, {x / ppm, y / ppm})) {
        if (Position *p = e.try_get_mut<Position>()) *p = {x, y};
    }
}

void Teleport(flecs::entity e, float x, float y, float angle) {
    const double ppm = Ppm(e.world());
    if (vphysics::set_pose(e, {x / ppm, y / ppm}, angle / kDegrees)) {
        if (Position *p = e.try_get_mut<Position>()) *p = {x, y};
    }
}

float Mass(flecs::entity e) { return (float)vphysics::mass(e); }

vphysics::Vec2 ToMetres(const flecs::world &world, float x, float y) {
    const double ppm = Ppm(world);
    return {x / ppm, y / ppm};
}

Vector2 ToPixels(const flecs::world &world, vphysics::Vec2 metres) {
    const double ppm = Ppm(world);
    return {(float)(metres.x * ppm), (float)(metres.y * ppm)};
}

}  // namespace r36
