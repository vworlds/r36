// skeleton.cpp -- Flecs 4.2.0 C++17 game skeleton (compile-verified)
//   g++ -std=c++17 -I<flecs>/distr skeleton.cpp flecs.o -lpthread
#include <flecs.h>
#include <cstdio>
#include <vector>
#include <unordered_set>

// ---------------------------------------------------------------- external "renderer" (stand-in for GPU/audio/physics handles)
namespace renderer {
    static std::unordered_set<int> live; static int next_id = 1, created = 0, destroyed = 0;
    inline int  create(int /*tex*/) { int id = next_id++; live.insert(id); created++; return id; }
    inline void destroy(int id)     { if (live.erase(id)) destroyed++; }
}

namespace game {

// ---------------------------------------------------------------- components (plain data)
struct Position { float x, y; };
struct Velocity { float x, y; };
struct Health   { int hp; };
struct Lifetime { float left; };
struct Bullet   { int damage; };
struct Spawner  { float interval; float acc; };
struct Ai       { int thinks; };
struct SpriteSpec   { int tex; };        // "desired" state, set by gameplay code
struct SpriteHandle { int id; };         // external resource, owned by observers below

// Per-frame event buffer (singleton). Producers push, one consumer drains + clears.
struct DamageEvent  { flecs::entity target; int amount; };   // flecs::entity stored in a component must be a WORLD handle
struct DamageEvents { std::vector<DamageEvent> items; };
struct Stats        { int fixed_steps = 0, draws = 0, kills = 0, spawned = 0; };

struct FixedTick {};                     // tag selecting systems of the fixed-timestep pipeline

struct module {
    flecs::entity Cleanup;               // custom phase (runs after OnStore)
    flecs::entity fixed_pipeline;        // custom pipeline, driven manually with a fixed dt

    module(flecs::world& w) {
        w.module<module>();              // everything below is created in scope game::module

        // ---- components / singletons
        w.component<Position>(); w.component<Velocity>(); w.component<Health>();
        w.component<Lifetime>(); w.component<Bullet>();   w.component<Spawner>(); w.component<Ai>();
        w.component<SpriteSpec>(); w.component<SpriteHandle>();
        w.component<DamageEvents>().add(flecs::Singleton);
        w.component<Stats>().add(flecs::Singleton);
        w.set(DamageEvents{});
        w.set(Stats{});

        // ---- custom phase: must have flecs::Phase; depends_on gives the ordering
        Cleanup = w.entity("Cleanup").add(flecs::Phase).depends_on(flecs::OnStore);

        // ---- custom pipeline for fixed-step systems (matched by tag, ordered by system id)
        fixed_pipeline = w.pipeline("FixedPipeline")
            .with(flecs::System)
            .with<FixedTick>()
            .build();

        // ---- observers bridging an external resource lifecycle
        // OnSet(SpriteSpec): (re)create the handle. `e` is a stage handle: e.set() is queued and applied
        // right after the operation that triggered the observer has finished.
        w.observer<const SpriteSpec>("CreateSprite")
            .event(flecs::OnSet)
            .each([](flecs::entity e, const SpriteSpec& spec) {
                if (const SpriteHandle *old = e.try_get<SpriteHandle>()) {
                    renderer::destroy(old->id);            // spec changed: release previous handle
                }
                e.set(SpriteHandle{ renderer::create(spec.tex) });
            });
        // OnRemove(SpriteHandle): runs on remove<SpriteHandle>(), entity delete, and world destruction.
        w.observer<SpriteHandle>("DestroySprite")
            .event(flecs::OnRemove)
            .each([](SpriteHandle& h) { renderer::destroy(h.id); });
        // Spec removed -> drop the handle too (queued; discarded automatically if the entity is being deleted)
        w.observer<SpriteSpec>("DropSprite")
            .event(flecs::OnRemove)
            .each([](flecs::entity e, SpriteSpec&) { e.remove<SpriteHandle>(); });

        // ---- OnStart: runs once, in the first progress(), on the main thread
        w.system("Setup")
            .kind(flecs::OnStart)
            .run([](flecs::iter& it) {
                flecs::world s = it.stage();               // create through the stage (world is readonly here)
                s.entity("turret").set(Position{0, 0}).set(Spawner{0.25f, 0}).set(SpriteSpec{1});
                for (int i = 0; i < 8; i++) {
                    s.entity().set(Position{3.0f + float(i), 0}).set(Health{2}).set(Ai{0}).set(SpriteSpec{2});
                }
            });

        // ---- PreUpdate: staggered AI, each entity thinks every 4th frame
        w.system<Ai, const Position>("Think")
            .kind(flecs::PreUpdate)
            .each([](flecs::iter& it, size_t row, Ai& ai, const Position&) {
                int64_t frame = it.world().get_info()->frame_count_total;
                if ((int64_t(it.entity(row).id()) + frame) % 4) return;
                ai.thinks++;                               // direct write to matched component: never deferred
            });

        // ---- OnUpdate: spawn bullets through deferred commands
        w.system<Spawner, const Position, Stats>("Spawn")
            .kind(flecs::OnUpdate)
            .each([](flecs::iter& it, size_t, Spawner& sp, const Position& p, Stats& st) {
                sp.acc += it.delta_time();
                while (sp.acc >= sp.interval) {
                    sp.acc -= sp.interval;
                    it.stage().entity()                    // id is allocated now, components arrive at the next merge
                        .set(Position{p.x, p.y})
                        .set(Velocity{6, 0})
                        .set(Bullet{1})
                        .set(Lifetime{3})
                        .set(SpriteSpec{3});
                    st.spawned++;
                }
            });

        // ---- fixed-step group (runs from world.run_pipeline(fixed_pipeline, step))
        w.system<Position, const Velocity>("Integrate")
            .kind<FixedTick>()                             // adds FixedTick + (DependsOn, FixedTick); not a Phase => ignored by builtin pipeline
            .each([](flecs::iter& it, size_t, Position& p, const Velocity& v) {
                p.x += v.x * it.delta_time();              // == the step passed to run_pipeline
                p.y += v.y * it.delta_time();
            });
        w.system<Stats>("CountFixedSteps").kind<FixedTick>().each([](Stats& st) { st.fixed_steps++; });

        // ---- OnValidate: detect hits, push events, delete bullets (deferred)
        flecs::query<const Position, const Health> q_targets =
            w.query_builder<const Position, const Health>().cached().build();   // create queries up front, not in systems
        w.system<const Position, const Bullet, DamageEvents>("Collide")
            .kind(flecs::OnValidate)
            .each([q_targets](flecs::entity bullet, const Position& bp, const Bullet& b, DamageEvents& evs) {
                q_targets.each([&](flecs::entity target, const Position& tp, const Health&) {
                    float dx = tp.x - bp.x, dy = tp.y - bp.y;
                    if (dx * dx + dy * dy < 0.25f) {
                        evs.items.push_back({ target, b.damage });   // `target` comes from a world query => world handle
                        bullet.destruct();                           // `bullet` comes from the system => stage handle => queued
                    }
                });
            });

        // ---- PostUpdate: consume the event buffer exactly once per frame
        w.system<DamageEvents, Stats>("ApplyDamage")
            .kind(flecs::PostUpdate)
            .each([](flecs::iter& it, size_t, DamageEvents& evs, Stats& st) {
                for (DamageEvent& ev : evs.items) {
                    if (!ev.target.is_alive()) continue;
                    Health *h = ev.target.try_get_mut<Health>();
                    if (!h || h->hp <= 0) continue;
                    h->hp -= ev.amount;
                    if (h->hp <= 0) {
                        st.kills++;
                        ev.target.stage(it).destruct();    // stored world handle -> needs .stage(it) to queue
                    }
                }
                evs.items.clear();
            });

        // ---- OnStore: "render"
        w.system<const Position, const SpriteHandle, Stats>("Draw")
            .kind(flecs::OnStore)
            .each([](const Position&, const SpriteHandle&, Stats& st) { st.draws++; });

        // ---- custom phase: expire entities (deferred delete of the iterated entity)
        w.system<Lifetime>("Expire")
            .kind(Cleanup)
            .each([](flecs::iter& it, size_t row, Lifetime& l) {
                l.left -= it.delta_time();
                if (l.left <= 0) it.entity(row).destruct();
            });

        // ---- 1 Hz housekeeping (timer addon; ticks only while world.progress() runs the builtin pipeline)
        w.system<const Stats>("Report")
            .kind(flecs::PostFrame)
            .interval(1.0f)
            .each([](flecs::iter& it, size_t, const Stats& st) {
                std::printf("[t+%.2fs] spawned=%d kills=%d fixed_steps=%d draws=%d live_sprites=%zu\n",
                    double(it.delta_system_time()), st.spawned, st.kills, st.fixed_steps, st.draws, renderer::live.size());
            });
    }
};

} // namespace game

int main() {
    {
        flecs::world world;
        world.import<game::module>();
        const game::module& m = world.get<game::module>();   // module instance is stored as a singleton

        const float step = 1.0f / 60.0f;                     // fixed simulation step
        const float frame_dt = 1.0f / 48.0f;                 // pretend variable frame time
        float acc = 0;
        for (int frame = 0; frame < 144 && !world.should_quit(); frame++) {
            acc += frame_dt;
            while (acc >= step) {                            // 0..n fixed steps per rendered frame
                world.run_pipeline(m.fixed_pipeline, step);
                acc -= step;
            }
            world.progress(frame_dt);                        // builtin pipeline: OnStart(once) PreFrame OnLoad ... OnStore PostFrame
        }
        const game::Stats& st = world.get<game::Stats>();
        std::printf("end: spawned=%d kills=%d fixed_steps=%d bullets_alive=%d targets_alive=%d sprites created=%d live=%zu\n",
            st.spawned, st.kills, st.fixed_steps, world.count<game::Bullet>(), world.count<game::Health>(),
            renderer::created, renderer::live.size());
    }   // world destroyed here -> OnRemove(SpriteHandle) fires for everything still alive
    std::printf("after world destruction: sprites created=%d destroyed=%d leaked=%zu\n",
        renderer::created, renderer::destroyed, renderer::live.size());
    return renderer::live.empty() ? 0 : 1;
}
