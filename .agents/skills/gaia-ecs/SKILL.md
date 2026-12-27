---
name: gaia-ecs
description: Use when writing, optimizing, or reviewing C++ code that uses the Gaia-ECS library (entities, components, storage modes, queries, relationships, hierarchies, systems, observers, runtime schemas, or multithreaded execution).
---

# Gaia-ECS

Authoritative usage guide for [Gaia-ECS](https://github.com/richardbiely/gaia-ecs), a C++17+ archetype-based Entity Component System. Always stay grounded in Gaia-ECS-native APIs and terminology rather than patterns from other ECS libraries.

- Include `<gaia.h>` (either via CMake target or `single_include/gaia.h`).
- Core namespace is `gaia::ecs` (`gaia::cnt`, `gaia::core`, `gaia::mem`, `gaia::mt`, `gaia::ser`, `gaia::util` for supporting facilities).
- Full API reference and examples live in `README.md` and `include/gaia/`.

## Core Mental Model

- `ecs::World` owns entities, component metadata, archetypes, chunks, queries, observers, and systems.
- Entities with the same set of fragmenting component and pair ids live together in one **archetype**, split into contiguous **chunks** for fast sequential iteration.
- Adding or removing a fragmenting component moves the entity to another archetype. Design component layouts and storage modes so hot paths iterate contiguous chunks while frequent optional toggles avoid archetype thrash.
- Gaia-ECS asserts contract misuse when asserts are enabled (Debug by default, or `GAIA_FORCE_DEBUG`), and trusts valid inputs in optimized builds. Do not treat stripped Release asserts as missing error handling, and keep asserts enabled while developing.

## Component Storage Modes and Data Layouts

### Storage mode vs. archetype membership

Gaia-ECS separates **where a payload lives** (`Table` vs `Sparse`) from **whether membership fragments archetypes** (`DontFragment`):

| Declaration | Storage | In archetype | Add/remove moves entity | Use for |
|---|---|---|---|---|
| default / `GAIA_STORAGE(Table)` | Table (chunk column) | Yes | Yes | Hot, common, frequently iterated data (`Position`, `Velocity`) |
| `GAIA_STORAGE(Sparse)` | Sparse store (stable address) | Yes | Yes | Data needing a stable memory address while participating in archetype matching |
| `GAIA_STORAGE(DontFragment)` (empty tag) | Table (size 0) | No | No | Frequent optional markers toggled often without archetype movement |
| `GAIA_STORAGE(DontFragment)` (AoS struct) | Sparse store | No | No | Optional temporary AoS state (cooldowns, status effects, transient tool state) |

- Empty tags without `GAIA_STORAGE(DontFragment)` can still latch `w.add(compEntity, ecs::DontFragment)` immediately after registration and before any instances exist.
- Storage and fragmentation traits are permanent once latched and must be set before any instances exist.
- Adding or removing an already-registered `DontFragment` component is safe during serial query iteration because the entity does not change archetypes.

### AoS vs. SoA layouts

- `GAIA_LAYOUT(AoS)` is the default (natural `alignof(T)`, up to 64 bytes in table storage).
- `GAIA_LAYOUT(SoA)`, `GAIA_LAYOUT(SoA8)`, and `GAIA_LAYOUT(SoA16)` store each field in a contiguous 16-, 32-, or 64-byte aligned array for SIMD/auto-vectorization.
- SoA types must be trivially copyable and use **table storage only** (`Sparse` and `DontFragment` cannot combine with `SoA`).
- Access SoA columns in `ecs::Iter&` callbacks via `it.view<T>().get<FieldIdx>()` and `it.view_mut<T>().set<FieldIdx>()` inside `GAIA_EACH(it)`.

## Structural Changes and Delayed Execution

- **Batch multiple adds/removes** with `w.build(e)` (`ecs::EntityBuilder`) so the entity moves archetypes once instead of once per component. Call `.commit()` explicitly when branching, or let the builder commit on scope exit.
- **Updating values:** `w.set<T>(e)` updates chunk versions and fires hooks/`OnSet` observers (write-back happens at the end of the expression or scope). `w.sset<T>(e)` writes silently without version updates, hooks, or `OnSet`.
- **Never perform unprotected structural mutations during query/system iteration.** Use the iterator's command buffer (`ecs::CommandBufferST& cb = it.cmd_buffer_st();`), which commits automatically at a safe point after iteration finishes.
- **Command buffer flavors:**
  - `ecs::CommandBufferST` / `ecs::CommandBufferMT`: optimizes by merging/canceling redundant ops and batching eligible table moves.
  - `ecs::CommandBufferPlainST` / `ecs::CommandBufferPlainMT`: replays every recorded request strictly in recorded order.
- **Pre-register components before deferred or parallel recording:** calling `cb.add<T>(...)` for an unregistered component type cannot safely register it while the `World` is locked. Call `w.add<T>()` during setup before running queries or systems.

## Queries, Caching, and Iteration

- **Cached queries** (`ecs::Query q = w.query()...`): keep a cached match list locally by default. Reuse query objects across frames instead of rebuilding them per tick. Use `.scope(ecs::QueryCacheScope::Shared)` only when many identical query shapes are rebuilt and should share one cache entry.
- **Uncached queries** (`w.uquery()...`): avoid cache maintenance for one-off or rarely repeated lookups.
- **Query context:** pass user-owned state with `.ctx(&state)` and read it inside `ecs::Iter&` callbacks via `it.ctx()`. The pointer is not part of query identity or cache hashing.
- **Scheduling access metadata:**
  - `all<T>()` / `all<const T>()` declares read access; `all<T&>()` declares read+write access.
  - Empty tags and payload-free exact pairs use presence-only access automatically.
  - Use `.no_access()` (or `QueryTermOptions{}.no_access()`) after `all`/`or_`/`any` to match a component without reading or writing it, avoiding false scheduling conflicts with writers.
  - Declare out-of-band touches explicitly with `.reads<T>()`, `.writes<T>()`, or `.main_thread()`, and check compatibility with `q1.can_run_parallel(q2)`.
- **Iteration:** prefer typed callbacks `q.each([](Position& p, const Velocity& v) { ... })` or chunk loops `q.each([](ecs::Iter& it) { ... GAIA_EACH(it) { ... } })`. Never capture mutable state that races across parallel workers.
  - Use `it.view<T>()` / `it.view_mut<T>()` for directly chunk-backed columns, and `it.view_any<T>()` / `it.view_any_mut<T>()` / `it.sview_any_mut<T>()` (by type or `termIdx`) when a term may resolve through sparse storage, inheritance, or a fixed `.src(entity)` source (traversed `.src(x).trav()` sources are not resolved by `view_any` accessors, use a typed `each` callback).
  - Unbound source variables (`.src(Var0)`) search across world archetypes consistently in full queries, single-archetype `match_one`, and observers.
- **Change detection:** `.changed<T>()` filters to chunks modified since the query's last run.

## Relationships and Hierarchies

- Pairs attach as `w.add(entity, ecs::Pair(rel, tgt))` (or typed `ecs::Pair<Rel, Tgt>()`). Data-bearing pairs store payloads following the same table/sparse rules as regular components.
- Built-in traits: `ecs::Exclusive` (at most one target per relation), `ecs::Requires` (automatic dependency), `ecs::CantCombine` (mutual exclusion), `ecs::Is` (entity inheritance / `w.is(e, base)`), `ecs::OnInstantiate` (prefab inheritance/copy/dont-inherit), and `(ecs::OnDelete / ecs::OnDeleteTarget, ecs::Remove / ecs::Delete / ecs::Error)` cleanup rules.
- **Shared data:** store shared payloads on a group entity and attach entities to that group via a relation, rather than duplicating data per entity.
- **Visitor callbacks:** `w.relations`/`relations_if`, wildcard `ecs::All` `targets*`/`sources*`, and `as_*_trav*` snapshot matching entity ids before invoking callbacks (safe for relationship add/del when unlocked and not frozen, and safe for nested read-only traversals including under `ExecScope` freeze, capturing ids rather than lifetime). `sources_bfs*` also snapshots cached closures for safe nested read-only traversals, while specific-relation `sources*`/`targets*` and `sources_bfs*` must not structurally mutate the world, modify relationships, or destroy entities inside callbacks.

### Choosing between `ChildOf` and `Parent`

If unsure, start with **`ecs::Parent`**.

- **`ecs::Parent`** (non-fragmenting logical hierarchy): stored outside archetypes, so changing parent does not move the entity or fragment archetypes. Best default for UI trees, prefabs, editor hierarchies, logical grouping, and deep or dynamic trees. Traverse deterministically with `q.order_by(ecs::Parent, ecs::TravOrder::Down)` (or `Up`, `ReverseDown`, `ReverseUp`).
- **`ecs::ChildOf`** (fragmenting physical hierarchy): part of archetype identity and carries `(OnDeleteTarget, Delete)` so deleting a parent deletes its children. Supports cached top-down breadth-first ordering with `q.depth_order(ecs::ChildOf)` (including archetype-level disabled-subtree pruning). Use when parent ownership is part of physical/structural identity and hierarchies are relatively shallow.
- Do not use `depth_order(...)` with non-fragmenting relations like `Parent`; use `order_by(...)` instead.

## Systems and Observers

- **Systems** (`w.system().name("...").all<...>().on_each(...)`) are for predictable recurring frame/tick work. Each system is an entity (can be enabled/disabled with `w.enable(sys.entity(), flag)`).
  - Group work into phases via `.phase(phaseEntity)` and order with `w.add(first.entity(), ecs::Pair(ecs::DependsOn, second.entity()))` (`first` runs before `second`, deterministic bottom-up DFS order).
  - Run everything with `w.update()`, or drive specific phases in a custom loop with `w.systems_run(phase)` followed once per frame by `w.frame_cleanup()` and `w.frame_end()`.
- **Observers** (`w.observer().event(ecs::ObserverEvent::OnAdd | OnDel | OnSet)...on_each(...)`) are for immediate event reactions.
  - Use `.monitor()` only when you need exact unmatched-to-matched (`OnAdd`) and matched-to-unmatched (`OnDel`) transitions across a multi-term query (it evaluates before and after structural changes, so it costs more than plain event observers).
  - Monitor `OnDel` runs after the change, so when an entity was deleted its component payloads are gone (read the id via `it.view<ecs::Entity>()`). To inspect an owned component before removal, use a direct `OnDel` observer or `ComponentCache::hooks(item).func_del`.
  - `OnSet` fires from `set`, `acc_mut().set`, `modify<T, true>`, and mutable query/observer views (after the callback returns) — not from `sset`, `modify<T, false>`, or initial `add<T>(e, value)`.

## Runtime Components and Schemas

- Define components dynamically at runtime via `ecs::ComponentDesc` + `ecs::RuntimeFieldInit` passed to `w.add(desc)`, or attach reflection metadata to an existing C++ type with `w.add<T>(runtimeTypeDesc)`.
- Register the schema once before first use; re-registering returns the existing metadata without replacing the schema.
- Tools and serializers can inspect/edit runtime values generically via cursors (`include/gaia/ecs/component_cursor.h`), `w.save_runtime_schema_json(...)`, `w.runtime_schema_hash()`, and validated `w.patch_comp_json(...)`.
- Inside iterator callbacks, use `view_raw(termIdx)` for directly chunk-backed AoS terms, `view_raw_field(termIdx, fieldIdx)` for table SoA fields, and `view_raw_any(component)` for sparse or inherited AoS payloads (unsupported components such as SoA, wildcards, variables, or unregistered entities return an empty view, while absent rows on supported components return `!raw[i].valid()`).

## Multithreading and External Schedulers

- **Never mutate or run `Query::each()` / `System::exec()` on the same `World` from two threads concurrently**, even for disjoint component sets.
- Built-in parallel execution: use `QueryExecType::Parallel` for a single query, `ecs::QueryJobBatch` for multi-query dependency batches, or `w.update()` / `w.systems_run()` for system scheduling.
- **External thread pools / task graphs:** reuse `ecs::ExecPool` and `ecs::QueryWork` (or `ecs::ExecGraph`) across frames. Open an `ecs::ExecScope` on the coordinator thread to **freeze** the `World` (`world.frozen() == true`), run `work.run_range({idxStart, idxEnd}, pool.worker(workerIdx), kernel)` on your own workers, then call `scope.commit()` after joining to replay versions, commands, and observers deterministically.
- While a `World` is **frozen** by `ExecScope`, worker threads may safely run pre-compiled retained queries (`.compile()`, refreshed via `w.sync_queries()` or `ExecScopeDesc{.syncQueries = true}`) with disjoint writes, uncached `w.uquery()`, and read-only lookups (`get`, `has`, `target`, `targets`, `sources`, `is`). Do not register new component types or create new uncompiled cached queries from workers.
- **Multiple independent Worlds concurrently:** shared internal arenas (`SmallBlockAllocator`, `ChunkAllocator`, `PagedAllocator`) are unlocked by default. Define `GAIA_ALLOC_ARENA_LOCK=1` (or `-DGAIA_ALLOC_ARENA_LOCK=1`) before including `gaia.h` when mutating separate `World` instances on different threads at the same time.

## Build, Debug, and Integration Notes

- **Use `-Og` for Debug builds on GCC/Clang** (`-DCMAKE_CXX_FLAGS_DEBUG="-g -Og"`). At `-O0`, header-only accessors (`has`, `get`, `set`, views) do not inline and Debug runs become dramatically slower while `-Og` keeps asserts (`GAIA_DEBUG`) and debug info intact.
- **FetchContent / `add_subdirectory` consumers:** keep `-DGAIA_GENERATE_SINGLE_HEADER=OFF` (the default when Gaia is not the top-level project) so configuring does not rewrite `single_include/gaia.h` inside the fetched source tree.
- Binary `World::load()` retires pre-load observers and systems (re-register them after load), clears world command buffers (`World::teardown()` and `World::cleanup()` do the same), invalidates external `ecs::SafeEntity` handles (release them before calling `load()`), and requires calling `cleanup()` first if `teardown()` has already run. Unlike `teardown()` and `cleanup()` (which join already-submitted `System_::job_handle()` jobs first), `load()` is nonblocking and rejects when submitted system jobs are active. Call `load()` only on an idle world (outside locks, `ExecScope`, observer dispatch, system execution, or another `load()`).
- **Single-header usage:** `single_include/gaia.h` is self-contained and regenerated in the Gaia-ECS repository via `./make_single_header.sh` (or `make_single_header.bat`).

## Common Pitfalls

1. **Rebuilding cached `w.query()` every frame** instead of storing and reusing the `ecs::Query` (or using `w.uquery()` for one-offs).
2. **Adding components one by one** with repeated `w.add<T>(e)` calls instead of batching with `w.build(e)`.
3. **Using `ChildOf` for deep or dynamic logical trees** instead of `Parent`, causing unnecessary archetype fragmentation.
4. **Calling `depth_order(ecs::Parent)`** — `depth_order` is for fragmenting hierarchies (`ChildOf`); use `order_by(ecs::Parent, ecs::TravOrder::Down)` for `Parent`.
5. **Forgetting `w.add<T>()` pre-registration** before recording `cb.add<T>(...)` inside a locked/parallel iteration.
6. **Calling `Query::each()` on the same `World` from two threads** without `ExecScope` freezing and pre-compiled disjoint queries.
7. **Combining `GAIA_LAYOUT(SoA)` with `GAIA_STORAGE(Sparse)` or `GAIA_STORAGE(DontFragment)`** — SoA requires table storage.
8. **Mutating entities directly inside `q.each(...)`** (other than registered `DontFragment` changes in serial iteration) instead of queuing through `it.cmd_buffer_st()`.
9. **Assuming `OnSet` fires on `add<T>(e, val)` or `sset<T>(e)`** — it fires only on explicit `set` / `modify<T, true>` / mutable view writes on an already-present component, or on a buffered `CommandBuffer` re-add of an already-present component.
10. **Running Debug benchmarks or profiling at `-O0`** — benchmark only in optimized builds (`Release` / `RelWithDebInfo`) and use `-Og` for Debug testing.
