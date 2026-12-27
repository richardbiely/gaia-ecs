![gaia-ecs](docs/img/logo.png)

[![Version][badge.version]][version]
[![license][badge.license]][license]
[![language][badge.language]][language]
[![discord][badge.discord]][discord]
[![codacy][badge.codacy]][codacy]

[badge.version]: https://img.shields.io/github/v/release/richardbiely/gaia-ecs?style=for-the-badge
[badge.license]: https://img.shields.io/badge/license-MIT-blue?style=for-the-badge
[badge.language]: https://img.shields.io/badge/language-C%2B%2B17-yellow?style=for-the-badge&color=blue
[badge.discord]: https://img.shields.io/discord/1183706605108330516?style=for-the-badge&label=Discord
[badge.codacy]: https://img.shields.io/codacy/grade/bb28fa362fce4054bbaf7a6ba9aed140?style=for-the-badge
[![Documentation](https://img.shields.io/badge/docs-doxygen-blue?style=for-the-badge)](https://richardbiely.github.io/gaia-ecs/)

[version]: https://github.com/richardbiely/gaia-ecs/releases
[license]: https://en.wikipedia.org/wiki/MIT_License
[language]: https://en.wikipedia.org/wiki/C%2B%2B17
[discord]: https://discord.gg/wJjK72yze2
[codacy]: https://app.codacy.com/gh/richardbiely/gaia-ecs/dashboard?utm_source=gh&utm_medium=referral&utm_content=&utm_campaign=Badge_grade

**Gaia-ECS** is a fast, ergonomic C++17 ECS framework designed to be the option you can actually learn in an afternoon without reading a manual the size of a novel.
You get complex queries with relationship traversal, per-component AoS/SoA layouts, integrated serialization, and multithreading with job dependencies — all behind an API that stays out of your way.

***Highlights:***
* Clean, safe API — no boilerplate, no footguns
* Hybrid storage model — table storage for fast iteration, sparse storage for low-cost frequent modification
* Expressive queries: [relationships](#relationships), wildcards, hierarchy traversal (DFS/BFS), variables
* Per-component [AoS or SoA data layout](#data-layouts) with minimal code changes
* Integrated [compile-time](#compile-time-serialization) and [runtime](#runtime-serialization) serialization
* [Multithreading](#multithreading) with job dependencies, including [parallel ECS](#parallel-execution) iteration
* No external dependencies, no STL strings or containers
* [Single-header](#single-header) option — drop it in and go
* Compiles fast, runs on [all major compilers](https://github.com/richardbiely/gaia-ecs/actions), even in web browser thanks to [Emscripten](https://emscripten.org)

***Quality:***
* Thoroughly documented — both public API and internals
* Correctness ensured by thousands of [unit tests](#testing), in-code asserts, and sanitizers

NOTE: Due to its extensive use of acceleration structures and caching, this library is not a good fit for hardware with very limited memory resources (measured in MiBs or less). Micro-controllers, retro gaming consoles, and similar platforms should consider alternative solutions.

# Table of Contents

* [Introduction](#introduction)
  * [ECS](#ecs)
  * [Implementation](#implementation)
  * [Project structure](#project-structure)
* [Usage](#usage)
  * [Minimum requirements](#minimum-requirements)
  * [Basic operations](#basic-operations)
    * [Create or delete entity](#create-or-delete-entity)
    * [Add or remove component](#add-or-remove-component)
    * [Component presence](#component-presence)
    * [Component scope](#component-scope)
    * [Storage modes and non-fragmenting membership](#storage-modes-and-non-fragmenting-membership)
    * [Name entity](#name-entity)
    * [Component hooks](#component-hooks)
    * [Bulk editing](#bulk-editing)
    * [Set or get component value](#set-or-get-component-value)
    * [Singleton components](#singleton-components)
    * [Copy entity](#copy-entity)
    * [Entity cleanup](#entity-cleanup)
    * [Batched creation](#batched-creation)
    * [Entity lifespan](#entity-lifespan)
    * [Archetype lifespan](#archetype-lifespan)
  * [Data processing](#data-processing)
    * [Query](#query)
    * [Simple query](#simple-query)
    * [Query traversal](#query-traversal)
    * [Traversal order](#traversal-order)
    * [Query variables](#query-variables)
    * [Multi-variable queries](#multi-variable-queries)
    * [Query low-level API](#query-low-level-api)
    * [Query string](#query-string)
    * [Uncached query](#uncached-query)
    * [Query remarks](#query-remarks)
    * [Iteration](#iteration)
    * [Iterate ids](#iterate-ids)
    * [Constraints](#constraints)
    * [Change detection](#change-detection)
    * [Grouping](#grouping)
    * [Sorting](#sorting)
    * [Parallel execution](#parallel-execution)
  * [Relationships](#relationships)
    * [Relationship basics](#relationship-basics)
    * [Relations](#relations)
    * [Targets](#targets)
    * [Entity dependencies](#entity-dependencies)
    * [Combination constraints](#combination-constraints)
    * [Exclusivity](#exclusivity)
    * [Entity inheritance](#entity-inheritance)
    * [Component inheritance](#component-inheritance)
    * [Prefabs](#prefabs)
    * [Cleanup rules](#cleanup-rules)
    * [Hierarchies](#hierarchies)
  * [Shared data](#shared-data)
  * [Delayed execution](#delayed-execution)
    * [Command Merging rules](#command-merging-rules)
  * [Systems](#systems)
    * [System basics](#system-basics)
    * [System dependencies](#system-dependencies)
    * [Systems and jobs](#system-jobs)
    * [System callbacks and command buffers](#system-callbacks-and-command-buffers)
  * [Data layouts](#data-layouts)
  * [Serialization](#serialization)
    * [Compile-time serialization](#compile-time-serialization)
    * [Runtime serialization](#runtime-serialization)
    * [World serialization](#world-serialization)
  * [Runtime components](#runtime-components)
    * [Registration](#registration)
    * [Field metadata](#field-metadata)
    * [Typed runtime schemas](#typed-runtime-schemas)
    * [Schema manifests and validated edits](#schema-manifests-and-validated-edits)
    * [Nested structs and fixed arrays](#nested-structs-and-fixed-arrays)
    * [Opaque adapters](#opaque-adapters)
    * [Dynamic vectors](#dynamic-vectors)
    * [Enum and bitmask metadata](#enum-and-bitmask-metadata)
    * [Raw access and cursors](#raw-access-and-cursors)
    * [Data on runtime relationships](#data-on-runtime-relationships)
    * [Querying runtime components](#querying-runtime-components)
  * [Multithreading](#multithreading)
    * [Worlds, threads, and allocation arenas](#worlds-threads-and-allocation-arenas)
    * [Jobs](#jobs)
    * [Job dependencies](#job-dependencies)
    * [Priorities](#priorities)
    * [Threads](#threads)
    * [Running queries on your own threads](#running-queries-on-your-own-threads)
    * [Scheduler adapters](#scheduler-adapters)
    * [Migrating query jobs from 1.0.0](#migrating-query-jobs-from-100)
  * [Customization](#customization)
    * [Logging](#logging)
* [Requirements](#requirements)
  * [Compiler](#compiler)
  * [Dependencies](#dependencies)
* [Installation](#installation)
  * [CMake](#cmake)
    * [Project settings](#project-settings)
    * [Debug builds](#debug-builds)
    * [Sanitizers](#sanitizers)
    * [Single-header](#single-header)
  * [Conan](#conan)
* [Repository structure](#repository-structure)
  * [Examples](#examples)
  * [Benchmarks](#benchmarks)
  * [Profiling](#profiling)
  * [Testing](#testing)
  * [Documentation](#documentation)
    * [Agent skill](#agent-skill)
* [Future](#future)
* [Contributions](#contributions)
* [License](#license)

# Introduction

## ECS
[Entity-Component-System (ECS)](https://en.wikipedia.org/wiki/Entity_component_system) is an architectural pattern that organizes code around data rather than objects, following the principle of [composition over inheritance](https://en.wikipedia.org/wiki/Composition_over_inheritance).

Instead of modeling your program around real-world objects (car, house, human), you think in terms of the data needed to achieve a result. When moving something from A to B you don't care if it's a car or a plane — you only care about its position and velocity. This makes code easier to maintain, extend, and reason about, while also being more naturally suited to how modern hardware works.

Think of ECS as a database engine without [ACID](https://en.wikipedia.org/wiki/ACID) constraints — optimized for latency and throughput beyond what a general-purpose database could achieve, at the cost of data safety guarantees. Queries over entities are fast by design, and data locality is a first-class concern rather than an afterthought.

The three building blocks are:
* **Entity** — a unique id that represents an object in your world
* **Component** — a piece of data attached to an entity (position, velocity, health)
* **System** — logic that operates on all entities matching a given set of components

A vehicle is any entity with Position and Velocity. Add Driving and it's a car. Add Flying and it's a plane. The movement systems only care about the components they need — nothing else.

## Implementation
**Gaia-ECS** supports table storage and sparse storage for components. Table storage is implemented with archetypes: unique combinations of components are grouped into archetypes — think of them as [database tables](https://en.wikipedia.org/wiki/Table_(database)) where components are columns and entities are rows.

Each archetype is made up of chunks: fixed-size allocation blocks selected per archetype from a small set of size classes. Compact archetypes use small cache-friendly chunks, while wider dense archetypes can use larger chunks to reduce per-chunk iteration overhead. Components of the same type are laid out linearly within a chunk, minimizing heap allocations and keeping iteration cache-friendly.

The main strengths of this layout are fast iteration, predictable memory usage, and natural parallelism. The tradeoff is that adding or removing fragmenting ids requires moving data between archetypes — mitigated here by an archetype graph and support for batched component changes.

Gaia-ECS also supports selected component data living outside chunk columns when a different tradeoff is needed. That keeps the main archetype path optimized for dense iteration while still allowing more dynamic, optional, or less cache-sensitive data to use a different storage path.

Queries are compiled into bytecode and executed by an internal virtual machine, ensuring only the complexity your query actually needs is paid for.

Components are themselves entities with a `Component` tag attached. Treating components as first-class entities is what enables relationships and keeps the overall design orthogonal — the same mechanisms that handle entities handle components, without special cases.

## Project structure
The entire project is implemented inside gaia namespace. It is further split into multiple sub-projects each with a separate namespaces.
- `core` - core functionality, use by all other parts of the code
- `mem` - memory-related operations, memory allocators
- `cnt` - data containers
- `meta` - reflection framework
- `ser` - serialization framework
- `mt` - multithreading framework
- `ecs` - the ECS part of the project

The project has a dedicated `external` section that contains 3rd-party code. At present, it only includes a modified version of the [robin-hood](https://github.com/martinus/robin-hood-hashing) hash-map.

# Usage
## Minimum requirements

```cpp
#include <gaia.h>
```

The entire framework is placed in a namespace called **gaia**.
The ECS part of the library is found under **gaia::ecs** namespace.<br/>
In the code examples below we will assume we are inside gaia namespace.

## Basic operations
### Create or delete entity

Entity a unique "thing" in `ecs::World`. Creating an entity at runtime is as easy as calling `World::add`. Deleting is done via `World::del`. Once deleted, entity is no longer valid and if used with some APIs it is going to trigger a debug-mode assert. Verifying that an entity is valid can be done by calling `World::valid`.

```cpp
ecs::World w;
// Create a new entity
ecs::Entity e = w.add();
// Check if "e" is valid. Returns true.
bool isValid = w.valid(e); // true
// Delete the entity
w.del(e);
// Check if "e" is still valid. Return false.
isValid = w.valid(e); // false
```

It is also possible to attach entities to entities. This effectively means you are able to create your own components/tags at runtime.

```cpp
ecs::Entity player0 = w.add();
ecs::Entity player1 = w.add();
ecs::Entity player2 = w.add();
ecs::Entity teamA = w.add();
ecs::Entity teamB = w.add();
// Add player0 and player1 to teamA
w.add(player0, teamA);
w.add(player1, teamA);
// Add player2 to teamB
w.add(player2, teamB);
```

### Name entity

Each entity can be assigned a unique name. This is useful for debugging or entity lookup when entity id is not present for any reason.

```cpp
ecs::World w;
ecs::Entity e = w.add();

// Entity "e" named "my_unique_name".
// The string is copied and stored internally.
w.name(e, "my_unique_name");

// If you know the length of the string, you can provide it as well
w.name(e, "my_unique_name", 14);

// Non-owning util::str_view of the string used as entity name for entity "e"
auto name = w.name(e);
// returns: "my_unique_name"

// Entity identified by the string returned.
// In this case, "e_by_name" and "e" are equal.
ecs::Entity e_by_name = w.get("my_unique_name");

// The name can be unset by setting it to nullptr
w.name(e, nullptr);
auto unnamed = w.name(e);
// returns: empty util::str_view
```

If you already have a dedicated string storage it would be a waste to duplicate the memory. In this case you can use `World::name_raw` to name entities. It does NOT copy and does NOT store the string internally which means you are responsible for its lifetime. The pointer, contents, and length must stay stable while the raw name is registered. Otherwise, any time your storage tries to move or rewrite the string you have to unset the name before it happens and set it anew after the change is done.

```cpp
const char* pUserManagedString = ...;
w.name_raw(e, pUserManagedString);

// If you know the length, you can provide it
w.name_raw(e, pUserManagedString, userManagedStringLength);

// If the user-managed string pointer is not stable, you need to unset the name before the pointer changes location
w.name_raw(e, nullptr);
...
// ... the change of pointer happens
...
// After the user-managed string changed location and obtained a new pointer, you set the name again
w.name_raw(e, pUserManagedString);
```

Names and aliases must be shorter than `ecs::ComponentCacheItem::MaxNameLength` (256) characters. Debug builds assert on a longer one, whether you pass the length or let Gaia measure it. Release builds keep the first 256 characters of a longer measured name.

Hierarchical name lookup is also possible.
```cpp
auto europe = wld.add();
auto slovakia = wld.add();
auto bratislava = wld.add();

wld.child(slovakia, europe);
wld.child(bratislava, slovakia);

wld.name(europe, "europe");
wld.name(slovakia, "slovakia");
wld.name(bratislava, "bratislava");

auto e1 = wld.get("europe.slovakia"); // returns slovakia
auto e2 = wld.get("europe.slovakia.bratislava"); // returns bratislava
```

Hierarchical entity lookup follows direct `ChildOf` links and direct non-fragmenting `Parent` links. Use `ChildOf`
when the hierarchy should participate in archetype identity, and use `Parent` when you need non-fragmenting hierarchy
edges.

Character '.' (dot) is used as a separator in lookups. Therefore, an entity name or alias can never contain a dot,
whichever setter you call and whether you pass the length or not. To give an entity a dotted path, build the
hierarchy and name each step, for example with `World::module`.
```cpp
auto e = wld.add();
wld.name(e, "eur.ope"); // invalid name, the naming request is going to be ignored

auto ope = wld.module("eur.ope"); // entity "ope", a child of entity "eur"
auto same = wld.get("eur.ope");   // returns ope
```

### Names and lookup

`World::name` gives an entity its normal world [name](#name-entity). `World::alias` gives an entity one extra lookup name. `World::get` is the normal lookup entry point. It first tries ordinary entity names, including hierarchical paths such as `gameplay.render`, and then falls back to component lookup rules when the string does not name an entity directly.

Names and aliases are both unique lookup keys. A name is the entity’s canonical world name and participates in hierarchy. An alias is an extra flat lookup key that does not change the entity’s place in that hierarchy.

Components add a few extra naming helpers because they need more than one identity. A component symbol is the stable C++ identity, such as `gameplay_render::Position`. A component path is the scoped lookup name, such as `gameplay.render.Position`. A display name is the prettier label you would prefer to show in logs and tools.

Most code should just use `World::get`. Use a name when the entity should live in the normal world hierarchy. Use an alias when you want one extra flat lookup key without changing that hierarchy. Use a symbol when you need a stable component identity, for example in semantic JSON. Use a path when you want to refer to a component by its place in the ECS scope hierarchy. If a name does not resolve the way you expect, `World::resolve(out, name)` collects every entity the world naming rules can see for that string.

```cpp
namespace gameplay_render {
  struct Position {};
}

ecs::World w;

const ecs::Entity gameplay = w.add();
w.name(gameplay, "gameplay");

const ecs::Entity render = w.add();
w.name(render, "render");
w.child(render, gameplay);

const ecs::Entity player = w.add();
w.name(player, "player");
w.child(player, gameplay);
w.alias(player, "MainPlayer");

w.get("gameplay.player");
// player

w.get("MainPlayer");
// player

ecs::Entity positionComp = ecs::EntityBad;
w.scope(render, [&] {
  positionComp = w.add<gameplay_render::Position>().entity;
});

w.symbol(positionComp);
// "gameplay_render::Position"

w.path(positionComp);
// "gameplay.render.Position"

w.get("gameplay.render.Position");
// positionComp

w.get("Position");
// positionComp if "Position" is globally unique, otherwise the closest scoped match wins and ambiguous global short names do not resolve

w.alias(positionComp, "RenderPosition");
w.get("RenderPosition");
// positionComp
```

### Component scope

`World::scope(scope)` sets the current component scope and returns the previous one. `World::scope(scope, func)` does the same thing for the duration of one callable and restores the old scope afterwards.

`World::lookup_path(scopes)` sets an ordered list of lookup scopes used for unqualified component lookup. Each scope is searched like a temporary component scope: the scope first, then its parents. `World::lookup_path()` returns the current list.

The scope entity and its `ChildOf` ancestors should have names, because Gaia-ECS builds the scoped path from that entity hierarchy. New components registered while a scope is active use that scope to build their default path name.

For example, registering `Position` while the current component scope is the entity path `gameplay.render` gives the component the path name `gameplay.render.Position`.

Unqualified component lookup checks the active scope first, then walks up parent scopes, then searches each lookup-path scope in order while also walking up its parents, then falls back to global exact symbol lookup, global path lookup, global unique short-symbol lookup, and finally alias lookup. That means a lookup from `gameplay.render` can still find `gameplay.Position` when there is no closer match in `gameplay.render`, a lookup path such as `{tools, render}` can prefer `gameplay.tools.Device` before falling back to `gameplay.Device`, and a bare `"Position"` can resolve globally when that short symbol is unique.

String queries follow the same rules, but they capture the active scope and lookup path when the query expression is parsed. In practice that means `w.scope(render, [&] { q.add("Position"); });` or `w.lookup_path(scopes); q.add("Position");` resolve `Position` while `add(...)` runs, store the resulting component id in the query, and will not be rewritten later if the scope or component naming metadata changes. If a query uses a bare short name such as `"Position"`, that global fallback only works when the short symbol is unique.

Scoped component registration looks like this:

```cpp
namespace gameplay_types {
  struct Position {};
}

namespace render_types {
  struct Position {};
}

ecs::World w;

const ecs::Entity gameplay = w.add();
w.name(gameplay, "gameplay");

const ecs::Entity render = w.add();
w.name(render, "render");
w.child(render, gameplay);

w.scope(gameplay, [&] {
  w.add<gameplay_types::Position>();
  // the registered symbol is "gameplay_types::Position"
  // the scoped path is "gameplay.Position"

  w.scope(render, [&] {
    w.add<render_types::Position>();
    // the registered symbol is "render_types::Position"
    // the scoped path is "gameplay.render.Position"

    const auto renderLookup = w.get("Position");
    // the component entity registered under "gameplay.render.Position"
  });

  const auto gameplayLookup = w.get("Position");
  // the component entity registered under "gameplay.Position"
});
```

If you prefer creating named scopes directly from strings, `World::module(module_path)` creates or reuses the named `ChildOf` chain and returns the deepest scope entity. You can then pass that entity to `World::scope(...)` explicitly when you want to activate it.

```cpp
namespace gameplay_render {
  struct Position {};
  struct Velocity {};
}

ecs::World w;

const ecs::Entity renderModule = w.module("gameplay.render");

w.scope(renderModule, [&] {
  w.add<gameplay_render::Position>();
  w.add<gameplay_render::Velocity>();
});

const auto positionComp = w.get("Position");
// returns: the component entity registered under "gameplay.render.Position" in this example because the short name is unique

const auto velocityComp = w.get("gameplay.render.Velocity");
// returns: the component entity registered under "gameplay.render.Velocity"
```

`World::module(...)` only creates or finds the scope hierarchy. `World::scope(...)` is the step that makes registration and relative lookup happen inside that scope.

### Storage modes and non-fragmenting membership

Gaia-ECS provides two component storage modes:

- **Table storage** is the default. Internally, the payload is stored in an archetype chunk, providing fast sequential iteration. Its memory address can change when the entity moves between archetypes.
- **Sparse storage** stores the payload in a separate sparse store. It provides a stable memory address, but does not provide the sequential access of table storage.

Storage mode only determines where the payload lives. It does not determine whether the component id participates in archetype identity. A component using sparse storage still changes the entity's archetype when it is added or removed.

#### Selecting a storage mode

For a typed C++ component, the storage policy can be declared with `GAIA_STORAGE`:

```cpp
struct Cooldown {
  GAIA_STORAGE(Sparse);
  float value = 0.0f;
};

ecs::World w;
auto e = w.add();
w.add<Cooldown>(e);
auto cooldownValue = w.set<Cooldown>(e);
cooldownValue.value = 1.5f;
```

`GAIA_STORAGE(Table)` is the default and usually does not need to be written. A typed component's declared payload storage is authoritative for data-bearing structs: adding `ecs::Sparse` or `ecs::DontFragment` to a typed table payload such as `Position` does not change its storage. Empty tags are the exception. They can latch `ecs::DontFragment` after registration and before any instances exist. Runtime component descriptors can still select their storage mode before instances are attached.

#### Non-fragmenting membership

`ecs::DontFragment` controls archetype membership, not payload storage. It keeps the component id outside the entity's archetype, so adding or removing the component does not move the entity between archetypes.

Empty tags do not need `Sparse`. Declare `GAIA_STORAGE(DontFragment)`, or call `world.add(componentEntity, ecs::DontFragment)` immediately after registration and before any instances exist. Data-bearing AoS structs that should stay outside archetype identity declare `GAIA_STORAGE(DontFragment)` (sparse payload plus non-fragmenting membership) or `GAIA_STORAGE(Sparse)` plus a runtime `DontFragment` latch. Table payloads still require an archetype column, so a typed table data component cannot become non-fragmenting at runtime.

```cpp
struct Pending {
  GAIA_STORAGE(DontFragment);
};

struct Cooldown {
  GAIA_STORAGE(DontFragment);
  float value = 0.0f;
};

ecs::World w;
auto e = w.add();
w.add<Pending>(e);
w.add<Cooldown>(e);
auto cooldownValue = w.set<Cooldown>(e);
cooldownValue.value = 1.5f;
```

An empty tag without a compile-time declaration can still latch before instances exist:

```cpp
struct Pending {};

ecs::World w;
const auto& pending = w.add<Pending>();
w.add(pending.entity, ecs::DontFragment);
```

The resulting configurations are:

| Typed declaration and traits | Storage mode | Component id | Add/remove changes archetype |
|---|---|---|---|
| `GAIA_STORAGE(Table)` | `Table` | In archetype | Yes |
| `GAIA_STORAGE(Sparse)` | `Sparse` | In archetype | Yes |
| `GAIA_STORAGE(Sparse)` + `DontFragment` | `Sparse` | Outside archetype | No |
| `GAIA_STORAGE(DontFragment)` empty tag | `Table` (size 0) | Outside archetype | No |
| empty tag + runtime `DontFragment` before instances | `Table` (size 0) | Outside archetype | No |
| `GAIA_STORAGE(DontFragment)` AoS payload | `Sparse` | Outside archetype | No |

Data-bearing relationships use the same payload/membership split. When the payload type of an exact
`(relation, target)` pair uses sparse storage, Gaia keeps one separate sparse payload store for that exact pair. The
pair id still participates in the entity's archetype identity. This preserves normal relationship query matching
without putting the payload in a chunk column. For an `Exclusive` relation marked `DontFragment`, both pair
membership and its sparse payload stay outside the archetype, so changing the target does not move the source
entity.

Empty `Exclusive`+`DontFragment` ids such as `Parent` and `OnInstantiate` remain relation traits. They do not take the empty-tag membership path.

Rule of thumb:
- Keep hot, common, frequently iterated data in table storage.
- Use `Sparse` when the payload needs a stable address, but the component should still participate in archetype identity.
- Use `GAIA_STORAGE(DontFragment)` for empty optional markers and for typed optional AoS state such as cooldowns, temporary status effects, or runtime tool state.
- Queries whose required terms include a `DontFragment` id use entity-seed matching, same as other non-fragmenting ids. Queries that only exclude a `DontFragment` id still walk the table neighbor and apply per-entity filters. Adding the tag is cheap because the archetype does not change. Iterating or counting those tags is slower than iterating an archetype-resident empty tag. `count()`, `arr()`, typed `each()`, and `Iter& each()` all use the same filters, so `it.size()` and chunk views cover only matching rows. `changed()` on an empty `DontFragment` tag uses the same chunk-granular entity-order signal as other non-fragmenting ids.
- `GAIA_STORAGE(Sparse)` plus a runtime `DontFragment` latch is equivalent for data-bearing AoS payloads.
- Avoid sparse storage for components such as `Position` or `Velocity` that benefit from sequential table access, unless profiling justifies it.

Directly adding or removing an already-registered `DontFragment` component is safe during serial query iteration because the entity does not move to another archetype. If the active query filters on that component, later rows are matched against the current world state rather than a snapshot taken before iteration.

>**NOTE:<br/>**
Component layout and storage follow the same rules for ordinary components and relationship payloads. Table storage
supports AoS and SoA layouts. Sparse storage is intended for individually addressed payloads and supports only plain
AoS components. `GAIA_STORAGE(Sparse)`, `GAIA_STORAGE(DontFragment)`, and `ecs::Sparse` cannot be combined with a SoA layout.<br/>

>**NOTE:<br/>**
Runtime component storage and fragmentation traits must be set before the component has instances attached to entities. They do not override a typed data component's `GAIA_STORAGE` policy. Empty tags may still latch `ecs::DontFragment` before instances exist.<br/>

>**NOTE:<br/>**
Once a component is marked `ecs::Sparse` or `ecs::DontFragment`, it stays that way. Both entities carry the [ecs::Requires trait](#entity-dependencies).<br/>

### Component presence
Whether or not a certain component is associated with an entity can be checked in two different ways. Either via an instance of a World object or by the means of `Iter` which can be acquired when running [queries](#query).

```cpp
// Check if entity e has Velocity (via world).
const bool hasVelocity = w.has<Velocity>(e);
// Check if entity wheel is attached to the car
const bool hasWheel = w.has(car, wheel);
...

// Check if entities optionally have Position, or Velocity.
ecs::Query q = w.query().any<Position>().any<Velocity>(); 
q.each([&](ecs::Iter& it) {
  const bool hasPosition = it.has<Position>();
  const bool hasVelocity = it.has<Velocity>();
  ...
});
```

Providing entities is supported as well.

```cpp
auto p = w.add<Position>().entity;
auto v = w.add<Velocity>().entity;

// Check if entities optionally have Position, or Velocity.
ecs::Query q = w.query().any(p).any(v); 
q.each([&](ecs::Iter& it) {
  const bool hasPosition = it.has(p);
  const bool hasVelocity = it.has(v);
  ...
});
```

### Add or remove component

Components can be created using `World::add<T>` This function returns a descriptor of the object which is created and stored in the component cache. Each component is assigned one entity to uniquely identify it. You do not have to do this yourself, the framework performs this operation automatically behind the scenes any time you call some compile-time API where you interact with your structure. However, you can use this API to quickly fetch the component's entity if necessary.

```cpp
struct Position {
  float x, y, z;
};
const ecs::ComponentCacheItem& cci = w.add<Position>();
ecs::Entity position_entity = cci.entity;
```

Because components are entities as well, adding them is very similar to what we have seen previously.

```cpp
struct Position {
  float x, y, z;
};
struct Velocity {
  float x, y, z;
};

ecs::World w;

// Create an entity with Position and Velocity.
ecs::Entity e = w.add();
w.add<Position>(e, {0, 100, 0});
w.add<Velocity>(e, {0, 0, 1});

// Remove Velocity from the entity.
w.del<Velocity>(e);
```

This also means the code above could be rewritten as following:

```cpp
// Create Position and Velocity entities
ecs::Entity position = w.add<Position>().entity;
ecs::Entity velocity = w.add<Velocity>().entity;

// Create an entity with Position and Velocity.
ecs::Entity e = w.add();
w.add(e, position, Position{0, 100, 0});
w.add(e, velocity, Velocity{0, 0, 1});

// Remove Velocity from the entity.
w.del(e, velocity);
```

When adding components following restrictions apply:
* There can be at most 32 ids in an entity's archetype (components, tags and relationships stored in archetype chunks). Components marked with `ecs::DontFragment` and stored outside archetypes do not consume these slots. If you need more archetype-resident ids you can merge some of your components, or rethink the strategy because too many fragmenting ids usually implies design issues (e.g. object-oriented thinking or mirroring real-life abstractions too directly in ECS).
* Maximum size of a registered component type is currently 4095 bytes. This limit comes from the component metadata and chunk layout used internally. If this is not enough for you, store a pointer or handle to data that lives outside ECS. Note, this limit is still enforced today even for components that use sparse storage.
* [SoA](#data-layouts) components can have at most 4 members, each member can be at most 255 bytes long, and members cannot be C-style arrays (wrap fixed-size arrays in a trivially copyable struct instead).
* Components must be default-constructible (either the default constructor is present or you provide one yourself). If your component contains members that are not default-constructible (e.g. from a 3rd party library that is beyond your control), you need to work this around. You will need to store a pointer, or come up with different means of accessing this data.
* Implicit registration only creates the default component form. If a component needs non-default traits such as `ecs::Sparse`
or `ecs::DontFragment`, register it explicitly first and then apply the trait to the component entity. Implicit registration
can also be disabled entirely with `GAIA_ECS_AUTO_COMPONENT_REGISTRATION`.

Runtime-defined components are covered separately in [Runtime components](#runtime-components).

### Component hooks

It is possible to register add/del/set hooks for components. When a given component is added to an entity, deleted from it, or the value is set the hook triggers. This comes handy for debugging, or when specific logic is needed for a given component.
Component hooks are unique. Each component can have at most one add hook, and one delete hook.

```cpp
ecs::World w;
const ecs::ComponentCacheItem& pos_item = w.add<Position>();
ecs::ComponentCache::hooks(pos_item).func_add = [](const ecs::World& w, const ecs::ComponentCacheItem& cci, ecs::Entity src) {
  // Position component added to entity "src"
  // ...
};

ecs::Entity e = w.add();
// The add hook will trigger
w.add<Position>(e);
```

Hooks can easily be removed:
```cpp
const ecs::ComponentCacheItem& pos_item = w.add<Position>();
ecs::ComponentCache::hooks(pos_item).func_add = nullptr;

ecs::Entity e = w.add();
// The add hook will not be triggered because we removed the hook
w.add<Position>(e);
```

It is also possible to set up a "set" hook. For explicit setter APIs such as `w.set<T>(e) = ...` and `w.acc_mut(e).set<T>(...)`, the hook runs after the new value has been written back.

```cpp
ecs::World w;
const ecs::ComponentCacheItem& pos_item = w.add<Position>();
ecs::ComponentCache::hooks(pos_item).func_set = [](const ecs::World& w, const ecs::ComponentRecord& rec, Chunk& chunk) {
  // Position component value has been updated
  // ...
};

ecs::Entity e = w.add();
w.add<Position>(e); // Don't trigger the set hook, yet
w.set<Position>(e) = {}; // Trigger the set hook
w.acc_mut(e).set<Position>({}); // Trigger the set hook
w.acc_mut(e).sset<Position>({}); // Don't trigger the set hook
```

Unlike *add* and *del* hooks, *set* hooks will not tell you what entity the hook triggered for. This is because any write access is done for the entire chunk, not just one of its entities. If one-entity behavior is required, the best thing you can do is moving your entity to a separate archetype (e.g. by adding some unique tag component to it).

Hooks can be disabled by defining GAIA_ENABLE_HOOKS 0. Add and del hooks are controled by GAIA_ENABLE_ADD_DEL_HOOKS, set hooks by GAIA_ENABLE_SET_HOOKS. They are all enabled by default.

### Observers

Observers are a mechanism that allows you to register to certain events and listen to them triggering. Similar to hooks, you can listen to add, del or set events. However, unlike hooks there can be any number of these per given component or entity.

Observers can be looked at as a reactive alternative to systems. They allow different parts of the application to react to something happening immediately.

The feature can be enabled by defining `GAIA_OBSERVERS_ENABLED 1`, and is enabled by default.

Under the hood they use the query engine, just like systems. Systems are meant to be used as a regular part of the frame. Observers are event reactions. Their cost is less predictable because events may be rare, happen in bursts, or not happen in a frame at all. If the same work needs to run predictably every frame, use a system instead.

Because observers are query-backed, query shaping helpers such as `depth_order(...)` can be used on them as well when you want cached top-down breadth-first iteration over fragmenting hierarchies like `ChildOf`.

Observers also expose the same query cache controls as plain queries. By default an observer keeps cached query state locally. Use `scope(ecs::QueryCacheScope::Shared)` only when many identical observer query shapes are rebuilt and you want them to reuse one shared cache entry. Use `kind(ecs::QueryCacheKind::None)` only for special cases where you explicitly do not want observer query caches.

Observer events currently mean:
* `OnAdd` - observe the query's add-side event. A negative term maps removal of its excluded id to this event
* `OnDel` - observe the query's delete-side event. A negative term maps addition of its excluded id to this event
* `OnSet` - a value of an already present component was explicitly written

Use `.monitor()` when the callback must run only when the complete query changes from
unmatched to matched or from matched to unmatched. The callback reads the actual
transition from `it.event()`: `OnAdd` means the entity entered the result and `OnDel`
means it left. Monitoring observers evaluate membership before and after a relevant
structural change, so they cost more than ordinary event observers. Monitor `OnDel`
reports that an entity stopped matching after a change. When the entity itself was
deleted, read its id through `it.view<ecs::Entity>()` because its component payloads
are no longer available. To inspect an owned component before removal, use a direct
`OnDel` observer or the component's `ComponentCache::hooks(item).func_del` hook.

```cpp
w.observer()
  .monitor()
  .all<Position>()
  .no<Frozen>()
  .on_each([](ecs::Iter& it) {
    if (it.event() == ecs::ObserverEvent::OnAdd) {
      // The entity now matches both terms.
    } else {
      // The entity no longer matches both terms.
    }
  });
```

`OnSet` is triggered by APIs such as `set<T>(entity)`, `set<T>(entity, object)`, `acc_mut(entity).set<T>(...)`,
`modify<T, true>(entity)`, and `modify<T, true>(entity, object)`.
It is not triggered by `sset(...)`, `modify<T, false>(...)`, or by the initial `add<T>(entity, value)` that creates
the component.

`set<T>(entity)` uses a write-back proxy, so `OnSet` is emitted after the full expression or scope writes the final value back.

Mutable query and observer callbacks follow the same rule. When a callback writes through `Position&` or `it.view_mut<Position>()`,
`OnSet` is emitted after the callback returns, not in the middle of the callback.

Following is an observer that generates an OnAdd event every time some entity is added Position and Velocity.

```cpp
ecs::World w;
w.observer()
  .event(ObserverEvent::OnAdd)
  .all<Position>()
  .all<Velocity>()
  .on_each([&](ecs::Iter& it) {
    // Called for each entity that has Position and Velocity added
    // ...
});

ecs::Entity e = w.add();
// Observer will not trigger yet, only Position is added.
w.add<Position>(e);
// Observer will trigger for the entity "e" now, because both Position and Velocity were added to it
w.add<Velocity>(e);

// Does not the observer for e1 when creating a copy. To do so, use copy_ext,
ecs::Entity e1 = w.copy(e);

// Triggers the observer for e2 because a new entity was created that is a copy of "e", and has both Position and Velocity added.
ecs::Entity e2 = w.copy_ext(e);

// Creates 1000 observer-visible copies of "e".
w.copy_ext_n(e, 1000);
w.copy_ext_n(e, 1000, [](ecs::Entity newEntity) {
  // Do something with the new entity
  // ...
});
w.copy_ext_n(e, 1000, [](ecs::CopyIter& it) {
  auto entityView = it.view<ecs::Entity>();
  // You can also access the view of components attached to the copied entities
  auto someView = it.view<SomeComponent>();
  GAIA_EACH(it) {
    // Do something with the new entities
    // ...
  }
});

// Prepare a new entity "e3".
ecs::Entity e3 = w.add();
// We want to add Position and Velocity to "e3". Our observer won't triggered yet because changes are not committed.
ecs::EntityBuilder builder = w.build(e3);
builder
  .add<Velocity>()
  .add<Position>();
// Commit changes. The observer will triggers now.
builder.commit();
```

Listening to removal of entities looks similar:
```cpp
w.observer() //
  .event(ecs::ObserverEvent::OnDel)
  .no<Position>()
  .no<Acceleration>()
  .on_each([&cnt, &isDel](ecs::Iter& it) {
    // Called for each entity that has Position and Velocity removed from it
    // ...
  });

// Observer will not trigger yet, on Position was removed.
w.del<Position>(e);
// Observer will trigger for the entity "e" now, because both Position and Velocity were removed from it
w.del<Velocity>(e);
```

Listening to value changes uses `OnSet`:
```cpp
uint32_t hits = 0;

w.observer()
  .event(ecs::ObserverEvent::OnSet)
  .all<Position>()
  .on_each([&](ecs::Entity entity, const Position& pos) {
    ++hits;
    (void)entity;
    (void)pos;
  });

ecs::Entity e = w.add();
w.add<Position>(e, {1.0f, 2.0f, 3.0f});
// No OnSet yet. This was the initial add.

w.set<Position>(e) = {4.0f, 5.0f, 6.0f};
// OnSet triggered once.

w.acc_mut(e).sset<Position>({7.0f, 8.0f, 9.0f});
// Still one hit. sset is silent.

w.modify<Position, true>(e);
// OnSet triggered again.

w.query().all<Position&>().each([&](Position& pos) {
  // Still no new hit here. Query writes are deferred until the callback returns.
  pos = {10.0f, 11.0f, 12.0f};
});
// OnSet triggered again after the callback completed.
// For query writes, OnSet is delivered once per modified matching entity.
```

#### Observers for relation pairs

Observers also work with relation pairs. Use them when a relation change should run code right away. The callback is normal user code. It can update a store, rebuild an index, notify gameplay code, or save work for a later pass.

Finish the observer callback before calling `update()` or `frame_cleanup()`. Debug builds assert this contract because deferred cleanup must not invalidate the mutation that triggered the observer.

Use a wildcard target when every target of a relation should trigger the same code:

```cpp
const ecs::Entity HomeOf = w.add();

w.observer()
  .event(ecs::ObserverEvent::OnAdd)
  .all(ecs::Pair(HomeOf, ecs::All))
  .on_each([&](ecs::Iter& it) {
    // A source entity gained a HomeOf relation to some target.
    // Update derived data here, or record work for a later system.
  });
```

Use `OnDel` for removals:

```cpp
w.observer()
  .event(ecs::ObserverEvent::OnDel)
  .all(ecs::Pair(HomeOf, ecs::All))
  .on_each([&](ecs::Iter& it) {
    // A source entity lost a HomeOf relation.
  });
```

Use an exact pair when only one target matters:

```cpp
w.observer()
  .event(ecs::ObserverEvent::OnAdd)
  .all(ecs::Pair(HomeOf, specificHome))
  .on_each([&](ecs::Iter& it) {
    // React only to HomeOf(specificHome).
  });
```

Changing a relation target is structural (changes the entity shape). Replacing `(HomeOf, A)` with `(HomeOf, B)` triggers `OnDel` for the old pair and `OnAdd` for the new pair. It does not trigger `OnSet`.

If a relation pair carries a payload, writing that existing payload can trigger `OnSet`. Exact pairs and wildcard pairs such as `(HomeOf, *)`, `(*, target)`, or `(*, *)` can observe those value writes.

Wildcard pair observers can match more changes than exact-pair observers. Their cost depends on how often those changes happen, which is normal for event reactions.

### Bulk editing

Adding an entity to entity means it becomes a part of a new archetype. Like mentioned [previously](#implementation), becoming a part of a new archetype means that all data associated with the entity needs to be moved to a new place. The more ids in the archetype the slower the move (empty components/tags are an exception because they do not carry any data). For this reason it is not advised to perform large number of separate additions / removals per frame.

Instead, when adding or removing multiple entities/components at once it is more efficient doing it via bulk operations. This way only one archetype movement is performed in total rather than one per added/removed entity.

```cpp
ecs::World w;

// Create an entity with Position. This is one archetype movement.
ecs::Entity e = w.add();
w.add<Position>();

// Add and remove multiple components. 
// This does one archetype movement rather than 6 compared to doing these operations separate.
w.build(e)
 // add Velocity to entity e
 .add<Velocity>()
 // remove Position from entity e
 .del<Position>()
 // add Rotation to entity e
 .add<Rotation>()
 // set a name for the entity if desired
 .name("MyEntity);
```

It is also possible to manually commit all changes by calling `ecs::EntityBuilder::commit`. This is useful in scenarios where you have some branching and do not want to duplicate your code for both branches or simply need to add/remove components based on some complex logic.

```cpp
ecs::EntityBuilder builder = w.build(e);
builder
  .add<Velocity>()
  .del<Position>();
if (some_condition) {
  builder.add<Rotation>();
}
builder.commit();
```

>**NOTE:**<br/>Once `ecs::EntityBuilder::commit` is called (either manually or internally when the builder's destructor is invoked) the contents of builder are returned to its default state.

### Set or get component value

```cpp
// Change Velocity's value.
w.set<Velocity>(e) = {0, 0, 2};
// Same shape as above but silent: no world-version update, no hooks, no OnSet observers.
w.sset<Velocity>(e) = {4, 2, 0};
```

`w.set<T>(entity)` returns a write-back proxy. The current value is copied out, you mutate the proxy, and the new value is written
back at the end of the full expression or scope.

```cpp
w.add<Position>(e, {1, 2, 3});

{
  auto pos = w.set<Position>(e);
  pos.x = 10;
  pos.y = 20;
  pos.z = 30;

  // The write-back did not happen yet.
  const auto& current = w.get<Position>(e);
  // current is still {1, 2, 3}
}

// The proxy went out of scope, so the new value is now stored.
const auto& updated = w.get<Position>(e);
// updated is {10, 20, 30}
```

If you need the write to happen immediately, use `acc_mut(entity).set<T>(...)` instead of `w.set<T>(entity)`.
For runtime object/component entities, the immediate form is `acc_mut(entity).set<T>(object, value)`.
Typed entity accessors also support `GAIA_STORAGE(Sparse)` and `GAIA_STORAGE(DontFragment)` payloads:
`acc(entity).get<T>()` reads their sparse storage, and `acc_mut(entity).set<T>(value)` writes immediately,
updates changed-query tracking, and emits `OnSet` after the write. `mut<T>()`, `smut<T>()`, and `sset<T>(value)`
remain silent, matching the component-ID accessor overloads.

When setting multiple component values at once it is more efficient doing it via chaining:

```cpp
w.acc_mut(e)
// Change Velocity's value on entity "e"
  .set<Velocity>({0, 0, 2})
// Change Position's value on entity "e"
  .set<Position>({0, 100, 0})
// Change...
  .set...;
```

Similar to `ecs::EntityBuilder::build` you can also use the setter object in scenarios with complex logic.

```cpp
ecs::ComponentSetter setter = w.acc_mut(e);
setter.set<Velocity>({0, 0, 2});
if (some_condition)
  setter.set<Position>({0, 100, 0});
setter.set<Something>({ ... }).set<Else>({ ... });

// You can also retrieve a reference to data (for AoS) or the data accessor (for SoA)
auto& vel = setter.mut<Velocity>();
auto& pos = setter.mut<Position>();
```

The setter object supports the same immediate object-based form:

```cpp
ecs::Entity runtimePos = w.add<Position>().entity;
w.add(e, runtimePos, Position{1, 2, 3});

ecs::ComponentSetter setter = w.acc_mut(e);
setter.set<Position>(runtimePos, Position{10, 20, 30});
```

`setter.mut<T>()` and `w.mut<T>(e)` are silent raw write paths. If you use them and want hooks or `OnSet`, call
`w.modify<T, true>(e)` after finishing the write.

The same pattern applies to object-based writes:

```cpp
ecs::Entity runtimePos = w.add<Position>().entity;
w.add(e, runtimePos, Position{1, 2, 3});

auto& pos = w.mut<Position>(e, runtimePos);
pos.x = 10;
pos.y = 20;
pos.z = 30;
w.modify<Position, true>(e, runtimePos);
```

Use the write path that matches the behavior you want:
* `set<T>(entity)` - writes back on scope/full-expression end and then triggers set hooks and `OnSet`
* `set<T>(entity, object)` - same as above for a specific runtime object/component entity
* `acc_mut(entity).set<T>(...)` - writes immediately and triggers set hooks and `OnSet`
* `acc_mut(entity).set<T>(object, value)` - immediate object-based write with set hooks and `OnSet`
* `sset<T>(entity)` / `mut<T>(entity)` - silent write paths, no hooks, no `OnSet`
* `sset<T>(entity, object)` / `mut<T>(entity, object)` - silent object-based write paths. Pair them with `modify<T, true>(entity, object)` when you want set side effects.

Components up to 8 bytes (including) are returned by value. Bigger components are returned by const reference.

```cpp
// Read Velocity's value. As shown above Velocity is 12 bytes in size.
// Therefore, it is returned by const reference.
const auto& velRef = w.get<Velocity>(e);
// However, it is easy to store a copy.
auto velCopy = w.get<Velocity>(e);
```

Both read and write operations are also accessible via views. Check the [iteration](#iteration) sections to see how.

### Singleton components

A singleton component is a regular component attached to its own component entity. Use `World::singleton()` for read-only access and `World::singleton_mut()` for mutations without looking up the component entity manually.

```cpp
struct GameTime {
  float dt;
  float total;
};

ecs::World w;
w.singleton_mut().add<GameTime>({0.016f, 0.0f});

if (w.singleton().has<GameTime>()) {
  const auto& time = w.singleton().get<GameTime>();
  w.singleton_mut().set<GameTime>() = {0.016f, time.total + 0.016f};
}

// Silent mutation followed by explicit notification
w.singleton_mut().mut<GameTime>().dt = 0.032f;
w.singleton_mut().modify<GameTime, true>();

// Share the singleton with a query through its component entity
auto q = w.query()
  .all<Position&>()
  .all<GameTime>(ecs::QueryTermOptions{}.src(w.singleton_mut().entity<GameTime>()));

w.singleton_mut().del<GameTime>();
```

### Copy entity

A copy of another entity can be easily created.

```cpp
// Create an entity with Position and Velocity.
ecs::Entity e = w.add();
w.add(e, position, Position{0, 100, 0});
w.add(e, velocity, Velocity{0, 0, 1});

// Make a copy of "e". Component values on the copied entity will match the source.
// Value of Position on "e2" will be {0, 100, 0}.
// Value of Velocity on "e2" will be {0, 0, 1}.
ecs::Entity e2 = w.copy(e);
```

`copy`, `copy_n`, `copy_ext`, and `copy_ext_n` clone into new ordinary entities. An exact pair record can be the source. The destination receives the pair's components, sparse payloads, and non-fragmenting relation pairs, but not the pair identity.

### Entity cleanup

Anything attached to an entity can be easily removed using `World::clear`. This is useful when you need to quickly reset your entity and still want to keep your Entity's id (deleting the entity would mean that as some point it could be recycled and its id could be used by some newly created entity).

```cpp
ecs::Entity e = w.add();
ecs::Entity something = w.add();
// Add a Position component to our entity
w.add<Position>(e, {0, 100, 0});
// Add the "something" entity to our entity
w.add(e, something);
// Remove anything attached to out entity
w.clear(e);

bool hasPosition = w.has<Position>(e); // false
bool hasSomething = w.has(e, something); // false
```

### Batched creation

Another way to create entities is by creating many of them at once. This is more performant than creating entities one by one.

```cpp
// Create 1000 empty entities
w.add(1000);
w.add(1000, [](Entity newEntity) {
  // Do something with the new entity
  // ...
})

// Create an entity with Position and Velocity.
ecs::Entity e = w.add();
w.add(e, position, Position{0, 100, 0});
w.add(e, velocity, Velocity{0, 0, 1});

// Create 1000 more entities like "e".
// Table component values are not copied. Non-fragmenting ids (DontFragment tags,
// DontFragment payloads, and relation pairs such as ChildOf) are copied.
// Fragmenting sparse ids receive a default payload. Names are not copied.
w.add_n(e, 1000);
w.add_n(e, 1000, [](Entity newEntity) {
  // Do something with the new entity
  // ...
});

// Create 1000 more entities like "e".
// Their component values are going to be the same as "e".
w.copy_n(e, 1000);
w.copy_n(e, 1000, [](Entity newEntity) {
  // Do something with the new entity
  // ...
});
w.copy_n(e, 1000, [](ecs::CopyIter& it) {
  auto entityView = it.view<ecs::Entity>();
  // You can also access the view of components attached to the entity
  auto someView = it.view<SomeComponent>();
  GAIA_EACH(it) {
    // Do something with the new entities
    // ...
  }
});

// Same as copy_n, but observers are notified for the copied ids and entities.
w.copy_ext_n(e, 1000);
w.copy_ext_n(e, 1000, [](ecs::CopyIter& it) {
  auto entityView = it.view<ecs::Entity>();
  // You can also access the view of components attached to the copied entities
  auto someView = it.view<SomeComponent>();
  GAIA_EACH(it) {
    // Do something with the new entities
    // ...
  }
});
```

For single-entity batch creation (`add_n`, `copy_n`, `copy_ext_n`, and single-node prefab `instantiate_n`), Gaia-ECS materializes components and any parent relation first, invokes the user callback per chunk batch, and then fires add hooks and `OnAdd` observers so callback writes are visible to observers (for non-prefab parented `instantiate_n`, `Parent` observers run before the callback as part of parent attachment). For multi-node prefabs with child subtrees, `instantiate_n` instantiates and notifies each node and links child hierarchy relations before invoking the root callback so `find_prefab_instance()` observes the complete subtree.

### Entity lifespan

Every entity in the world is reference counted. When an entity is created, the value of this counter is 1. When `ecs::World::del` is called the value of this counter is decremented. When it reaches zero, the entity is deleted. However, the lifetime of entities can be extended. Calling `ecs::World::del` any number of times on the same entity is safe because the reference counter is decremented only on the first attempt. Any further attempts are ignored.

#### SafeEntity
`ecs::SafeEntity` is a wrapper above `ecs::Entity` that makes sure that an entity stays alive until the last `ecs::SafeEntity` referencing the entity goes out of scope. When the wrapper is instantiated it increments the entity's reference counter by 1. When it goes out of scope it decrements the counter by 1. In terms of functionality, this is reminiscent of a C++ smart pointer, std::shared_ptr.

```cpp
ecs::World w;
// Create an entity. Its reference counter is 1.
ecs::Entity player = w.add();
{
  // Make sure the entity survives so long playerSafe exists. Reference counter is incremented to 2.
  auto playerSafe = ecs::SafeEntity(w, player);

  // Try to delete the player entity. The reference counter is decremented to 1.
  // It is not zero and therefore the entity player is not deleted.
  w.del(player);
  bool isValid = w.valid(player); // true
  // We can try deleting the entity again but the request is ignored this time.
  // Calling del on an entity decrements the reference counter only once. Further
  // calls are dropped. Hence, the reference counter remains 1.
  w.del(player);
  isValid = w.valid(player); // true
}

// Here, playerSafe is out of scope. Reference counter is decremented to 0.
// Internally, w.del(player) is called.
// ... it's not safe to use player at this point anymore.
bool isValid = w.valid(player); // false
```

A [cleanup rule](#cleanup-rules) that deletes the entity along with something else, such as its `ChildOf` parent, deletes its components even while an `ecs::SafeEntity` references it. The entity is no longer valid, but its record stays reserved until the last `ecs::SafeEntity` goes out of scope, so the wrapper never touches a recycled entity.

An `ecs::SafeEntity` on a pair also holds its relation and its target. A pair id names its endpoints by id only, so the pair can only stay valid while both endpoints do, and while their ids cannot name anything else.

```cpp
ecs::World w;
ecs::Entity likes = w.add();
ecs::Entity apples = w.add();
ecs::Entity player = w.add();
w.add(player, ecs::Pair(likes, apples));
{
  auto pairSafe = ecs::SafeEntity(w, ecs::Pair(likes, apples));
  // Deleting an endpoint waits for pairSafe, the same way deleting the pair would.
  w.del(likes);
  bool isValid = w.valid(likes); // true
  bool hasPair = w.has(player, ecs::Pair(likes, apples)); // true
}
// pairSafe released its references. likes is deleted, and the pair with it.
bool isValid = w.valid(likes); // false
```

A cleanup rule that deletes an endpoint deletes the pair as well, removing it from every entity that has it. As with an entity, the endpoint's and the pair's records stay reserved until the last `ecs::SafeEntity` goes out of scope, so no new entity reusing the endpoint's id can match the old pair.

Just like an entity holding an `ecs::SafeEntity` on itself, an entity holding an `ecs::SafeEntity` on a pair that names it keeps itself alive against `del()`. Only a cleanup rule, or releasing the handle, deletes it.

`ecs::SafeEntity` can live inside a component. Cleaning up or destroying the world drops such references without deleting anything. When destroying such a component releases the last reference, for example because its entity is deleted or the component is removed, the entity it held is deleted once the operation that destroyed the component is done: right after the outermost `del()` returns, otherwise at the next `update()`. The same applies to a reference released inside query iteration.

Saving a world does not save `ecs::SafeEntity` references. A handle stored in a component loads empty. After loading, an entity can be deleted normally whatever held it before, an entity whose deletion waited for handles loads as a live entity, and one a cleanup rule already deleted finishes deleting at the next `update()`. An `ecs::SafeEntity` held outside the world must go out of scope before the world is loaded into (`World::load()`), cleaned up, or destroyed. Unlike `ecs::WeakEntity`, it is not tracked, so it cannot be reset and would release a reference on whatever entity later reuses its id, or on a world that no longer exists.

ecs::SafeEntity is fully compatible with ecs::Entity and can be used just like it in all scenarios.

```cpp
ecs::World w;
ecs::Entity player = w.add();
auto playerSafe = ecs::SafeEntity(w, player);
// Add a Position component to playerSafe (player)
w.add<Position>(playerSafe);
// w.add<Position>(player) <-- this would do the same thing
```

#### WeakEntity
`ecs::WeakEntity` is a wrapper above `ecs::Entity` that makes sure that when the entity it references is deleted, it automatically starts acting as `ecs::EntityBad`. In terms of functionality, this is reminiscent of a C++ smart pointer, std::weak_ptr.

`ecs::WeakEntity` is fully compatible with `ecs::Entity` and can be used just like it in all scenarios. As a result, you have to keep in mind that it can become invalid at any point.

```cpp
ecs::World w;
// Create an entity. Its reference counter is 1.
ecs::Entity player = w.add();

// Create a "weak reference" to the entity player
auto playerSafe = ecs::WeakEntity(w, player);

// Add a Position component to playerSafe (player)
w.add<Position>(playerSafe);
// w.add<Position>(player) <-- this would do the same thing

// Calling del decrements the reference count of entity by 1. In this case, the reference counter
// becomes 0 and therefore the entity is deleted.
// Our playerSafe automatically becomes EntityBad.
w.del(player);

bool isValid;
isValid = w.valid(player); // false
isValid = w.valid(playerSafe); // false
```

Technically, `ecs::WeakEntity` is almost the same thing as `ecs::Entity` with one nuance difference. Because entity ids are recycled, in theory, `ecs::Entity` left lying around somewhere could end up being multiple different things over time. This is not an issue with `ecs::WeakEntity` because the moment the entity linked with it gets deleted, it is reset to `ecs::EntityBad`.

This is an edge-case scenario, unlikely to happen even, but should you ever need it `ecs::WeakEntity` is there to help. If you decided to change the amount of bits allocated to `Entity::gen` to a lower number you will increase the likelihood of double-recycling happening and increase usefulness of `ecs::WeakEntity`.

A more useful use case, however, would be if you need an entity identifier that gets automatically reset when the entity gets deleted without any setup necessary from your end. Certain situations can be complex and using `ecs::WeakEntity` just might be the one way for you to address them.

`ecs::WeakEntity` can live inside a component, including a component that references its own entity. Deleting that entity destroys the component and resets every other `ecs::WeakEntity` pointing at it in the same step.

Cleaning up or destroying the world resets every `ecs::WeakEntity` that points into it, including ones held outside the world, so none of them can later match a recycled entity.

### Archetype lifespan

Once all entities of given archetype are deleted (and as a result all chunks in the archetypes are empty), the archetype stays alive for another 127 ticks of `ecs::World::update`. However, there might be cases where this behavior is insufficient. Maybe you want the archetype deleted faster, or you want to keep it around forever.

For instance, you might often end up deleting all entities of a given archetype only to create new ones seconds later. In this case, keeping the archetype around can have several performance benefits:
1) no need to recreate the archetype
2) no need to rematch queries with the archetype

```cpp
ecs::World w;
ecs::Entity player0 = w.add(); // player0 belongs to archetype A
ecs::Entity teamA = w.add(); // teamA belongs to archetype A

// Player0 becomes a part of archetype B.
w.add(player0, teamA);
// Archetype B is never going to be deleted.
w.set_max_lifespan(player0, 0);
// Archetype B is going to be deleted after 20 ticks of ecs::World::update.
w.set_max_lifespan(player0, 20);
// Reset maximum lifespan of the archetype B belongs to to the world's default.
w.set_max_lifespan(player0);
```

Note, if the entity that changed an archetype’s lifespan moves to a new archetype, the new archetype’s lifespan will not be updated.

```cpp
ecs::World w;
ecs::Entity player0 = w.add(); // player0 belongs to archetype A
ecs::Entity teamA = w.add(); // teamA belongs to archetype A

// Player0 becomes a part of archetype B.
w.add(player0, teamA);
// Maximum lifespan of archetype B changed to 20.
w.set_max_lifespan(player0, 20);

// Player0 becomes a part of archetype A again. Lifespan of B is still 20, lifespan of A is default.
w.del(player0, team1); 
```

In case you want to affect an archetype directly without abstracting it away you can retrieve it via the entity's container returned by World::fetch() function:
```cpp
EntityContainer& ec = w.fetch(player0);
// Maximum lifespan of archetype the player0 entity belongs to changed to 50.
ec.pArchetype->set_max_lifespan(50);
```

New archetypes start with the world's default lifespan, 127 ticks unless you change it. Change it once when entities keep moving between a bounded set of archetypes, so that each one is created only once. Archetypes that already exist keep their lifespan, and `ecs::World::cleanup` keeps the setting.

```cpp
ecs::World w;
// Archetypes created from now on stay, however often they empty.
w.set_default_max_lifespan(0);
```

Deletion outweighs the lifespan. An archetype goes once its rows are deleted by a cleanup rule, or once it is left empty because an entity among its ids was deleted, even when it was meant to stay. Nothing can use it again.

## Data processing
### Query
For querying data you can use a Query. It can help you find all entities, components, or chunks matching a list of conditions and constraints and iterate them or return them as an array. You can also use them to quickly check if any entities satisfying your requirements exist or calculate how many of them there are.

By default, `ecs::Query` keeps cached query state locally in the query object. If you want identical query shapes to reuse one shared cache entry across the world, opt into `QueryCacheScope::Shared`.

Queries can also carry a user-owned context pointer. Gaia-ECS does not allocate, copy, or destroy this data; it only stores the pointer on the query object and exposes it to iterator-style callbacks through `ecs::Iter::ctx()`. The pointer is not part of query identity, does not affect matching, and does not invalidate cached query state. Shared-cache queries with the same shape can still keep different context pointers.

```cpp
struct MoveSettings {
  float dt;
};

MoveSettings settings{1.0f / 60.0f};

ecs::Query q = w.query()
  .ctx(&settings)
  .all<Position&>()
  .all<Velocity>();

q.each([](ecs::Iter& it) {
  auto* settings = static_cast<MoveSettings*>(it.ctx());
  auto pos = it.view_mut<Position>();
  auto vel = it.view<Velocity>();

  GAIA_EACH(it) {
    pos[i].x += vel[i].x * settings->dt;
    pos[i].y += vel[i].y * settings->dt;
    pos[i].z += vel[i].z * settings->dt;
  }
});
```

<a id="query-access"></a>

Queries also expose scheduling access metadata. `all()`, `or_()`, and `any()` terms with payload infer read access from value or const types and write access from mutable references. Optional terms declare access even when no matching entity currently has the component. If the callback touches data outside the query shape, declare it explicitly with `reads(Entity)`, `writes(Entity)`, or the typed adapters `reads<T>()` / `writes<T>()`. Use `main_thread()` for callbacks that are not safe to run on worker threads even when component access would otherwise allow it. The `reads()`, `writes()`, and `main_thread()` declarations only affect scheduling metadata. They do not change query matching, hashing, shared-cache identity, or cache invalidation.

```cpp
auto move = w.query()
  .all<Position&>()
  .all<const Velocity>();

auto bounds = w.query()
  .all<const Position>()
  .writes<WorldBounds>(); // WorldBounds is updated manually inside the callback.

auto uiUpload = w.query()
  .all<const MeshUpload>()
  .main_thread(); // The graphics API must be called from the main thread.

if (!move.can_run_parallel(bounds)) {
  // Add a dependency or keep one of the jobs on the serial path.
}
```

Two queries conflict when both access the same component or pair and at least one side writes it. Empty tags, entity IDs used as tags, and exact pairs without payload automatically use presence-only access. Pairs with payload infer read/write access like components. Wildcard and variable pairs keep their declared access because unresolved endpoints may carry data. Their scheduling conflicts include any overlapping pair access.

Use `.no_access()` after an `all()`, `or_()`, or `any()` term to match a component without reading or writing its data. It sets only the preceding term's access to `QueryAccess::Match` and leaves matching unchanged. The term declares no data access, so it does not conflict with a writer of the component. System builders support the same modifier.

```cpp
auto move = w.query()
  .all<Position&>() // Read and write Position.
  .all<const Acceleration>().no_access() // Require Acceleration without reading its data.
  .all<const Velocity>(); // Read Velocity.

move.each([](Position& pos, const Velocity& vel) {
  pos.x += vel.x;
});

struct Selected {};
struct Highlighted {};

auto selectedOrHighlighted = w.query()
  .or_<Selected>() // Empty tags automatically use presence-only access.
  .or_<Highlighted>();
```

Apply the modifier while building the query, before calling `fetch()`, `count()`, `access()`, or any execution method. Calling it without a preceding term, after `no()`, or after compilation is invalid.

You can also pass `QueryTermOptions{}.no_access()` to `all()`, `or_()`, or `any()`. This works with source and traversal settings on typed or entity-id terms. Using this option with `no()` is invalid.

With `GAIA_ASSERT_ENABLED`, invalid modifier usage and attempts to access a presence-only term through callback arguments, iterator views, or `sort_by<T>()` trigger `GAIA_ASSERT`.

The [scheduling access declarations above](#query-access) do not allow the query to expose a presence-only term's data. Direct `World` or `Chunk` access and structural changes remain the caller's responsibility and must follow the existing iteration and synchronization rules.

Note, the first Query invocation of a cached query is always slower than the subsequent ones because internals of the Query need to be initialized.

### Simple query

```cpp
ecs::Query q = w.query();
q.all<Position>(); // Consider only entities with Position

// Iterate matching entities.
q.each([&](ecs::Entity entity) {
  ...
});

// Fill the entities array with entities with a Position component.
cnt::darray<ecs::Entity> entities;
q.arr(entities);

// Fill the positions array with position data.
cnt::darray<Position> positions;
q.arr(positions);

// Calculate the number of entities satisfying the query
const auto numberOfMatches = q.count();

// Check if any entities satisfy the query.
// Possibly faster than count() because it stops on the first match.
const bool hasMatches = !q.empty();
```

More complex queries can be created by combining All, Or, Any (optional), and None:

```cpp
ecs::Query q = w.query();
// Take into account everything with Position and Velocity (mutable access for both)...
q.all<Position&>();
q.all<Velocity&>();
// ... may have Something, or may have SomethingElse (immutable access for both, it does not matter if none is present)...
q.any<Something>().any<SomethingElse>();
// ... and no Player component... (no access done for no())
q.no<Player>();

ecs::Query q2 = w.query();
// Take into account everything with Position and Velocity (mutable access for both)...
q2.all<Position&>();
q2.all<Velocity&>();
// ... at least Something or SomethingElse (immutable access for both, one of them has to be present)...
q2.or_<Something>().or_<SomethingElse>();
// ... and no Player component... (no access done for no())
q2.no<Player>();
```

All Query operations can be chained and it is also possible to invoke various filters multiple times with distinct terms:

```cpp
ecs::Query q = w.query();
  // Take into account everything with Position (mutable access)...
  .all<Position&>()
  // ... and at the same time everything with Velocity (mutable access)...
  .all<Velocity&>()
  // ... at least Something or SomethingElse (immutable access)...
  .or_<Something>()
  .or_<SomethingElse>()
  // ... and no Player component (no access)...
  .no<Player>(); 
```

`all(...)` requires the term, `any(...)` keeps the term optional, `or_(...)` creates an OR-chain that requires at least one OR term.

```cpp
struct Cable {};
struct Device {};
struct Powered {};

ecs::World w;
const ecs::Entity cablePlain = w.add();
w.add<Cable>(cablePlain);

const ecs::Entity cableDevice = w.add();
w.add<Cable>(cableDevice);
w.add<Device>(cableDevice);

const ecs::Entity cablePowered = w.add();
w.add<Cable>(cablePowered);
w.add<Powered>(cablePowered);

const ecs::Entity cableBoth = w.add();
w.add<Cable>(cableBoth);
w.add<Device>(cableBoth);
w.add<Powered>(cableBoth);

ecs::Query qAll = w.query().all<Cable>().all<Device>();
qAll.count(); // expected: 2 (cableDevice, cableBoth)

ecs::Query qAny = w.query().all<Cable>().any<Device>();
qAny.count(); // expected: 4 (cablePlain, cableDevice, cablePowered, cableBoth)

ecs::Query qOr = w.query().all<Cable>().or_<Device>().or_<Powered>();
qOr.count(); // expected: 3 (cableDevice, cablePowered, cableBoth)

ecs::Query qExpr = w.query().add("Cable, Device || Powered");
qExpr.count(); // expected: 3 (cableDevice, cablePowered, cableBoth)
```

OR terms never duplicate matches. If an entity/archetype satisfies more than one OR term, it is still returned once.
When no `all(...)` terms are present, chaining multiple `or_(...)` terms still means logical OR.

```cpp
struct Marker {};
struct A {};
struct B {};

ecs::World w;
const ecs::Entity e = w.add();
w.add<Marker>(e);
w.add<A>(e);
w.add<B>(e);

ecs::Query q = w.query()
  .all<Marker>()
  .any<A>()
  .any<B>();
q.count(); // expected: 1 (entity `e` is matched once)

ecs::Query qOr = w.query()
  .all<Marker>()
  .or_<A>()
  .or_<B>();
qOr.count(); // expected: 1

ecs::Entity e1 = w.add();
ecs::Entity e2 = w.add();
w.add(e1, e1);
w.add(e2, e2);

ecs::Query qAny = w.query()
  .or_(e1)
  .or_(e2);
qAny.count(); // expected: 2 (matches entities with e1 OR e2)

ecs::Query qBad = w.query().or_<A>();
qBad.count(); // expected (Debug): assertion failure, use all<A>() or any<A>()
```

`empty()` returns true when no entities match the query. For an OR query, matching any OR term is enough, but `no(...)` exclusions and [enabled-state constraints](#constraints) still apply. Only enabled entities are considered by default.

```cpp
struct Selected { GAIA_STORAGE(DontFragment); };
struct Highlighted { GAIA_STORAGE(DontFragment); };
struct Hidden {};

ecs::World w;
auto q = w.query()
  .or_<Selected>()
  .or_<Highlighted>()
  .no<Hidden>();

GAIA_ASSERT(q.empty()); // No matching entities yet.

const auto e = w.add();
w.add<Highlighted>(e);
GAIA_ASSERT(!q.empty()); // One OR term is enough to match.

w.add<Hidden>(e);
GAIA_ASSERT(q.empty()); // The matching entity is now excluded.
```

### Query traversal

More advanced lookup settings are supported via `QueryTermOptions`. This includes source selection, traversal by relation (`ChildOf` by default), traversal filtering (`trav`, `trav_up`, `trav_parent`, `trav_self_parent`, `trav_down`, `trav_child`, `trav_self_down`, `trav_self_child`, `trav_depth`), and access type (read, write, or presence-only).

```cpp
struct Position {};
struct Level { int value; };

ecs::World w;
const ecs::Entity level = w.add<Level>().entity;
const ecs::Entity game = w.add();
const ecs::Entity root = w.add();
const ecs::Entity parent = w.add();
const ecs::Entity scene = w.add();
w.child(parent, root);
w.child(scene, parent);

// Create 64 entities with Position.
for (int i = 0; i < 64; ++i) {
  ecs::Entity e = w.add();
  w.add<Position>(e);
}

// Fixed source lookup. Requires Level on `game`.
ecs::Query qSrc = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(game));
w.add<Level>(game, {1});
qSrc.count(); // expected: 64
w.del<Level>(game);
qSrc.count(); // expected: 0

// Hierarchical source lookup with default traversal filter (self + all parents).
ecs::Query qSelfUp = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(scene).trav());
qSelfUp.count(); // expected: 0
w.add<Level>(root, {2});
qSelfUp.count(); // expected: 64

// Immediate parent only (no self, no grandparent).
ecs::Query qParent = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(scene).trav_parent());
qParent.count(); // expected: 0 (Level is on root, not on parent)

// Self + immediate parent (no grandparent).
ecs::Query qSelfParent = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(scene).trav().trav_depth(1));
qSelfParent.count(); // expected: 0 (no Level on scene/parent)
```

```cpp
ecs::Query qFast = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(scene).trav_up());
qFast.count(); // expected: 64, because root has Level and root is an ancestor of scene

w.del<Level>(root);
w.add<Level>(scene, {3});
qFast.count(); // expected: 0, because trav_up() checks ancestors only (it does not check scene itself)

ecs::Query qDown = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(root).trav_down());
qDown.count(); // expected: 64 if any descendant of root has Level

// Depth control: 0 means unlimited traversal.
ecs::Query qDownUnlimited = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(root).trav_down().trav_depth(0));
```

Query source traversal treats disabled entities as traversal barriers. Disabled sources are not matched, and descendants under a disabled source are not searched until that source is enabled again.

If you know a traversed source closure is small and stable, you can opt into traversed-source snapshots explicitly:

```cpp
ecs::Query qTravCached = w.query()
  .all<Position>()
  .all(level, ecs::QueryTermOptions{}.src(scene).trav())
  .cache_src_trav(16);
```

This is not recommended as a blanket default. It is most useful for read-heavy queries with small traversal closures. Cached traversed-source snapshots also track hierarchy enabled-state changes, so disabled-subtree barriers invalidate the snapshot before reuse.

### Traversal order

Use `order_by(relation, ecs::TravOrder::...)` when you want to reorder the current query result by a relationship traversal. It does not change what the query matches, only the order in which the current result is visited.

Traversal orders are deterministic. Roots are visited by entity id. Siblings under the same target are also visited by entity id.

A relation pair `Pair(Rel, X)` on entity `E` means `E` points at `X`. In the names below, `E` is the source and `X` is the target.

- `TravOrder::Down`: visit targets before the sources that point at them. For `ChildOf`, this means parents before children. This is DFS preorder. `TravOrder::Preorder` is the alias.
- `TravOrder::Up`: visit sources before their targets. For `ChildOf`, this means children before parents. This is DFS postorder. `TravOrder::Postorder` is the alias.
- `TravOrder::ReverseDown`: exact reverse of `Down`. This is reverse DFS preorder. `TravOrder::ReversePreorder` is the alias.
- `TravOrder::ReverseUp`: exact reverse of `Up`. This is reverse DFS postorder. `TravOrder::ReversePostorder` is the alias.

There is no breadth-first traversal alias for `order_by(...)`. Use `depth_order(...)` for cached breadth-first top-down ordering on fragmenting acyclic relations.

`order_by(...)` supports entity callbacks, typed callbacks, and regular `ecs::Iter&`.
Entity and typed callbacks are the best optimized paths.

The iterator-style paths can be slower on heavily reordered traversal results, because reordered entities often split the result into many small runs. Use them only for code that is not performance critical.

```cpp
struct Time { int time; };

ecs::Entity buyGroceries = wld.add();
ecs::Entity boilWater = wld.add();
ecs::Entity chopVegetables = wld.add();
ecs::Entity cookDinner = wld.add();
ecs::Entity setTable = wld.add();

wld.add<Time>(buyGroceries, {0});
wld.add<Time>(boilWater, {0});
wld.add<Time>(chopVegetables, {0});
wld.add<Time>(cookDinner, {0});
wld.add<Time>(setTable, {0});

// buyGroceries
// ├─ boilWater
// ├─ chopVegetables
// │  └─ cookDinner
// └─ setTable
wld.add(boilWater, ecs::Pair(DependsOn, buyGroceries));
wld.add(chopVegetables, ecs::Pair(DependsOn, buyGroceries));
wld.add(cookDinner, ecs::Pair(DependsOn, chopVegetables));
wld.add(setTable, ecs::Pair(DependsOn, buyGroceries));

ecs::Query q = wld.query().all<Time>();

// With order_by(...), query result is reordered by dependency traversal:
// buyGroceries
// boilWater
// chopVegetables
// cookDinner
// setTable
q.order_by(DependsOn, ecs::TravOrder::Down).each([&](ecs::Entity entity) {
  ...
});

// Without order_by(...), the query does not use DependsOn for ordering.
// Therefore, entities are iterated in undefined order.
q.each([&](ecs::Entity entity) {
  ... // random entity order
});
```

Use `depth_order(...)` when you want cached query iteration itself to run breadth-first top-down by relation depth for a fragmenting acyclic relation such as `ChildOf` or `DependsOn`. For hierarchy-style relations, the cached depth-ordered path only applies when the relation is still fragmenting. Use `order_by(relation, ecs::TravOrder::...)` when the relation is non-fragmenting, such as `Parent`, or when you want traversal to be resolved per entity instead of through cached archetype ordering.

```cpp
ecs::Entity uiRoot = wld.add();
ecs::Entity topBar = wld.add();
ecs::Entity inventoryPanel = wld.add();
ecs::Entity goldLabel = wld.add();
ecs::Entity itemList = wld.add();

wld.add<Time>(uiRoot, {0});
wld.add<Time>(topBar, {0});
wld.add<Time>(inventoryPanel, {0});
wld.add<Time>(goldLabel, {0});
wld.add<Time>(itemList, {0});

// uiRoot
// ├─ topBar
// │  └─ goldLabel
// └─ inventoryPanel
//    └─ itemList
wld.child(topBar, uiRoot);
wld.child(inventoryPanel, uiRoot);
wld.child(goldLabel, topBar);
wld.child(itemList, inventoryPanel);

ecs::Query q = wld.query().all<Time>();

// With depth_order(...), query iteration becomes top-down in breadth-first levels:
// uiRoot
// topBar, inventoryPanel
// goldLabel, itemList
q.depth_order(ecs::ChildOf).each([&](ecs::Entity entity) {
  ...
});

// Without depth_order(...), ChildOf does not affect the cached iteration order.
// Parents and children do not have any defined order.
q.each([&](ecs::Entity entity) {
  ... // random entity order
});

ecs::Query qParent = wld.query().all<Time>();

// Parent is non-fragmenting, so order_by(...) is the supported per-entity traversal path.
qParent.order_by(ecs::Parent, ecs::TravOrder::Down).each([&](ecs::Entity entity) {
  ...
});
```

### Query variables

Dynamic parameters (query variables) are supported via `Var0..Var7` in the API and `$name` in expression queries.

```cpp
struct Cable {};
struct Device {};
struct ConnectedTo {};

ecs::World w;
const ecs::Entity connectedTo = w.add<ConnectedTo>().entity;
const ecs::Entity deviceA = w.add();
const ecs::Entity deviceB = w.add();
w.add<Device>(deviceA);
// w.add<Device>(deviceB); deviceB is not going to be a device

const ecs::Entity cableA = w.add();
w.add<Cable>(cableA);
w.add(cableA, {connectedTo, deviceA});

const ecs::Entity cableB = w.add();
w.add<Cable>(cableB);
w.add(cableB, {connectedTo, deviceB});

ecs::Query q = w.query()
  .all<Cable>()
  .all(ecs::Pair(connectedTo, ecs::Var0))
  .all<Device>(ecs::QueryTermOptions{}.src(ecs::Var0));
q.count(); // expected 1 match, cableA

ecs::Query qExpr = w.query()
  .add("Cable, (ConnectedTo, $device), Device($device)");
qExpr.count(); // expected 1 match, cableA

ecs::Query qNot = w.query()
  .all<Cable>()
  .all(ecs::Pair(connectedTo, ecs::Var0))
  .no<Device>(ecs::QueryTermOptions{}.src(ecs::Var0));
qNot.count(); // expected 1 match (only cables connected to non-devices), cableB

ecs::Query qThis = w.query().add("Cable, Device($this)");
qThis.count(); // expected 1 match, cableA (`$this` is the default source, so this is the same as querying Device on the cable itself)
```

You can also assign variable names explicitly (`var_name`), bind them (`set_var`), and remove bindings (`clear_var`, `clear_vars`).

```cpp
const ecs::Entity cableC = w.add();
w.add<Cable>(cableC); // not connected to anything

// Match all cables. If ConnectedTo exists, require Device on the connected target.
ecs::Query qOptional = w.query().add("Cable, ?(ConnectedTo, $device), Device($device)");
// expected matches: cableA + cableC (cableB is connected to non-device)

// Runtime variable API:
ecs::Query qBound = w.query()
  .all<Cable>()
  .all(ecs::Pair(connectedTo, ecs::Var0))
  .all<Device>(ecs::QueryTermOptions{}.src(ecs::Var0))
  .var_name(ecs::Var0, "device");

qBound.count(); // expected: 1 (cableA)

// Bind by variable name:
qBound.set_var("device", deviceA);
qBound.count(); // expected: only cables connected to `deviceA` (cableA)

// Bind by variable entity:
qBound.set_var(ecs::Var0, deviceB);
qBound.count(); // expected: 0 (`deviceB` is not a Device)

// Clear just one variable binding:
qBound.clear_var(ecs::Var0);
qBound.count(); // expected: 1 (cableA)

// Clear all variable bindings:
qBound.set_var("device", deviceB);
qBound.clear_vars();
qBound.count(); // expected: 1 (cableA)
```

### Multi-variable queries

Multi-variable queries are supported as well.
In plain language: you can "remember" multiple entities while matching one cable (for example its device, power source, and backup device), and then apply additional checks on each remembered entity.

```cpp
struct PowerNode {};
struct Device {};
struct PoweredBy {};
struct ConnectedTo {};
struct BackupTo {};

const ecs::Entity poweredBy = w.add<PoweredBy>().entity;
const ecs::Entity connectedTo = w.add<ConnectedTo>().entity;
const ecs::Entity backupTo = w.add<BackupTo>().entity;
const ecs::Entity powerA = w.add();
const ecs::Entity deviceA = w.add();
const ecs::Entity backupA = w.add();
w.add<PowerNode>(powerA);
w.add<Device>(deviceA);
w.add<Device>(backupA);
w.add(cableA, {poweredBy, powerA});
w.add(cableA, {connectedTo, deviceA});
w.add(cableA, {backupTo, backupA});

// 1) Start with all cables.
// 2) For each cable, bind:
//    - $dev = entity from (ConnectedTo, $dev)
//    - $pwr = entity from (PoweredBy, $pwr)
//    - $backup = entity from (BackupTo, $backup)
// 3) Keep the cable only if:
//    - $dev has Device
//    - $pwr has PowerNode
//    - $backup has Device
ecs::Query qMulti = w.query()
  .all<Cable>()
  .all(ecs::Pair(connectedTo, ecs::Var0)) // $dev
  .all(ecs::Pair(poweredBy, ecs::Var1))   // $pwr
  .all(ecs::Pair(backupTo, ecs::Var2))    // $backup
  .all<Device>(ecs::QueryTermOptions{}.src(ecs::Var0))
  .all<PowerNode>(ecs::QueryTermOptions{}.src(ecs::Var1))
  .all<Device>(ecs::QueryTermOptions{}.src(ecs::Var2));
qMulti.count(); // expected 1 match, cableA
```

The same query can be expressed in [string representation](#query-string):

```
ecs::Query qMultiExpr = w.query().add(
  "Cable, (ConnectedTo, $dev), (PoweredBy, $pwr), (BackupTo, $backup), Device($dev), PowerNode($pwr), Device($backup)");
```

### Query low-level API

Queries can be defined using a low-level API (used internally).

```cpp
ecs::Entity p = w.add<Position>().entity;
ecs::Entity v = w.add<Velocity>().entity;
ecs::Entity s = w.add<Something>().entity;
ecs::Entity se = w.add<SomethingElse>().entity;
ecs::Entity pl = w.add<Player>().entity;

ecs::Query q = w.query();
  // Take into account everything with Position (mutable access)...
  .add({p, QueryOpKind::All, QueryAccess::Write})
  // ... and at the same time everything with Velocity (mutable access)...
  .add({v, QueryOpKind::All, QueryAccess::Write})
  // ... at least Something or SomethingElse (immutable access)..
  .add({s, QueryOpKind::Or, QueryAccess::Read})
  .add({se, QueryOpKind::Or, QueryAccess::Read})
  // ... and no Player component (no access)...
  .add({pl, QueryOpKind::Not, QueryAccess::None}); 
```

`QueryOpKind::Any` is the optional term in the low-level API (`?` in string queries).

```cpp
ecs::Entity cable = w.add<Cable>().entity;
ecs::Entity device = w.add<Device>().entity;
ecs::Entity eCable = w.add();
ecs::Entity eBoth = w.add();
w.add(eCable, cable);
w.add(eBoth, cable);
w.add(eBoth, device);

ecs::Query qAny = w.query()
  .add({cable, QueryOpKind::All, QueryAccess::Read})
  .add({device, QueryOpKind::Any, QueryAccess::None});
qAny.count(); // expected: 2 (eCable, eBoth)
```

### Query string
Another way to define queries is using the string notation. This allows you to define the entire query or its parts using a string composed of simple expressions. Any spaces in between modifiers and expressions are trimmed.

Supported modifiers:
* `,` - term separator
* `||` - QueryOpKind::Or
* `?` - QueryOpKind::Any
* `!` - QueryOpKind::Not
* `&` - read-write access modifier (QueryAccess::Write)
* `%e` - entity value
* `(rel,tgt)` - relationship pair, a wildcard character in either rel or tgt is translated into `All`
* `$name` - query variable
* `Id(src)` - source lookup, where `src` can be a variable or `$this` for the default source

```cpp
struct Position { float x, y, z; };
struct Velocity {};
struct RigidBody {};
struct Fuel {};
struct ConnectedTo {};
struct Device {};

ecs::World w;
const ecs::Entity fuel = w.add<Fuel>().entity;
const ecs::Entity connectedTo = w.add<ConnectedTo>().entity;
const ecs::Entity device = w.add();
const ecs::Entity selected = w.add();
const ecs::Entity player = w.add();

w.add<Device>(device);
w.add<Position>(player, {0.0f, 0.0f, 0.0f});
w.add<RigidBody>(player);
w.add(player, ecs::Pair(fuel, device));
w.add(player, ecs::Pair(connectedTo, device));
w.add(player, selected);

// Register Velocity so the string expression can resolve its name.
(void)w.add<Velocity>();

// $device binds the ConnectedTo target. Device($device) then requires Device on that target.
ecs::Query q = w.query().add(
  "&Position, !Velocity, ?RigidBody, (Fuel,*), (ConnectedTo,$device), Device($device), %e",
  selected.value());
q.count(); // expected: 1 (player)

// Expressions can also be added in parts.
ecs::Query q1 = w.query()
  .add("&Position, !Velocity, ?RigidBody")
  .add("(Fuel,*), (ConnectedTo,$device), Device($device)")
  .add("%e", selected.value());

// The same query using the fluent API.
ecs::Query q2 = w.query()
  .all<Position&>()
  .no<Velocity>()
  .any<RigidBody>()
  .all(ecs::Pair(fuel, ecs::All))
  .all(ecs::Pair(connectedTo, ecs::Var0))
  .all<Device>(ecs::QueryTermOptions{}.src(ecs::Var0))
  .all(selected);

// OR-chain:
ecs::Query q3 = w.query().add("Position, Velocity || RigidBody");
// expected matches: entities with Position and at least one of Velocity/RigidBody
```

### Uncached query
Uncached query is a special kind of query that does not build or keep persistent match cache.

`World::uquery()` is equivalent to `World::query().kind(ecs::QueryCacheKind::None)`.

Most code should use `World::query()`. Use `World::uquery()` for one-shot work or highly specialized query shapes that are unlikely to repeat. For such cases it is more efficient to use than a regular cached query because building the cache takes time and memory.

```cpp
// This query won't cache any of its results.
ecs::Query q = w.uquery().all<Position>();
// First matching attempt
q.each(...) { ... };
// Second matching attemp - will realculate all matches again (cached query would not)
q.each(...) { ... };
```

### Query remarks

`World::cleanup()` invalidates all previously authored queries, including uncached queries and pending builder commands. Retained query objects become empty builders and cannot alias queries created after cleanup. Their cache settings, user context and main-thread requirements are preserved. Terms, variable names and bindings, explicit access declarations and world-dependent caches are discarded because component and entity ids can be reassigned. Reauthor the terms using the new world's ids before using typed callbacks, or assign a new query from `World::query()` or `World::uquery()`. Queries must not outlive their owning `World`.

Nested direct queries keep independent deduplication stamps and writable entity snapshots. Calling `count()`, `empty()`, `arr()`, or `each()` from a callback does not overwrite the outer query's scratch state, including when the nested query uses another world. Scratch storage is reused per thread and active nesting depth. A new depth allocates its slot and grows its buffers on demand.

Building cache requires memory. Because of that, sometimes it comes handy having the ability to release this data. Calling ```myQuery.reset()``` will remove any data allocated by the query. The next time the query is used to fetch results the cache is rebuilt.

```cpp
q.reset();
```

If this is a cached query, even after resetting it the compiled query state still remains alive. For local queries, destroying that query object releases the private cached state. For shared queries, the shared cache entry stays alive until the last query with the matching signature is destroyed:

```cpp
ecs::Query q1 = w.query().scope(ecs::QueryCacheScope::Shared);
ecs::Query q2 = w.query().scope(ecs::QueryCacheScope::Shared);
q1.add<Position>();
q2.add<Position>();

(void)q1.count(); // do some operation that compiles the query and inserts it into the query cache
(void)q2.count(); // do some operation that compiles the query and inserts it into the query cache

q1 = w.query(); // First reference to cached query is destroyed.
q2 = w.query(); // Last reference to cache query is destroyed. The cache is cleared of queries with the given signature
```

Technically, any query could be reset by default initializing it, e.g. ```myQuery = {}```. This, however, puts the query into an invalid state. Only queries created via `World::query()` or `World::uquery()` have a valid state.

#### Query cache behavior

By default, cached queries keep their cache state locally inside that query object.

`scope(ecs::QueryCacheScope::Shared)` is an advanced opt-in. It allows identical cached query shapes to reuse one shared cache entry instead of warming up separately. Use it only as an optimization for many identical live cached queries after you confirmed that it makes a difference.

Simple rule of thumb:

| Query shape | Recommended setup | Notes |
|---|---|---|
| Normal reusable query | `w.query()` | Best default choice for most user code. |
| One-shot or highly specialized query | `w.uquery()` | No persistent match cache. |
| Many identical live cached queries | `w.query().scope(ecs::QueryCacheScope::Shared)` | Advanced optimization. |

`kind(...)` is the advanced cache-policy knob. It is a hard requirement on what cache behavior the query is allowed to use.

If the query shape cannot satisfy the requested kind, the query is invalid for that kind (it won't be built and no matching will happen).

* `kind(ecs::QueryCacheKind::Default)` - normal cached behavior. The engine may use any cache layer that fits the query shape, including explicit traversed-source snapshots.
* `kind(ecs::QueryCacheKind::None)` - require uncached behavior, same as `uquery()`. The query keeps only its compiled plan and rebuilds transient matches on demand.
* `kind(ecs::QueryCacheKind::Auto)` - require automatically derived cache layers only. The engine may use immediate, lazy, or dynamic cache layers, but explicit traversed-source snapshot opt-ins are rejected.
* `kind(ecs::QueryCacheKind::All)` - require a fully immediate structural cache. Query shapes that need lazy caching, dynamic caching, or explicit traversed-source snapshots are rejected.

### Iteration
To process data from queries one uses the `Query::each` function.
It accepts either a list of components or an iterator as its argument.

```cpp
ecs::Query q = w.query();
  // Take into account all entities with Position and Velocity...
  .all<Position&>();
  .all<Velocity>();
  // ... but no Player component.
  .no<Player>();

q.each([&](Position& p, const Velocity& v) {
  // Run the scope for each entity with Position, Velocity and no Player component
  p.x += v.x * dt;
  p.y += v.y * dt;
  p.z += v.z * dt;
});
```

>**NOTE:**<br/>Iterating over components not present in the query is not supported and results in asserts and undefined behavior. This is done to prevent various logic errors which might sneak in otherwise.

Processing via an iterator gives you even more expressive power, and opens doors for new kinds of optimizations.
`Iter` is an abstraction over underlying data structures and gives you access to their public API.

The iterator exposes two families of accessors:
* `view`, `view_mut`, `sview_mut`, `view_auto`, `sview_auto` - the fast path for terms stored directly in the current chunk
* `view_any`, `view_any_mut`, `sview_any_mut`, `view_auto_any`, `sview_auto_any` - fallback accessors for inherited prefab data, sparse storage, and other terms that may resolve through another entity

Runtime-created components use erased raw byte views during iterator callbacks:
* `view_raw(termIdx)` - read-only raw payload rows for a directly chunk-backed term
* `view_raw_mut(termIdx)` - mutable raw payload rows with normal post-callback set side effects
* `sview_raw_mut(termIdx)` - silent mutable raw payload rows. Pair with `modify_raw(termIdx)` when set side effects should run.
* `view_raw_field(termIdx, fieldIdx)` - one read-only contiguous field array for a directly stored table SoA term or exact pair
* `view_raw_field_mut(termIdx, fieldIdx)` - mutable contiguous SoA field values with normal post-callback set side effects
* `sview_raw_field_mut(termIdx, fieldIdx)` - silent mutable SoA field values. Pair with `modify_raw(termIdx)` when set side effects should run.

The runtime SoA iterator accessors resolve the field array once and then index contiguous field values. Exact relation pairs are supported when their relation or target metadata owns a table SoA payload. Multiple tracked fields of the same component or pair produce one write per visible row after the callback. Sparse, wildcard-pair, explicit-source, traversed, inherited, and unique SoA terms return an empty view.

Use plain `view*` whenever the queried term is known to be chunk-backed. If a term may be inherited or otherwise entity-backed, use the `*_any` variant explicitly.

Iterator behavior can be controlled via `Constraints`.

`Constraints` decide which subset of rows inside the current chunk the iterator exposes:
* `ecs::Constraints::EnabledOnly` - only enabled entities are visible
* `ecs::Constraints::DisabledOnly` - only disabled entities are visible
* `ecs::Constraints::AcceptAll` - both disabled and enabled entities are visible

This affects the iterator directly:
* `it.size()` returns the number of rows visible under the selected constraint
* `GAIA_EACH(it)` iterates only over those visible rows
* `it.enabled(i)` reports whether the currently visible row is enabled

In `AcceptAll` mode, disabled rows come first and enabled rows follow them inside the iterator view. In `EnabledOnly` and `DisabledOnly` modes, the iterator is already filtered, so there is usually no reason to branch on `it.enabled(i)` inside the loop.

`i` is always local to the iterator window, not an absolute row inside the chunk. That means `p[i]`, `v[i]`, and `it.enabled(i)` all operate on the currently visible subset selected by the constraint.

```cpp
ecs::Query q = w.query();
  .all<Position&>()
  .all<Velocity>();

q.each([](ecs::Iter& it) {
  auto p = it.view_mut<Position>(); // Read-write access to Position
  auto v = it.view<Velocity>(); // Read-only access to Velocity

  // AcceptAll exposes both disabled and enabled rows.
  // Disabled rows come first, so enabled(i) is relevant here.
  // GAIA_EACH(it) translates to: for (uint32_t i=0; i<it.size(); ++i)
  GAIA_EACH(it) {
    if (!it.enabled(i))
      continue;
    p[i].x += 1.f;
  }

  // Iterate over all entities and update their position based on their velocity.
  GAIA_EACH(it) {
    p[i].x += v[i].x * dt;
    p[i].y += v[i].y * dt;
    p[i].z += v[i].z * dt;
  }
}, ecs::Constraints::AcceptAll);
```

For update loops that also compute a reduction or checksum, keep the reduction local to the iterator callback and update captured state once at the end of the callback. This exposes a chunk-local loop to the compiler and avoids repeatedly writing captured state from every row.

Do not write a captured reduction directly from a per-row typed callback in hot update loops:

```cpp
// Avoid in hot paths: writes captured `total` once per row.
q.each([&](Position& p, const Velocity& v) {
  p.x += v.x * dt;
  p.y += v.y * dt;
  p.z += v.z * dt;
  total += p.x + p.y + p.z;
});
```

Use a chunk-local `Iter&` loop instead. This keeps the API surface unchanged and exposes the block-local row loop without adding another templated query entry point:

```cpp
float total = 0.0f;
q.each([&](ecs::Iter& it) {
  auto p = it.view_mut<Position>(0);
  auto v = it.view<Velocity>(1);

  float localTotal = 0.0f;
  const auto cnt = it.size();
  GAIA_FOR(cnt) {
    p[i].x += v[i].x * dt;
    p[i].y += v[i].y * dt;
    p[i].z += v[i].z * dt;
    localTotal += p[i].x + p[i].y + p[i].z;
  }
  total += localTotal;
});
```

Performance of views can be improved slightly by explicitly providing the index of the component in the query.
For indexed access, plain `view(termIdx)` assumes the term maps to a chunk column. Use `view_any(termIdx)` (or `view_any_mut(termIdx)` / `sview_any_mut(termIdx)`) when the indexed term may resolve through inherited data, sparse storage, or a fixed `.src(entity)` source (traversed `.src(x).trav()` sources are not resolved by `view_any` accessors, use a typed `each` callback).

```cpp
ecs::Query q = w.query();
q.any<Something>()
 .all<Position&>()
 .all<Velocity>();

q.each([](ecs::Iter& it) {
  auto s = it.view<Something>(0); // Something is fhe first defined component in the query
  auto p = it.view_mut<Position>(1); // Position is the second defined component in the query
  auto v = it.view<Velocity>(2); // Velocity is the third defined component in the query
  ....
}, ecs::Constraints::AcceptAll);
```

>**NOTE:**<br/>The functor accepting an iterator can be called any number of times per one `Query::each`. A matching chunk is the common case, but `DontFragment` / sparse entity-filter terms can split one chunk into several contiguous windows when membership is mixed. Therefore, it is best to make no assumptions about it and simply expect that the functor might be triggered multiple times per call to `each`.

### Iterate ids
To get a list of ids currently assigned to one entity, use `World::ids` or `World::ids_if`.
It visits archetype ids, `DontFragment` components, and exclusive
non-fragmenting pairs such as `Parent`.

Pass `ecs::EntityIdOptions` to restrict storage or kind. Match helpers use
the same names as query terms. `.in()` also visits ids supplied through
`Is` inheritance.

```cpp
w.ids(e, [&](ecs::Entity id) {
  if (id.pair()) {
    const auto rel = w.get(id.id());
    const auto tgt = w.get(id.gen());
    // ...
  } else {
    const auto name = w.name(id);
    // ...
  }
});

// Archetype-resident ids only, same membership as Archetype::ids_view().
w.ids(e, [&](ecs::Entity id) {
  // ...
}, ecs::EntityIdOptions{}.archetype());

// Optional markers and exclusive non-fragmenting pairs only.
w.ids(e, [&](ecs::Entity id) {
  // ...
}, ecs::EntityIdOptions{}.dont_fragment().relation());

// Relationship pairs across every storage source.
w.ids(e, [&](ecs::Entity id) {
  // ...
}, ecs::EntityIdOptions{}.pairs());

// Direct ids plus ids supplied through Is inheritance.
w.ids(e, [&](ecs::Entity id) {
  // ...
}, ecs::EntityIdOptions{}.components().pairs().in());
```

Archetype-resident ids are visited first, in the same order as
`Archetype::ids_view()`. `DontFragment` components and exclusive non-fragmenting
pairs follow, sorted by `Entity::value()`.
Inherited ids from `.in()` are appended after that and also sorted by
`Entity::value()`.

`ids_if` uses the same membership and order, and stops when the
callback returns false. Membership is assembled by scanning matching non-fragmenting
stores in addition to the archetype id list.

### Constraints
By default, Gaia queries operate on enabled entities only. `Constraints` let you switch that row-selection behavior without changing archetypes:

* `ecs::Constraints::EnabledOnly`
  The default. `Iter` exposes only enabled rows. `it.size()` is the enabled count.
* `ecs::Constraints::DisabledOnly`
  `Iter` exposes only disabled rows. `it.size()` is the disabled count.
* `ecs::Constraints::AcceptAll`
  `Iter` exposes the whole chunk slice. Disabled rows are first, enabled rows are after them.

The important consequence is that constraints are not just a post-filter on callback invocation. They change the visible iterator window itself.

Disabling or enabling an entity is a special operation that is invisible to queries. The entity’s archetype is not changed, so the operation is fast.

```cpp
ecs::Entity e1, e2;

// Create 2 entities with Position component
w.add(e1);
w.add(e2);
w.add<Position>(e1);
w.add<Position>(e2);

// Disable the first entity
w.enable(e1, false);

// Check if e1 is enabled
const bool is_e1_enabled = w.enabled(e1);
if (is_e1_enabled) { ... }

// Prepare out query
ecs::Query q = w.query().all<Position&>();

// Fills the array with only e2 because e1 is disabled.
cnt::darray<ecs::Entity> entities;
q.arr(entities);

// Fills the array with both e1 and e2.
q.arr(entities, ecs::Constraints::AcceptAll);

// Fills the array with only e1 because e1 is disabled.
q.arr(entities, ecs::Constraints::DisabledOnly);

q.each([](ecs::Iter& it) {
  auto p = it.view_mut<Position>(); // Read-Write access to Position
  // Iterates only over enabled entities.
  // Every row seen by the iterator is enabled.
  GAIA_EACH(it) p[i] = {}; // reset the position of each enabled entity
});
q.each([](ecs::Iter& it) {
  auto p = it.view_mut<Position>(); // Read-Write access to Position
  // Iterates only over disabled entities.
  // Every row seen by the iterator is disabled.
  GAIA_EACH(it) p[i] = {}; // reset the position of each disabled entity
}, ecs::Constraints::DisabledOnly);
q.each([](ecs::Iter& it) {
  auto p = it.view_mut<Position>(); // Read-Write access to Position
  // Iterates over both disabled and enabled entities.
  // In this mode, use enabled(i) if the two subsets need different handling.
  GAIA_EACH(it) {
    if (it.enabled(i)) {
      p[i] = {}; // reset the position of each enabled entity
    }
  }
}, ecs::Constraints::AcceptAll);
```

If you do not wish to fragment entities inside the chunk you can simply create a tag component and assign it to your entity. This will move the entity to a new archetype so it is a lot slower. However, because disabled entities are now clearly separated calling some query operations might be slightly faster (no need to check if the entity is disabled or not internally).

```cpp
struct Disabled {};

...

e.add<Disabled>(); // disable entity

ecs::Query q = w.query()
  .all<Position>()
  .all<Disabled>;

q.each([&](ecs::Iter& it){
  // Processes all disabled entities
});

e.del<Disabled>(); // enable entity
```

### Change detection
Using changed we can make the iteration run only if particular components change. You can save quite a bit of performance using this technique.

```cpp
ecs::Query q = w.query();
  // Take into account all entities with Position and Velocity...
  .all<Position&>()
  .all<Velocity>();
  // ... no Player component...
  .no<Player>(); 
  // ... but only iterate when Velocity changes
  .changed<Velocity>();

q.each([&](Position& p, const Velocity& v) {
  // This scope runs for each entity with Position, Velocity and no Player component
  // but only when Velocity has changed.
  p.x += v.x * dt;
  p.y += v.y * dt;
  p.z += v.z * dt;
});
```

>**NOTE:**<br/>If there are 100 Position components in the chunk and only one of them changes, the other 99 are considered changed as well. This chunk-wide behavior might seem counter-intuitive but it is in fact a performance optimization. The reason why this works is because it is easier to reason about a group of entities than checking each of them separately.

Changes are triggered as a result of:
1) adding, removing, or moving an entity in a matching chunk
2) using **World::set** on one of the components tracked by `changed<T>` (**World::sset** aka silent set doesn't notify of changes)
3) using Iter::view_mut on one of the components tracked by `changed<T>` (**Iter::sview_mut** aka silent mutation doesn't notify of changes)
3) automatically done for mutable tracked components passed to query (see the example above)

Writes to unrelated components do not make `changed<T>` queries run for `T`; only the tracked component versions and row-order changes are considered.

### Grouping

Grouping assigns a group id to each matching archetype. Use it when you want to filter a cached query to one group with `group_id(...)`, or when `Iter::group_id()` is useful inside the callback.

Plain `group_by(...)` does not define iteration order. It keeps cache order unless something else orders the query. Use `depth_order(...)` when parent-before-child query iteration matters. Use `sort_by(...)` when you need an explicit value sort.

Grouping is best used with [relationships](#relationships). Call `group_by(...)` before the first call that builds or runs the query, such as `each`, `count`, `empty`, or `arr`.

```cpp
ecs::Entity eats = wld.add();
ecs::Entity carrot = wld.add();
ecs::Entity salad = wld.add();
ecs::Entity apple = wld.add();

ecs::Entity ents[6];
GAIA_FOR(6) ents[i] = wld.add();
{
  // Add Position and ecs::Pair(eats, salad) to our entity
  wld.build(ents[0]).add<Position>().add({eats, salad});
  wld.build(ents[1]).add<Position>().add({eats, carrot});
  wld.build(ents[2]).add<Position>().add({eats, apple});

  wld.build(ents[3]).add<Position>().add({eats, apple}).add<Healthy>();
  wld.build(ents[4]).add<Position>().add({eats, salad}).add<Healthy>();
  wld.build(ents[5]).add<Position>().add({eats, carrot}).add<Healthy>();
}

// This query is going to group entities by what they eat.
ecs::Query q = wld.query()
  .all<Position>()
  .group_by(eats);

// The query assigns each archetype a group id based on (eats, target).
// Iteration still follows the query cache order. The groups below are logical groups,
// not the order in which the callback must see them:
//  - Eats:carrot:
//     - Position, (Eats, carrot)
//     - Position, (Eats, carrot), Healthy
//  - Eats:salad:
//     - Position, (Eats, salad)
//     - Position, (Eats, salad), Healthy
//  - Eats::apple:
//     - Position, (Eats, apple)
//     - Position, (Eats, apple), Healthy
q.each([&](ecs::Iter& it) {
  auto ents = it.view<ecs::Entity>();
  GAIA_EACH(it) {
    GAIA_LOG_N("GrpId:%u, Entity:%u.%u", it.group_id(), ents[i].id(), ents[i].gen());
  }
});
```

You can choose what group to iterate specifically by calling `group_id` prior to iteration.

```cpp
// This query is going to iterate the following group of 2 archetypes:
//  - Eats:salad:
//     - Position, (Eats, salad)
//     - Position, (Eats, salad), Healthy
q.group_id(salad).each([&](ecs::Iter& it) {
  ...
});
// This query is going to iterate the following group of 2 archetypes:
//  - Eats:carrot:
//     - Position, (Eats, carrot)
//     - Position, (Eats, carrot), Healthy
q.group_id(carrot).each([&](ecs::Iter& it) {
  ...
});
```

When group ids are not known ahead of time, collect them with `groups(...)` and feed each id back into `group_id(...)`.

Pass `true` to sort the collected ids by group id.

```cpp
cnt::darr<ecs::GroupId> groups;
q.groups(groups, true);

for (auto groupId: groups) {
  q.group_id(groupId).each([&](ecs::Iter& it) {
    ...
  });
}
```

Custom grouping function can be provided if needed. If a custom `group_by(...)` callback depends on hierarchy or relation topology, declare that explicitly with `group_dep(...)` so cached grouping is refreshed when that relation changes.

```cpp
ecs::GroupId my_group_func([[maybe_unused]] const ecs::World& world, const ecs::Archetype& archetype, ecs::Entity groupBy) {
  if (archetype.pairs() > 0) {
    auto ids = archetype.ids_view();
    for (auto id: ids) {
      if (!id.pair() || id.id() != groupBy.id())
        continue;

      // Consider the pair's target the groupId
      return id.gen();
    }
  }

  // No group
  return 0;
}

q.group_by(eats, my_group_func).each(...) { ... };
```

### Sorting

Data stored in ECS can be sorted. We can sort either by entity index or by component of choice. To accomplish that the `Query::sort_by` function is used.

Sorting by entity indices in an descending order (largest entity indices first) could be done as follows:

```cpp
ecs::World wld;

// Create some entities
ecs::Entity e0 = wld.add();
ecs::Entity e1 = wld.add();
ecs::Entity e2 = wld.add();
ecs::Entity e3 = wld.add();

// Add a component to them
struct Something {
  int value;
};
wld.add<Something>(e0, {2});
wld.add<Something>(e1, {4});
wld.add<Something>(e2, {1});
wld.add<Something>(e3, {3});

ecs::Query q = wld.query()
  .all<Something>()
  .sort_by(
    // Entity we sort by. We use ecs::EntityBad to sort by entity
    ecs::EntityBad,
    // Sorting function
    []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
      const auto& entity0 = *(const ecs::Entity*)pData0;
      const auto& entity1 = *(const ecs::Entity*)pData1;
      // Sort by entity ID largest to smallest
      return (int)entity1.id() - (int)entity0.id()
    });
q.each([](Iter& it) {
  // Entities are going to ordered as:
  // e3, e2, e1, e0
});
```

It is also possible to sort by component data.

```cpp
ecs::Query q = wld.query()
  .all<Something>()
  .sort_by(
    // Sort by Something
    wld.get<Something>(),
    // Sorting function
    []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
      const auto& s0 = *(const Something*)pData0;
      const auto& s1 = *(const Something*)pData1;
      // Sort by values, smallest to largest
      return s0.value - s1.value;
    });
q.each([](Iter& it) {
  // Entities are going to ordered as:
  // e2, e0, e3, e1
});
```

A templated version of the function is available for shorter code:

```cpp
ecs::Query q = wld.query()
  .all<Something>()
  .sort_by<Something>(
    // Sorting function
    [](const ecs::World& world, const void* pData0, const void* pData1) {
      ...
    });
q.each([](Iter& it) { ... });
```

Sorting is an expensive operation and it is advised to use it only for data which is known to not change much. It is definitely not suited for actions happening all the time (unless the amount of entities to sort is small).

You can currently sort only by one criterion (you can pick only one entity/component inside an archetype). If you need more, it is recommended to store your data outside of ECS. Also, make sure multiple systems working with similar data don't end up sorting archetypes as this could trigger constant resorting.

During sorting, entities in chunks are reordered according to the sorting function. However, they are not sorted globally, only independently within chunks. To get a globally sorted view an acceleration structure is created. This way we can ensure data is moved as little as possible.

Resorting is triggered automatically any time the query matches a new archetype, or some of the archetypes it matched disappeared. Adding, deleting, or moving entities on the matched archetypes also triggers resorting.

### Parallel execution

Queries run on the calling thread by default. Pass `ecs::QueryExecType::Parallel` to split one query across workers. `each()` waits for the work to finish before returning.

```cpp
// Ordinary single-thread query (default)
q.each([](ecs::Iter& iter) { ... });
// Ordinary single-thread query (explicit)
q.each([](ecs::Iter& iter) { ... }, ecs::QueryExecType::Default);
// Multi-thread query, use any cores available
q.each([](ecs::Iter& iter) { ... }, ecs::QueryExecType::Parallel);
// Multi-thread query, use performance cores only
q.each([](ecs::Iter& iter) { ... }, ecs::QueryExecType::ParallelPerf);
// Multi-thread query, use efficiency cores only
q.each([](ecs::Iter& iter) { ... }, ecs::QueryExecType::ParallelEff);
```

Not only is multi-threaded execution possible, but you can also influence what kind of cores actually run your logic. Maybe you want to limit your system's power consumption in which case you target only the efficiency cores. Or, if you want maximum performance, you can easily have all your system's cores participate.

When a query only matches a handful of entities, waking worker threads can cost more than running serially. Pass `ecs::QueryExecDesc` to set a minimum entity threshold or a custom batch size:

```cpp
ecs::QueryExecDesc execDesc{};
execDesc.execType = ecs::QueryExecType::Parallel;
execDesc.minEntitiesForParallel = 2048; // run serially when fewer than 2048 entities match
q.each([](Position& p, const Velocity& v) {
  p.x += v.x;
}, execDesc);
```

Do not call `.each()` on the same `World` from multiple threads without a scope. If you want several threads to read or iterate the same `World` at the same time — or drive Gaia-ECS from your own threading system — wrap the parallel region in an `ecs::ExecScope` (see [Running queries on your own threads](#running-queries-on-your-own-threads)).

### Running several queries

When a frame runs several queries, systems, or non-ECS tasks together, use `ecs::ExecGraph`. You register the work once, declare any ordering edges you need, and call `run()` each frame. The graph compiles its phases and conflict edges once. It rebuilds them on the next `run()` or `compile()` after you change the graph, mutate or replace a registered query, change component inheritance (`Is`), or call `invalidate()`. It reuses its internal snapshots across frames without reallocating and handles component-inheritance aliasing as well as visibility barriers (`structural()` and `changed<T>()`).

```cpp
// Position and Velocity are application components with an x field.
auto moveQuery = w.query().all<Position&>().all<const Velocity&>();
auto boundsQuery = w.query().all<Position&>();

ecs::ExecGraph graph(w);
auto move = graph.add_query(moveQuery, [](Position& p, const Velocity& v) {
  p.x += v.x;
}, ecs::QueryExecType::Parallel);
auto bounds = graph.add_query(boundsQuery, [](Position& p) {
  if (p.x < 0)
    p.x = 0;
});
// Both queries share one ExecScope; bounds runs after move finishes writing Position.
graph.dep_payload({move, bounds});

const auto result = graph.run();
GAIA_ASSERT(result == ecs::ExecGraph::Result::Completed);
```

You can also mix in existing system entities with `add_system(systemEntity)` and custom serial, parallel-for, or main-thread work with `add_task(desc)`.

If you only need a lightweight query-only batch, `ecs::QueryJobBatch` is also available:

```cpp
ecs::QueryJobBatch batch(w);
auto move = batch.add(moveQuery, [](Position& p, const Velocity& v) {
  p.x += v.x;
}, ecs::QueryExecType::Parallel);
auto bounds = batch.add(boundsQuery, [](Position& p) {
  if (p.x < 0)
    p.x = 0;
});
const bool linked = batch.dep(move, bounds);
GAIA_ASSERT(linked);
const auto result = batch.run();
GAIA_ASSERT(result == ecs::QueryJobBatch::Result::Completed);
```

`dep(move, bounds)` means the first query and its effects finish before the second query is matched and executed. Independent registrations can run concurrently. `run()` waits for the whole batch and returns its result. Register once and call `run()` again for each update.

Keep the queries and World alive and at stable addresses while the batch exists. Declare queries before the batch, as above. Callbacks use copies of the registered callable on each run. Store persistent state outside those copies. Declare all component reads and writes, including accesses through captured objects.

The application code is the same with a custom scheduler. Install its adapter with `w.set_sched(...)` and keep using the batch. Direct `job()` and `QueryJobScope` are only needed when your application must manage individual scheduler jobs itself.

See the runnable [query jobs example](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example_query_jobs) for parallel iteration, dependent queries and an external scheduler. See [query batch details](#query-batch-details) for result handling and optional scheduling controls, or [manual query jobs](#manual-query-jobs) for low-level integration.

## Relationships
### Relationship basics
Entity relationship is a feature that allows users to model simple relations, hierarchies or graphs in an ergonomic, easy and safe way.
Each relationship is expressed as following: "source, (relation, target)". All three elements of a relationship are entities. We call the "(relation, target)" part a relationship pair.

Relationship pair is a special kind of entity where the id of the "relation" entity becomes the pair's id and the "target" entity's id becomes the pairs generation. The pair is created by calling `ecs::Pair(relation, target`) with two valid entities as its arguments. Only each endpoint's `id()` is stored, so both endpoints must be ordinary entities. Nested pairs are rejected when the relationship is attached.

Because a pair is itself an entity, components can live on the pair record, not only on its endpoints. Query callbacks yield `Entity`, so `enable`, `enabled`, `get_chunk`, `add_n`, `copy`, `instantiate`, `modify`, `get`, and accessors treat an Entity-typed exact pair as that pair rather than the relation endpoint. `copy`, `add_n`, and `instantiate` of a pair record still create ordinary entities. See [Copy entity](#copy-entity), [Batched creation](#batched-creation), and [Prefabs](#prefabs).

Adding a relationship to any entity is as simple as adding any other entity.

```cpp
ecs::World w;
ecs::Entity rabbit = w.add();
ecs::Entity hare = w.add();
ecs::Entity carrot = w.add();
ecs::Entity eats = w.add();

w.add(rabbit, ecs::Pair(eats, carrot));
w.add(hare, ecs::Pair(eats, carrot));

// You can brace-initialize the pair as well which is shorter.
// w.add(hare, {eats, carrot});

ecs::Query q = w.query().all(ecs::Pair(eats, carrot));
q.each([](ecs::Entity entity)) {
  // Called for each entity implementing (eats, carrot) relationship.
  // Triggers for rabbit and hare.
}
```

This by itself would not be much different from adding entities/component to entities. A similar result can be achieved by creating a "eats_carrot" tag and assigning it to "hare" and "rabbit". What sets relationships apart is the ability to use wildcards in queries.

There are three kinds of wildcard queries possible:
- `( X, * )` - X that does anything
- `( * , X )` - anything that does X
- `( * , * )` - anything that does anything (aka any relationship)

The "*" wildcard is expressed via `All` entity.

```cpp
w.add(rabbit, ecs::Pair(eats, carrot));
w.add(hare, ecs::Pair(eats, carrot));
w.add(wolf, ecs::Pair(eats, rabbit));

ecs::Query q1 = w.query().all(ecs::Pair(eats, All));
q1.each([]()) {
  // Called for each entity implementing (eats, *) relationship.
  // This can be read as "entity that eats anything".
  // Triggers for rabbit, hare and wolf.
}

ecs::Query q2 = w.query().all(ecs::Pair(All, carrot));
q2.each([]()) {
  // Called for each entity implementing (*, carrot) relationship.
  // This can be read as "anything that has something with carrot".
  // Triggers for rabbit and hare.
}

ecs::Query q3 = w.query().all(ecs::Pair(All, All));
q3.each([]()) {
  // Called for each entity implementing (*, *) relationship.
  // This can be read as "anything that does/has anything".
  // Triggers for rabbit, hare and wolf.
}
```

Relationships can be ended by calling `World::del` (just like it is done for regular entities/components).

```cpp
// Rabbit no longer eats carrot
w.del(rabbit, ecs::Pair(eats, carrot));
```

Whether a relationship exists can be check via `World::has` (just like it is done for regular entities/components).

```cpp
// Checks if rabbit eats carrot
w.has(rabbit, ecs::Pair(eats, carrot));
// Checks if rabbit eats anything
w.has(rabbit, ecs::Pair(eats, All));
```
A nice side-effect of relationships is they allow for multiple components/entities of the same kind be added to one entity.

```cpp
// "eats" is added twice to the entity "rabbit"
w.add(rabbit, ecs::Pair(eats, carrot));
w.add(rabbit, ecs::Pair(eats, salad));
```

Pairs do not need to be formed from tag entities only. You can use components to build a pair which means they can store data, too!
To determine the storage type of Pair(relation, target), the following logic is applied:
1) if "relation" is non-empty, the storage type is rel
2) if "relation" is empty and "target" is non-empty, the storage type is "target"

```cpp
struct Start{};
struct Position{ int x, y; };
...
ecs::Entity e = w.add();
// Add (Start, Position) from component entities.
ecs::Entity start_entity = w.add<Start>().entity;
ecs::Entity pos_entity = w.add<Position>().entity;
w.add(e, ecs::Pair(start_entity, pos_entity));
// Add (Start, Position) pair to entity e using a compile-time component pair.
w.add<ecs::pair<Start, Position>(e);
// Add (Start, Position) pair to entity e using a compile-time component pair
// and set its value. According the rules defined above, the storage type used
// for the pair is Position.
w.add<ecs::pair<Start, Position>(e, {10, 15});

// Create a query matching all (Start, Position) pairs using component entities
ecs::Query q0 = w.query().all( ecs::Pair(start_entity, pos_entity) );
// Create a query matching all (Start, Position) pairs using compile-time
ecs::Query q1 = w.query().all< ecs::pair<Start, Position> >();
```

### Targets
Targets of a relationship can be retrieved via `World::target` and `World::targets`.

```cpp
w.add(rabbit, ecs::Pair(eats, carrot));
w.add(rabbit, ecs::Pair(eats, salad));

// Returns whatever the first found target of the rabbit(eats, *) relationship is.
// In our case it is the carrot entity because it was created before salad.
ecs::Entity first_target = w.target(rabbit, eats);

// Appends carrot and salad entities to the array
cnt::sarr_ext<ecs::Entity, 32> what_rabbit_eats;
w.targets(rabbit, eats, [&what_rabbit_eats](ecs::Entity entity) {
  what_rabbit_eats.push_back(entity);
});
```

### Relations
Relations of a relationship can be retrieved via `World::relation` and `World::relations`.

```cpp
w.add(rabbit, ecs::Pair(eats, carrot));
w.add(rabbit, ecs::Pair(eats, salad));

// Returns whatever the first found relation of the rabbit(*, salad) relationship is.
// In our case it is eats.
ecs::Entity first_relation = w.relation(rabbit, salad);

// Appends eats to the array
cnt::sarr_ext<ecs::Entity, 32> related_to_salad;
w.relations(rabbit, salad, [&related_to_salad](ecs::Entity entity) {
  related_to_salad.push_back(entity);
});
```

> **Visitor mutation rules:** `World::relations` / `relations_if`, wildcard `ecs::All` calls to `World::targets` / `targets_if` and `World::sources` / `sources_if`, and `as_relations_trav*` / `as_targets_trav*` snapshot matching entity ids before invoking the callback (stack-backed up to 16 entries, spilling to heap beyond that), so callbacks may safely add or remove relationships when the world is unlocked and not frozen, and nested read-only traversals (including under `ExecScope` freeze) cannot invalidate iteration. `sources_bfs` / `sources_bfs_if` snapshot cached closures for safe nested read-only traversals as well, while specific-relation `sources*` / `targets*` and `sources_bfs*` still must not structurally mutate the world, modify relationships, or destroy entities inside the callback.

### Entity dependencies
`ecs::Requires` can be used on its own or as a relationship.

Add it directly to an id when that id must stay attached:

```cpp
ecs::World w;
ecs::Entity requiredTag = w.add();
ecs::Entity e = w.add();

w.add(requiredTag, ecs::Requires);
w.add(e, requiredTag);
w.del(e, requiredTag); // does nothing
```

Use `(Requires, target)` when one id depends on another. Adding the first id also adds its dependencies, and those dependencies cannot be removed while they are still needed.

```cpp
ecs::World w;
ecs::Entity rabbit = w.add();
ecs::Entity animal = w.add();
ecs::Entity herbivore = w.add();
ecs::Entity carrot = w.add();
w.add(carrot, ecs::Pair(ecs::Requires, herbivore));
w.add(herbivore, ecs::Pair(ecs::Requires, animal));

// Adding carrot also adds herbivore and animal.
w.add(rabbit, carrot);
const bool isHerbivore = w.has(rabbit, herbivore); // true
const bool isAnimal = w.has(rabbit, animal); // true

// Both dependencies stay while carrot is present.
w.del(rabbit, animal); // does nothing
w.del(rabbit, herbivore); // does nothing

// Carrot itself can still be removed.
w.del(rabbit, carrot); // removes carrot from rabbit
```

### Combination constraints
Entity constrains are used to define what entities can not be combined with others.

```cpp
ecs::World w;
ecs::Entity weak = w.add();
ecs::Entity strong = w.add();
w.add(weak, ecs::Pair(ecs::CantCombine, strong));

ecs::Entity e = w.add();
w.add(e, strong);
// Following line is an invalid operation.
w.add(e, weak);
```

### Exclusivity
Entities can be defined as exclusive. This means that only one relationship with this entity as a relation can exist. Any attempts to create a relationship with a different target replaces the previous relationship.

```cpp
ecs::World w;
// Helper entities defining the state of a wall switch
ecs::Entity on = w.add();
ecs::Entity off = w.add();
// Create the "toggled" entity and define it as exclusive
ecs::Entity toggled = w.add();
w.add(toggled, ecs::Exclusive);

// Create a wall switch entity. There can be only one relationship with {toggled, *} now.
// Therefore, adding {toggled, off} overrides the previous {toggled, on}.
ecs::Entity wallSwitch = w.add();
w.add(wallSwitch, ecs::Pair(toggled, on));
bool isSwitched = w.has(wallSwitch, ecs::Pair{toggled, on}); // true
w.add(wallSwitch, ecs::Pair(toggled, off));
isSwitched = w.has(wallSwitch, ecs::Pair{toggled, on}); // false
```

### Entity inheritance
Entities can inherit from other entities by using the (Is, target) relationship. This is a powerful feature that helps you identify an entire group of entities using a single entity. Pair records do not participate in inheritance.

```cpp
ecs::World w;
ecs::Entity animal = w.add();
ecs::Entity rabbit = w.add();
ecs::Entity wall = w.add();

// Make rabbit an animal.
w.as(rabbit, animal); // the same as w.add(rabbit, ecs::Pair(ecs::Is, animal))

// Check if an entity is inheriting from something
bool animal_is_animal = w.is(animal, animal); // true, the same as w.has(animal, ecs::Pair(ecs::Is, animal))
bool rabbit_is_animal = w.is(rabbit, animal); // true
bool wall_is_animal = w.is(wall, animal); // false

// "in" is the strict variant: it excludes the entity itself.
bool animal_in_animal = w.in(animal, animal); // false
bool rabbit_in_animal = w.in(rabbit, animal); // true

// Iterate everything that is "animal"
ecs::Query q = w.query().is(animal);
q.each([](ecs::Entity entity) {
  // entity = animal, rabbit
});

// Iterate descendants of animal, but exclude animal itself
ecs::Query q2 = w.query().in(animal);
q2.each([](ecs::Entity entity) {
  // entity = rabbit
});
```

`w.query().is(X)` is the query shortcut for "entities considered an `X`", including `X` itself.
`w.query().in(X)` is the strict variant that excludes `X` itself.
If you need to know whether that exact relationship was added on the entity, use the direct form instead of semantic matching.

```cpp
// Check if rabbit stores Pair(Is, animal) directly (does not evaluate inheritance)
bool rabbit_has_direct_animal = w.has_direct(rabbit, ecs::Pair(ecs::Is, animal)); // true

ecs::QueryTermOptions directOpts;
directOpts.direct();

// Match only entities with a directly stored Pair(Is, animal)
ecs::Query q3 = w.query().is(animal, directOpts);
q3.each([](ecs::Entity entity) {
  // entity = rabbit
});
```

>**NOTE:<br/>**
`Pair(Is, X)` can also drive inherited id/data lookup when the id itself is marked with
`Pair(ecs::OnInstantiate, ecs::Inherit)`.

```cpp
ecs::Entity position = w.add<Position>().entity;
w.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
w.add<Position>(animal, {10, 0, 0});

bool rabbit_has_position = w.has<Position>(rabbit); // true
Position rabbit_pos = w.get<Position>(rabbit); // resolves through animal

// Materialize a local override explicitly.
bool createdOverride = w.override<Position>(rabbit); // true
```

Mutable query/system access does the same override step automatically before writing.

[Prefabs](#prefabs) use this same inherited-id mechanism. The prefab section below focuses on instantiation
and prefab-specific rules, but the inheritance rule itself is not prefab-only.

### Component inheritance
A component can count as another component. Mark the base as inheritable and link the derived component to it with `Is`. Every entity that stores the derived component then has the base too. `has`, `get`, `set`, queries, typed iteration, command buffers and observers all see the base, and its data is read straight from the derived column. Nothing is copied.

```cpp
struct Unit {
  GAIA_INHERITABLE(); // Unit can be supplied by derived components
  int hp;
};
// A data base needs a derived layout that starts with the base layout
struct Warrior { int hp; int rage; };
struct Wizard { int hp; int mana; };

ecs::World w;
const auto unit = w.add<Unit>().entity;
w.as(w.add<Warrior>().entity, unit);
w.as(w.add<Wizard>().entity, unit);

ecs::Entity e = w.add();
w.add<Warrior>(e, {100, 5});

bool isUnit = w.has<Unit>(e);  // true
int hp = w.get<Unit>(e).hp;    // 100, read from the Warrior column
w.set<Unit>(e) = {90};         // writes Warrior::hp

// Warrior and Wizard entities both match
w.query().all<Unit>().each([](const Unit& u) {
  // ...
});
```

Runtime components opt in by adding the `ecs::Inheritable` trait to the base entity.

```cpp
ecs::ComponentDesc baseDesc{};
baseDesc.name = "Health";
baseDesc.size = 4;
baseDesc.alig = 4;
const auto health = w.add(baseDesc).entity;
w.add(health, ecs::Inheritable);

ecs::ComponentDesc tankDesc{};
tankDesc.name = "Tank";
tankDesc.size = 12;
tankDesc.alig = 4;
const auto tank = w.add(tankDesc).entity;
w.as(tank, health);

ecs::Entity t = w.add();
w.add(t, tank);
bool hasHealth = w.has(t, health); // true
auto raw = w.get_raw(t, health);   // 4 bytes at the start of the Tank column
```

Things to know:
- Link components before you add the derived component to any entity.
- A derived component must start with the same fields as its base, as `Warrior` and `Wizard` start with `hp` above.
- Chains work. If `Elite` is a `Warrior`, an `Elite` entity is also a `Unit`.
- Observers of `Unit` fire when an entity becomes a `Unit` or stops being one.

Worlds that do not use component inheritance do not get slower. Reading `Unit` through `Warrior` reads the whole `Warrior` row, so keep derived components small if their base is iterated often.

### Prefabs
Prefabs are entities tagged with `ecs::Prefab`. They are excluded from queries by default unless the query mentions `Prefab` explicitly or opts in with `match_prefab()`.

```cpp
ecs::World w;
ecs::Entity prefab = w.prefab();
ecs::Entity instance = w.add();

w.add<Position>(prefab, {1, 0, 0});
w.as(instance, prefab);
w.add<Position>(instance, {2, 0, 0});

// Default queries skip prefab entities.
ecs::Query q = w.query().all<Position>().is(prefab);
q.each([](ecs::Entity entity) {
  // entity = instance
});

// Match prefab entities explicitly.
ecs::Query q2 = w.query().all<Position>().is(prefab).match_prefab();
q2.each([](ecs::Entity entity) {
  // entity = prefab, instance
});

// Or query prefabs directly.
ecs::Query q3 = w.query().all(ecs::Prefab);
q3.each([](ecs::Entity entity) {
  // entity = prefab
});
```

You can create prefabs either with `w.prefab()` or by marking an existing entity through `w.build(entity).prefab()`.

To instantiate a prefab as a normal entity:

```cpp
ecs::Entity instance = w.instantiate(prefab);

// The instance is not a prefab itself.
bool isPrefab = w.has_direct(instance, ecs::Prefab); // false

// The instance directly inherits from the prefab.
bool directInstance = w.has_direct(instance, ecs::Pair(ecs::Is, prefab)); // true
```

You can also instantiate the prefab under an existing parent:

```cpp
ecs::Entity scene = w.add();
ecs::Entity instance = w.instantiate(prefab, scene);
```

Or spawn multiple root instances at once:

```cpp
w.instantiate_n(prefab, 10);
w.instantiate_n(prefab, scene, 10);
w.instantiate_n(prefab, 10, [](ecs::CopyIter& it) {
  auto entityView = it.view<ecs::Entity>();
  // You can also access the copied root-instance components in batches
  auto posView = it.view<Position>();
  GAIA_EACH(it) {
    // Do something with the spawned root instances
    // ...
  }
});
```

All `instantiate(...)` and `instantiate_n(...)` overloads follow the same rules:
- prefab names are not copied to spawned instances
- `Override`, `Inherit`, and `DontInherit` are applied per spawned instance
- recursively instantiated prefab children are attached under each spawned root through the hierarchy relation used by the prefab child

To find the instance entity that came from a prefab child, keep the spawned root and call `find_prefab_instance(rootInstance, prefabChild)`. Passing the root prefab returns the root instance. Passing a nested child prefab walks the instance's `Parent` and `ChildOf` subtree and returns the matching descendant. Missing prefab children return `EntityBad`.

For bulk spawns, the `instantiate_n(...)` callback reports the spawned root instances. Call `find_prefab_instance(rootInstance, prefabChild)` for each root you keep. The lookup follows `Parent` and `ChildOf` descendants and matches the direct `Pair(ecs::Is, prefabChild)` edge created by instantiation, so it does not depend on copied names. If you need custom filtering or ordering, traverse with the relation-explicit `sources(...)` or `sources_bfs(...)` helpers directly.

Locked queries and systems cannot call `World::instantiate` or `instantiate_n` because those are structural mutations. Queue the same spawn through a command buffer:

```cpp
q.each([&](ecs::Iter& it) {
  ecs::CommandBufferST& cb = it.cmd_buffer_st();
  auto instance = cb.instantiate(prefab);
  cb.set<Position>(instance, {1, 2, 3});
});
```

`CommandBufferST` and `CommandBufferMT` expose `instantiate` and `instantiate_n` with the same Prefab, `Is`, name, OnInstantiate, and recursive child rules as the World API. `instantiate` returns a temporary entity handle, like `add` and `copy`. Per-instance writes are recorded against that handle. `instantiate_n` invokes its callback immediately while recording, with those temporary handles. `CopyIter` callbacks stay World-only. Prefab children are not exposed as temporaries; after commit, look them up with `find_prefab_instance(rootInstance, prefabChild)`.

Instantiation keeps the prefab relationship but intentionally strips prefab-only identity details from the new entity:
* `ecs::Prefab` is not copied to the instance
* `EntityDesc` is not copied, so prefab names stay unique
* the instance gets a direct `Pair(ecs::Is, prefab)` edge instead of copying the prefab's direct `Is` edges
* parented overloads attach `Pair(ecs::Parent, parent)` to each new root instance
* prefab children attached through `ecs::Parent` or `ecs::ChildOf` are instantiated recursively under each new root instance with the same hierarchy relation

If the source entity is not tagged with `ecs::Prefab`, `instantiate(...)` falls back to `copy(...)`
and `instantiate_n(...)` falls back to `copy_n(...)`. The parented overloads still attach the
requested `ecs::Parent` relationship in that fallback path. Exact pair records are valid sources.
A Prefab-tagged pair record still drops `ecs::Prefab` and copies data, but it does not receive
`Pair(ecs::Is, pair)` because nested pairs are not representable.

Only children that are themselves tagged with `ecs::Prefab` are instantiated recursively. Plain `Parent` children under a prefab are ignored.

Inherited-id behavior for `Is`-based relationships is configured on the id itself with
`Pair(ecs::OnInstantiate, policy)`. Prefab instantiation uses the same policy:

```cpp
ecs::Entity position = w.add<Position>().entity;
w.add(position, ecs::Pair(ecs::OnInstantiate, ecs::DontInherit));
```

Currently supported policies:
* `ecs::Override` - default behavior, copy the prefab-owned id onto the instance
* `ecs::Inherit` - do not copy the id, resolve `has`/`get` through the prefab chain until the instance overrides it locally
* `ecs::DontInherit` - skip the id during instantiation and do not resolve it through the prefab chain

Typed queries and typed systems also resolve inherited prefab data and create a local override on first mutable access.

`ecs::Iter` fallback accessors (`view_any`, `view_any_mut`, `sview_any_mut`, `view_auto_any`, `sview_auto_any`) also resolve inherited prefab data and create a local override on first mutable access.

This applies to table, sparse, AoS and SoA component layouts. Mutable inherited query access always turns into a local override on the instance before the write is applied, so the prefab source data stays unchanged.

If you want to take ownership explicitly without going through a write side effect, use `override`:

```cpp
ecs::Entity instance = w.instantiate(prefab);

bool changed = w.override<Position>(instance);
// or:
bool changedById = w.override(instance, positionEntity);
```

`override` returns `true` only when it actually creates a new local copy. If the instance already owns the id, there is no inherited source to copy from, or an attachment policy rejects the addition, it returns `false`.

The typed and id-based forms also work for sparse prefab data. That includes runtime-registered sparse ids when the store already has typed data attached to the prefab source.

Observers use the same matching rules. Instantiating a prefab can therefore trigger observers for inherited ids when the new instance matches the observer query semantically.

To propagate additive prefab edits to existing non-prefab instances, use:

```cpp
uint32_t changes = w.sync(prefab);
```

This adds missing copied ids to existing instances and spawns missing prefab children under existing instances.
It does not overwrite already owned instance data and it does not remove existing children.
When `sync(prefab)` creates new copied ids or spawns new child instances, normal `OnAdd` observers fire for those additions.

Inherited removals already take effect through normal semantic lookup, because `ecs::Inherit` data is not stored on the instance in the first place. Removing an inherited id from the prefab therefore makes existing instances stop resolving it.
Normal `OnDel` observers also fire for those inherited removals when an existing instance stops matching because the prefab source data disappeared.

By contrast, `sync(prefab)` is intentionally non-destructive for owned instance state:
- copied `ecs::Override` data already owned by an instance is kept
- existing instantiated child entities are kept even if the source prefab child is later removed from the prefab tree

Because that sync is non-destructive, those retained children do not emit `OnDel` during `sync(prefab)` either. `OnDel` is only emitted when an instance actually stops matching, such as when inherited prefab data is removed from the source and disappears semantically on the instance.

### Cleanup rules
When deleting an entity we might want to define how the deletion is going to happen. Do we simply want to remove the entity or does everything connected to it need to get deleted as well? This behavior can be customized via relationships called cleanup rules.

Cleanup rules are defined as ecs::Pair(Condition, Reaction).

Condition is one of the following:
* `OnDelete` - deleting an entity/pair
* `OnDeleteTarget` - deleting a pair's target

Reaction is one of the following:
* `Remove` - removes the entity/pair from anything referencing it
* `Delete` - delete everything referencing the entity
* `Error` - error out when deleted

The default behavior of deleting an entity is to simply remove it from the parent entity. This is an equivalent of Pair(OnDelete, Remove) relationship pair attached to the entity getting deleted.

Additionally, a behavior which can not be changed, all relationship pairs formed by this entity need to be deleted as well. This is needed because entity ids are recycled internally and we could not guarantee that the relationship entity would be be used for something unrelated later.

All core entities are defined with (OnDelete,Error). This means that instead of deleting the entity an error is thrown when an attempt to delete the entity is made. 

```cpp
ecs::Entity rabbit = w.add();
ecs::Entity hare = w.add();
ecs::Entity eats = w.add();
ecs::Entity carrot = w.add();
w.add(rabbit, ecs::Pair(eats, carrot));
w.add(hare, ecs::Pair(eats, carrot));

// Delete the rabbit. Everything else is unaffected.
w.del(rabbit);
// Delete eats. Deletes eats and all associated relationships.
w.del(eats); 
```

Creating custom rules is just a matter of adding a relationship to an entity.

```cpp
ecs::Entity bomb_exploding_on_del = w.add();
w.add(bomb_exploding_on_del, ecs::Pair(OnDelete, Delete));

// Attach a bomb to our rabbit
w.add(rabbit, bomb_exploding_on_del);

// Deleting the bomb will take out all entities associated with it. Rabbit included.
w.del(bomb_exploding_on_del); 
```

An entity deleted by a cleanup rule is deleted the same way as one deleted on its own: its own cleanup rules apply to everything referencing it, its name and alias are released, and its id is recycled. Two exceptions: a rule deletes the entity's components even while an [ecs::SafeEntity](#safeentity) references it, and an entity marked (OnDelete, Error) or (OnDeleteTarget, Error) that a rule reaches is reported as an error and keeps its record.

### Hierarchies

Two different hierarchy styles are supported: `ChildOf` and `Parent`. If you are not sure which one to use, start with `Parent`.

`ChildOf` entity can be used to express a physical hierarchy. It uses the (OnDeleteTarget, Delete) relationship so if the parent is deleted, all its children are deleted as well.

```cpp
ecs::Entity parent = w.add();
ecs::Entity child1 = w.add();
ecs::Entity child2 = w.add();
w.add(child1, ecs::Pair(ecs::ChildOf, parent));
w.add(child2, ecs::Pair(ecs::ChildOf, parent));

// Deleting parent deletes child1 and child2 as well.
w.del(parent); 
```

Properties of `ChildOf`:
- fragmenting hierarchy
- part of archetype identity
- good when parenthood is part of the entity's physical or structural identity
- adding/removing it can fragment archetypes when many entities differ only by parent
- supports cached top-down breadth-first query ordering with `query().depth_order(ecs::ChildOf)`
- disabled-subtree pruning on `query().depth_order(ecs::ChildOf)` is handled at archetype level because `ChildOf` is the built-in fragmenting hierarchy relation: it is traversable, exclusive, and part of archetype identity, so every row in the archetype shares the same direct parent and therefore the same ancestor chain

Use `ChildOf` only when you explicitly want physical ownership / structural hierarchy semantics:
- parent deletion should own child lifetime
- hierarchy membership should be part of archetype identity
- the hierarchy is part of the entity's structural shape, not just organization
- relatively shallow physical hierarchies where structural matching is the main priority

For deep hierarchies, `Parent` is usually the better starting point. Its traversal path scales better and it avoids creating many archetypes that differ only by parent. `ChildOf` is still useful there if you explicitly need structural ownership semantics, but it is no longer the default recommendation.

```cpp
ecs::Entity root = w.add();
ecs::Entity child = w.add();

// Physical hierarchy. Fragmenting.
w.add(child, ecs::Pair(ecs::ChildOf, root));

ecs::Entity logicalRoot = w.add();
ecs::Entity logicalChild = w.add();

// Logical hierarchy. Non-fragmenting.
w.add(logicalChild, ecs::Pair(ecs::Parent, logicalRoot));
```

Properites of `Parent`:
- non-fragmenting hierarchy
- stored outside archetypes
- good for logical or organizational hierarchies where reducing archetype movement matters more than pure structural query speed
- per-entity traversal through `Parent` avoids `ChildOf` archetype movement, but direct query terms over `Parent` are still less archetype-friendly than `ChildOf`
- use `query().order_by(ecs::Parent, ecs::TravOrder::Down)` or `query().order_by<ecs::Parent_>(ecs::TravOrder::Down)` for traversal. `depth_order(...)` is for fragmenting cached ordering and is not the right tool for `Parent`

More generally, hierarchy semantics come from traversable exclusive parent-chain relations. `ChildOf` and `Parent` are the native built-ins:
- `ChildOf`: hierarchy + fragmenting, so cached `depth_order(...)` can work at archetype level
- `Parent`: hierarchy + non-fragmenting, so `order_by(...)` is the supported path

Use `Parent` for:
- prefab ownership
- UI trees
- editor hierarchies
- logical grouping
- cases where "same entity, different parent" should not create different archetypes
- deep hierarchies where traversal cost and archetype fragmentation matter more than purely structural matching

Pros and cons:

| Hierarchy | Pros | Cons | Recommended use |
|---|---|---|---|
| `ChildOf` | Best when parenthood is part of structural identity and ownership | More archetype fragmentation, less suitable for deep or highly dynamic hierarchies | Physical/world hierarchy |
| `Parent` | Better default for logical hierarchies, lower fragmentation, better suited to deep hierarchies | Less purely structural in query execution | Logical/editor/prefab/UI hierarchy |


## Shared data
Shared payload belongs on a group entity. Occupancy is a relation. That keeps one addressable owner for the data, so `GAIA_STORAGE(Sparse)` and ordinary component APIs apply to the group rather than to a chunk.

Use a built-in hierarchy when the group is a parent:

```cpp
ecs::Entity cell = w.add();
w.add<GridPosition>(cell, {1, 0});

w.add(e1, ecs::Pair(ecs::ChildOf, cell));
w.add(e2, ecs::Pair(ecs::ChildOf, cell));
```

`Parent` is the same idea when the grouping should stay out of archetype identity. For a partition key that is not a hierarchy, use an exclusive custom relation so each occupant has one group at a time:

```cpp
ecs::Entity inCell = w.add();
w.add(inCell, ecs::Exclusive);

ecs::Entity cell = w.add();
w.add<GridPosition>(cell, {1, 0});

w.add(e1, ecs::Pair(inCell, cell));
w.add(e2, ecs::Pair(inCell, cell));
```

See [Hierarchies](#hierarchies) and [Exclusivity](#exclusivity).

## Delayed execution
Sometimes you need to delay executing a part of the code for later. This can be achieved via command buffers.

A command buffer records requests for later execution. Optimizing buffers apply the merging rules below; plain buffers replay every request in recorded order.

Typically you use them when there is a need to perform structural changes (adding or removing an entity or component, copying an entity, or instantiating a prefab) while iterating queries.

Performing an unprotected structural change is undefined behavior and most likely crashes the program. However, using a command buffer you can collect all requests first and commit them when it is safe later.

You can use either a command buffer provided by the iterator or one you created. `ecs::CommandBufferST` and `ecs::CommandBufferMT` optimize recorded commands by merging and batching them. `ecs::CommandBufferPlainST` and `ecs::CommandBufferPlainMT` provide the same recording API and payload serialization, with no sorting, merging, cancellation or batching. ST buffers are for one thread; MT buffers serialize access with a spin lock. The choice is made by the buffer type, with no runtime mode switch. Iterator-provided buffers use the optimizing types.

The command buffer provided by the iterator is committed in a safe manner when the world is not locked for structural changes, and is a recommended way for queuing commands.

```cpp
// Command buffer from the iterator. Commands are applied automatically when
// the iteration is over in a safe manner (takes into account other threads
// and only applies the changes when no ECS threads are doing changes).
// This is the recommended way for most use cases.
ecs::Query q = w.query().all<Position>();
q.each([&](ecs::Iter& it) {
  ecs::CommandBufferST& cb = it.cmd_buffer_st();

  auto vp = it.view<Position>();
  GAIA_EACH(it) {
    if (p[i].y < 0.0f) {
       // Queue entity e for deletion if its Y position falls below zero
      cb.del(e);
    }
  }
});
// Once the world is ready, usually where iterations are finished, the changes are committed automatically.
// This includes entity-seeded queries, not only chunk iteration.
```

With custom command buffer you need to manage things yourself. However, if might come handy in situations where things are fully under your control.

```cpp
ecs::World w;
...
// Custom command buffer
ecs::CommandBufferST cb(w);
q.each([&](Entity e, const Position& p) {
  if (p.y < 0.0f) {
    // Queue entity e for deletion if its Y position falls below zero
    cb.del(e);
  }
});
// Make the queued command happen
cb.commit();
```

To replay every request, construct a plain buffer and commit it at a safe point:

```cpp
ecs::CommandBufferPlainST cb(w);
cb.del<Position>(e);
cb.add<Position>(e, Position{1, 2, 3});
cb.commit();
```

Plain commit preserves order across components and entities. A copy sees source mutations recorded before that copy; creation followed by deletion still creates and deletes the entity, including the intermediate notifications. Each instantiate record calls `World::instantiate` separately. Requests must form a valid sequence of `World` operations: a deleted entity cannot be used afterwards, and `set` requires the component to be present. Temporary handles may only be used in the buffer and batch that created them. MT recording order is lock acquisition order; competing threads have no predetermined order.

Plain buffers avoid reduction overhead but perform every recorded mutation. Optimizing buffers can eliminate repeated writes and combine eligible table-component changes into one entity move. Measure recording plus commit for the actual workload when choosing between them; command count, storage, observers and recording order affect the tradeoff.

If you try to make an unprotected structural change with GAIA_DEBUG enabled (set by default when Debug configuration is used) the framework will assert letting you know you are using it the wrong way.

>**NOTE:<br/>** 
There is one situation to be wary about with command buffers. Function `add` accepting a component as template argument needs to make sure that the component is registered in the component cache. If it is not, it will be inserted. Registering a component is a structural change, so it is not safe while the world is locked for query or system iteration. As a result, component registration must be completed before recording from multiple threads, for both optimizing and plain buffers. To avoid both cases, make sure that component T has been registered in the world already. If you already added the component to some entity before, everything is fine. If you did not, call this before you run your system or query:
```cpp
// Register the component YourComponent in the world
world.add<YourComponent>();
```
>Technically, template versions of functions `set` and `del` experience a similar issue. However, calling neither `set` nor `del` makes sense without a previous call to `add`. Such attempts are undefined behaviors (and reported by triggering an assertion).

Relationship payloads use the same add/set data ops as components. `cb.add(entity, pair, value)` and `cb.set(entity, pair, value)` queue a write on the owner for that exact pair, matching `World::add(entity, pair, value)`. Structural `cb.add(entity, pair)` still attaches the pair without a payload. `cb.add<T>(pair, value)` writes component `T` on the pair record itself.

Payload arguments are standalone C++ values, including types with a SoA layout. The command buffer serializes those values when recording and restores them into the component's storage layout at commit. Sparse payload construction remains in the sparse store; chunk transitions do not construct sparse data in table storage.

### Command Merging rules
The following rules apply to `CommandBufferST` and `CommandBufferMT`. Plain buffers do not merge or cancel requests.

#### Entity Merging
| Sequence | Result |
|-----------|---------|
| `add(e)` + `del(e)` | No effect — entity never created |
| `copy(src)` + `del(copy)` | No effect — copy canceled |
| `instantiate(prefab)` + `del(instance)` | No effect — instance never spawned |
| `add(e)` + component ops + `del(e)` | No effect — full chain canceled |
| `del(e)` on an existing entity | Entity removed normally |

#### Component Merging
For each entity and component, a group containing a delete is reduced **in recorded order**, starting from membership at commit time. A delete ends the preceding component lifetime and discards its payload; a later add starts a new lifetime. Add/set-only groups still merge using the last recorded payload. Redundant deletes of an absent component within a merged group are skipped.

| Sequence | Result (when removal is allowed) |
|-----------|---------|
| `add<T>(e)` + `set<T>(e, value)` | Collapsed into `add<T>(e, value)` |
| `add<T>(e, value1)` + `set<T>(e, value2)` | Only the last value is used |
| `add<T>(e)` + `del<T>(e)` | Component absent, whether initially present or absent |
| `add<T>(e, value)` + `del<T>(e)` | Component absent, the discarded payload need not be written |
| `del<T>(e)` + `add<T>(e, value)` | Component present with the new value |
| `del<T>(e)` + `add<T>(e)` | Component present with normal fresh initialization |
| `set<T>(e, value1)` + `set<T>(e, value2)` | Only the last value is used |
| `set<T>(e, value)` + `del<T>(e)` | Component absent; observers/hooks retain preceding write visibility |

For example, if `T` already holds `1`, `cb.del<T>(e); cb.add<T>(e, T{2}); cb.commit();` produces `2`, matching direct `World::del` followed by `World::add`. A bare re-add after an accepted deletion does not reuse an earlier payload. As with `World::set`, `set` requires a present component: after a successful removal, record an add before setting it again.

Ordinary unobserved components apply only the surviving change: absent-to-absent groups do nothing, present-to-absent groups remove once, and present-to-present groups with a surviving payload reinitialize and write in place. A bare re-add also initializes in place when eligible; trivially default-constructed types receive no writes, as with normal default initialization. Intermediate writes and constructor calls may be omitted by reduction.

A leading sequence of independent table-component groups on the same entity can share one `World::EntityBuilder` commit. The buffer checks that prefix before applying its final structural changes, moves the entity at most once for the prefix, then restores surviving payloads and reinitializes existing delete/re-add lifetimes. This reduces relocation of retained components as well as intermediate structural changes. The batch uses fixed inline storage up to the archetype component limit. The first group beyond that limit or with unsupported storage or behavior starts a suffix that uses the existing per-component path. Sparse or non-fragmenting storage, pairs, core ids, hooks, applicable observers, nontrivial destruction, and empty tags with custom constructors end the eligible prefix. World-wide dependency/combination policies or structural observers disable batching.

Pairs, core ids, active hooks, and policy-sensitive groups retain ordered World replay. Components with nontrivial destruction and empty tags with custom constructors also retain replay. Worlds with `Requires` dependency or `CantCombine` policies, or any structural observers, conservatively use that replay path; an applicable `OnSet` observer also requires replay. This preserves required-component side effects, removal restrictions and observer/hook payload visibility, at the cost of the actual intermediate mutations. Entity creation/deletion cancellation remains as described above.

These rules apply to both ST and MT buffers. In an MT buffer, recording order is the order in which calls acquire the buffer lock; competing threads do not have a predetermined order.

Relationship operations retain their recorded order within each entity. Only consecutive requests for the same exact pair in that relationship sequence are merged; a request for another pair (including a wildcard) separates the groups.

Commit still allocates surviving entity creations/copies/instances first, applies reduced component groups, then deletes entities. Reduction may omit intermediate writes, initialization and structural changes when they do not affect the retained ECS state or registered observers/hooks. Commit does not promise global replay of every `World` call across entities and components.

## Systems
### System basics
Systems are were your programs logic is executed. This usually means logic that is performed every frame / all the time. You can either spin your own mechanism for executing this logic or use the build-in one.

Creating a system is very similar to creating a [query](#query). In fact, the built-in systems are queries internally. Ones which are performed at a later point in time. For each system an entity is created. Deleting or relocating a system entity while it executes is safe. Copying a system entity leaves the copy unbound because system callbacks are move-only.

Systems expose the same query cache controls as plain queries. By default a system keeps cached query state locally. Use `scope(ecs::QueryCacheScope::Shared)` only when many identical system query shapes are rebuilt and you want them to reuse one shared cache entry. Use `kind(ecs::QueryCacheKind::None)` only for advanced cases where you explicitly want an uncached system query.

```cpp
SystemBuilder mySystem = w.system()
  // Set a name for the system (optional)
  .name("PosAndVelSystem")
  // System considers all entities with Position and Velocity components.
  // Position is mutable.
  .all<Position&>()
  .all<Velocity>()
  // Logic to execute every time the system is invoked.
  .on_each([&sys1_cnt](Position& p, const Velocity& v) {
    p.x += v.x * dt;
    p.y += v.y * dt;
    p.z += v.z * dt;
  });

// Retrieve the entity representing the system.
Entity mySystemEntity = mySystem.entity();
// Disable the entity. This effectively disables the system.
w.enable(mySystemEntity, false);
// Enable the entity. This effectively makes the system runnable again.
w.enable(mySystemEntity, true);
// System is an entity. Therefore, it is easy to change its name at any point.
w.name("MoveSystem");
```

Systems can also carry a user-owned context pointer. It is stored on the system's underlying query, so the ownership, cache, and iterator access rules are the same as query context above.

```cpp
MoveSettings settings{1.0f / 60.0f};

w.system()
  .ctx(&settings)
  .all<Position&>()
  .all<Velocity>()
  .on_each([](ecs::Iter& it) {
    auto* settings = static_cast<MoveSettings*>(it.ctx());
    // Use settings while iterating the system's query result.
  });
```

The system can be run manually or automatically.

```cpp
// Run the system manually.
mySystem.exec();

// Call each system when the time is right.
w.update();
```
Letting systems run via **World::update** automatically is the preferred path. Gaia-ECS can resolve system order, phase boundaries, and safe parallel work for you.

If an external engine loop calls `w.systems_run()` directly, call `w.frame_cleanup()` and then `w.frame_end()` once per frame. `frame_cleanup()` finalizes deferred deletion and garbage collection without running systems again. `frame_end()` flushes logs and emits the profiler frame marker.

A fixed-step loop can run one phase at a time without collecting every enabled system and without adding or removing a tick component to gate work:

```cpp
w.systems_run(phaseSim);
w.systems_run(phaseView);
w.frame_cleanup();
w.frame_end();
```

`World::systems_run(phase)` runs only systems assigned to that phase with `SystemBuilder::phase(phase)`. It does not run other phases, descendant phases, or unphased systems. Intra-phase `DependsOn` order matches that phase's slice of a full `systems_run()` pass.

### System dependencies
`World::update()` uses a clear rule for system `DependsOn`:

```cpp
w.add(first.entity(), ecs::Pair{DependsOn, second.entity()});
```

This means `first` runs before `second`.

When there are several levels of dependencies, Gaia-ECS runs the deepest systems first and then walks back to the parent system. Systems at the same level are ordered by entity id. Creating the systems in the same order as the example below gives the same order every run.

This is separate from query `depth_order(...)`. Query `depth_order(...)` is still top-down breadth-first ordering for matching entities. System scheduling uses bottom-up depth-first order because smaller work steps usually need to finish before the system that depends on them. Systems without a phase use this same rule.

`DependsOn` cycles between systems or phases are invalid. Gaia-ECS keeps their fallback order deterministic so release builds can continue safely.

Example dependency setup:

```text
A0  DependsOn A
A0x DependsOn A0
A0y DependsOn A0

B0  DependsOn B
B0x DependsOn B0
B1  DependsOn B
B1x DependsOn B1
B1y DependsOn B1

C0  DependsOn C
C0x DependsOn C0
C0y DependsOn C0
C0z DependsOn C0
```

The systems run in this order:

```text
A0x, A0y, A0, A,
B0x, B0, B1x, B1y, B1, B,
C0x, C0y, C0z, C0, C
```

Use phases when several systems need to share a schedule boundary. A phase is a normal entity. Order phase entities with `DependsOn`, then attach systems with `SystemBuilder::phase(...)`.

`SystemBuilder::phase(phase)` adds both relationships Gaia-ECS needs:

```text
(ChildOf, phase)
(DependsOn, phase)
```

Phase boundaries are strict. Gaia-ECS submits, waits for, and deletes all pending jobs from one phase before starting the next phase. Inside one phase, explicit system `DependsOn` edges use the same bottom-up depth-first order. Systems without `DependsOn` inside the phase are ordered by entity id. Access metadata decides which parallel jobs inside that phase need scheduler dependency edges.

```cpp
Entity rootPhase = w.add();
Entity deepPhase = w.add();
w.add(deepPhase, ecs::Pair{DependsOn, rootPhase});

w.system()
  .phase(deepPhase)
  .all<Position&>()
  .all<const Velocity>()
  .mode(ecs::QueryExecType::Parallel)
  .on_each([](ecs::Iter& it) {
    // Runs in deepPhase before rootPhase starts.
  });

w.system()
  .phase(rootPhase)
  .all<const Position>()
  .mode(ecs::QueryExecType::Parallel)
  .on_each([](ecs::Iter& it) {
    // Runs after deepPhase is complete.
  });
```

### System jobs
Systems with a parallel execution mode (`Parallel`, `ParallelPerf`, or `ParallelEff`) are prepared as scheduler jobs during `World::update()` when the active scheduler supports the deferred API (`add`, `add_par`, `submit`, `dep`, `wait`, and `del`). Gaia-ECS adds dependency edges between jobs in the same phase when their query access metadata conflicts. It then submits the prepared jobs and waits at phase or dependency barriers.

```cpp
w.system()
  .all<Position&>()       // inferred write access to Position
  .all<const Velocity>()  // inferred read access to Velocity
  .mode(ecs::QueryExecType::Parallel)
  .on_each([](ecs::Iter& it) {
    // Runs as scheduler work during World::update().
  });

w.system()
  .all<const Bounds>()
  .reads<NavigationGrid>() // custom read outside the query terms
  .mode(ecs::QueryExecType::Parallel)
  .on_each([](ecs::Iter& it) {
  });

w.update();
```

Systems that use the default serial mode, systems marked with `main_thread()`, or worlds whose scheduler adapter cannot create deferred dependency-ready work run on the main thread. A main-thread system is a barrier: pending scheduler jobs are completed before it runs, and following parallel systems are prepared after it finishes.

For explicit ordering inside one phase, keep using the `DependsOn` relationship between system entities. `World::update()` uses the same bottom-up depth-first order inside the phase. Phase boundaries are hard scheduler barriers. Access metadata only decides which parallel systems inside the same batch need scheduler dependency edges.

```cpp
auto upload = w.system()
  .all<const MeshUpload>()
  .main_thread()
  .on_each([](ecs::Iter& it) {
    // Main-thread-only graphics API calls.
  });
```

For custom phase builders or external engine graphs, add queries as deferred jobs and wire dependencies using the same access metadata:

```cpp
auto move = w.query().all<Position&>().all<const Velocity>();
auto bounds = w.query().all<Bounds&>();

auto moveJob = move.job([](ecs::Iter& it) { /* ... */ }, ecs::QueryExecType::Parallel);
auto boundsJob = bounds.job([](ecs::Iter& it) { /* ... */ }, ecs::QueryExecType::Parallel);

if (!move.can_run_parallel(bounds))
  boundsJob.dep(moveJob); // moveJob completes before boundsJob.

moveJob.submit();
boundsJob.submit();
boundsJob.wait();
moveJob.wait();
boundsJob.del();
moveJob.del();
```

`SchedJob::wait()` does not submit work. Submit explicitly before waiting.

### System callbacks and command buffers
System callbacks can queue structural changes with `Iter::cmd_buffer_st()`. This includes adding or removing already-registered components on the entities matched by the current query, and instantiating prefabs. Gaia-ECS commits that command buffer after the system query finishes and the world is unlocked.

A later system in the same `World::update()` or `systems_run()` call can see those changes if it runs after the producer. This works across phase boundaries too. A phase boundary is a scheduler barrier, so commands from the earlier phase are committed before the later phase runs.

```cpp
struct NeedsAgent {};
struct TransportAgent {};

// Register components before the system runs.
w.add<NeedsAgent>();
w.add<TransportAgent>();

auto produceAgents = w.system()
  .all<NeedsAgent>()
  .on_each([](ecs::Iter& it) {
    ecs::CommandBufferST& cb = it.cmd_buffer_st();
    auto entities = it.view<ecs::Entity>();

    GAIA_EACH(it) {
      cb.add<TransportAgent>(entities[i]);
    }
  });

auto consumeAgents = w.system()
  .all<TransportAgent>()
  .on_each([](ecs::Iter& it) {
    // Sees TransportAgent in the same update after produceAgents runs.
  });

w.add(produceAgents.entity(), ecs::Pair{ecs::DependsOn, consumeAgents.entity()});
w.update();
```

A system callback can also run another retained Gaia query. This is useful when the system is triggered by one query, but the real work happens over a different cached query. For example, a tick system can run a retained query over gameplay entities. Writes made by that nested query are applied immediately. Later systems in the same `World::update()` or `systems_run()` call can see them if they run after the producer.

```cpp
struct SimTick {};
struct TripNeed {
  uint32_t requests = 0;
};

w.add<SimTick>();
w.add<TripNeed>();

auto tripNeeds = w.query().all<TripNeed&>();
struct RequestProducerCtx {
  ecs::Query* tripNeeds;
};
RequestProducerCtx requestCtx{&tripNeeds};

auto produceRequests = w.system()
  .ctx(&requestCtx)
  .all<SimTick>()
  .writes<TripNeed>() // Scheduling metadata for work done by the nested query.
  .on_each([](ecs::Iter& tickIt) {
    auto& ctx = *static_cast<RequestProducerCtx*>(tickIt.ctx());

    ctx.tripNeeds->each([](ecs::Iter& tripIt) {
      auto needs = tripIt.view_mut<TripNeed>();
      GAIA_EACH(tripIt) {
        ++needs[i].requests;
      }
    });
  });
```

Declare custom reads or writes on the outer system for component data used only by the nested query. Gaia-ECS cannot infer that from the outer system's own terms.

Do not make direct structural changes inside the callback. Queue them with the iterator command buffer, or use your own command buffer and commit it after query iteration.

When moving existing application work into Gaia systems, move dependent producer and consumer work together. A direct Gaia consumer sees the world as it exists when that system runs. It cannot see changes that the application still keeps in an external queue.

Good migration shapes:

- move the producer into a Gaia system before moving direct consumers that depend on it.
- move the whole producer/consumer chain into Gaia phases.
- or keep the consumer outside Gaia until the producer commits before Gaia systems run.

If a producer must stay outside Gaia, run it and commit its command buffer before the dependent Gaia system runs. If it runs after `systems_run()`, Gaia systems will not see its changes until the next update.

## Data layouts
By default, all data inside components are treated as an array of structures (AoS).
This is the natural behavior of the language and what you would normally expect.

Consider the following component:

```cpp
struct Position {
  float x, y, z;
};
```

If we imagine an ordinary array of 4 such Position components they are organized like this in memory: xyz xyz xyz xyz.

However, in specific cases, you might want to consider organizing your component's internal data as a structure or arrays (SoA): xxxx yyyy zzzz.

To achieve this you can tag the component with a GAIA_LAYOUT of your choosing. By default, GAIA_LAYOUT(AoS) is assumed.

```cpp
struct Position {
  GAIA_LAYOUT(SoA); // Treat this component as SoA
  float x, y, z;
};
```

If used correctly this can have vast performance implications. Not only do you organize your data in the most cache-friendly way this usually also means you can simplify your loops which in turn allows the compiler to optimize your code better.

```cpp
struct PositionSoA {
  GAIA_LAYOUT(SoA);
  float x, y, z;
};
struct VelocitySoA {
  GAIA_LAYOUT(SoA);
  float x, y, z;
};
...

ecs::Query q = w.query()
  .all<PositionSoA&>()
  .all<VelocitySoA>;

q.each([](ecs::Iter& it) {
  // Position
  auto vp = it.view_mut<PositionSoA>(); // read-write access to PositionSoA
  auto px = vp.set<0>(); // continuous block of "x" from PositionSoA
  auto py = vp.set<1>(); // continuous block of "y" from PositionSoA
  auto pz = vp.set<2>(); // continuous block of "z" from PositionSoA

  // Velocity
  auto vv = it.view<VelocitySoA>(); // read-only access to VelocitySoA
  auto vx = vv.get<0>(); // continuous block of "x" from VelocitySoA
  auto vy = vv.get<1>(); // continuous block of "y" from VelocitySoA
  auto vz = vv.get<2>(); // continuous block of "z" from VelocitySoA

  // Handle x coordinates
  GAIA_EACH(it) px[i] += vx[i] * dt;
  // Handle y coordinates
  GAIA_EACH(it) py[i] += vy[i] * dt;
  // Handle z coordinates
  GAIA_EACH(it) pz[i] += vz[i] * dt;
});
```

You can even use SIMD intrinsics now without a worry.
Note, this is just an example not an optimal way to rewrite the loop.
Also, most compilers will auto-vectorize this code in release builds anyway.
The code below uses x86 SIMD intrinsics:

```cpp
...
auto process_data = [](float* p, const float* v, const uint32_t cnt) {
  uint32_t i = 0;
  // Process SSE-sized blocks first
  for (; i < cnt; i+=4) {
    const auto pVec = _mm_load_ps(p + i);
    const auto vVec = _mm_load_ps(v + i);
    const auto respVec = _mm_fmadd_ps(vVec, dtVec, pVec);
    _mm_store_ps(p + i, respVec);
  }
  // Process the rest of the elements
  for (; i < cnt; ++i) p[i] += v[i] * dt;
}

// Handle x coordinates
process_data(px.data(), vx.data(), it.size());
// Handle y coordinates
process_data(py.data(), vy.data(), it.size());
// Handle z coordinates
process_data(pz.data(), vz.data(), it.size());
...
```

Different layouts use different memory alignments. **GAIA_LAYOUT(AoS)** keeps the natural alignment of the component (`alignof(T)`), so over-aligned types such as `struct alignas(16) Vec4` are stored at 16-byte boundaries. **GAIA_LAYOUT(SoA)**, **GAIA_LAYOUT(SoA8)** and **GAIA_LAYOUT(SoA16)** align each field array to 16, 32 and 64 bytes respectively. This makes them a good candidate for SSE, AVX and AVX512 instruction sets (or their equivalent on different platforms, such as NEON on ARM). SoA types must be trivially copyable and each reflected field's alignment must not exceed the selected layout's alignment (16, 32 or 64 bytes).

Table storage supports component alignments up to 64 bytes because the chunk data area is 64-byte aligned. Typed sparse storage supports alignments up to `alignof(std::max_align_t)`. Typed components that exceed the limit of their storage fail to compile. Runtime table components aligned to more than 64 bytes trigger an assertion, and runtime sparse payloads can use any alignment.

## Serialization
Any data structure can be serialized into the provided serialization buffer. Native types, compound types, arrays, or any types exposing size(), begin() and end() functions are supported out of the box. If a resize() function is available, it will be used automatically.
In some cases, you may still need to provide specializations, though. Either because the default behavior does not match your expectations, or because the program will not compile otherwise.

Serialization is available in two modes:
- compile-time mode (`gaia/ser/ser_ct.h`) for static dispatch with concrete serializer types
- runtime mode (`gaia/ser/ser_rt.h`) for type-erased serializers selected at runtime

Both modes share the same traversal behavior and customization points (`save/load` members or `tag_invoke`).
Contiguous containers with pointer iterators (`cnt::darray`, `cnt::darray_ext`, `cnt::sarray`, `cnt::sarray_ext`) and fixed-size C-arrays of trivially serializable elements are copied in bulk through `save_raw`/`load_raw` while keeping `bin_stream` element alignment, unless the element type defines custom `save`/`load` or `tag_invoke` hooks.
These APIs are for binary serialization traversal, not for JSON document authoring/parsing.

Quick overview of serializer types:
- `ser::ser_buffer_binary` / `ser::ser_buffer_binary_dyn`: in-memory raw byte streams (no schema/version/type metadata). Their `save`/`load` methods handle both trivial and non-trivial types through generic serialization traversal, and capacity grows by half again once outgrown so writing N bytes relocates the buffer O(log N) times
- `ser::serializer`: non-owning runtime serializer reference (type-erased)
- `ser::bin_stream`: default owning in-memory binary backend for `ecs::World`

Recommended JSON API surface:
- `ser::ser_json` for low-level JSON token writing/parsing
- `ecs::component_to_json` / `ecs::json_to_component` for runtime component payloads with fields copied from the component descriptor during registration. JSON supports scalar primitive fields and `ecs::Char8` buffers.
- `ecs::World::save_json` / `ecs::World::load_json` for full world snapshots
- `ecs::World::save_runtime_schema_json` to export the world-level runtime schema manifest for tools
- `ecs::World::patch_comp_json` to apply one validated JSON value to a component field or element
- `ecs::component_to_json_at` to write one field or element of a component value, selected by JSON Pointer

For structured semantic load feedback, use diagnostics overloads:
- `ecs::json_to_component(..., ser::JsonDiagnostics&, componentPath)`
- `ecs::World::load_json(..., ser::JsonDiagnostics&)`

Each diagnostic includes:
- severity (`Info` / `Warning` / `Error`)
- reason enum (`JsonDiagReason`)
- logical JSON/component path
- human-readable message

### Compile-time serialization

Compile-time serialization is available via the following functions:
- `ser::bytes` - calculates how many bytes the data needs to serialize
- `ser::save` - writes data to serialization buffer
- `ser::load` - loads data from serialization buffer

It is not tied to ECS world and you can use it anywhere in your codebase.

Example:
```cpp
struct Position {
  float x, y, z;
};
struct Quaternion {
  float x, y, z, w;
};
struct Transform {
  Position p;
  Quaternion r;
};
struct TransformsContainer {
  cnt::darray<Transform> transforms;
  int some_int_data;
};

...
TransformsContainer in, out;
GAIA_FOR(10) in.transforms.push_back({});
in.some_int_data = 42069;

ser::ser_buffer_binary s;
// Save "in" to our buffer
ser::save(s, in);
// Load the contents of buffer to "out" 
s.seek(0);
ser::load(s, out);
```

Customization is possible for data types which require special attention. We can guide the serializer by either external or internal means.

External specialization comes handy in cases where we can not or do not want to modify the source type:

```cpp
// A structure with two members variables we want to custom-serialize.
// We want to serialize ptr and size, and ignore foo.
struct CustomStruct {
  //! Standard library string object. It has size(), begin() and end() functions,
  //! but to interpret the type correctly we will need a custom serializer.
  std::string str;
  //! Something not important. We won't serialize it.
  bool not_important;
  //! Something important.
  int foo;
};

namespace gaia::ser {
  template <typename Serializer>
  void tag_invoke(save_tag, Serializer& s, const CustomStruct& data) {
    const auto lenInBytes = (uint64_t)data.str.size();
    // Save the byte size of our data
    s.save(lenInBytes);
    // Save all data pointed to by ptr. Tell the serializer this "char" data
    s.save_raw(data.str.data(), lenInBytes, ser::serialization_type_id::c8);
    // Save foo
    s.save(data.foo);
  }
  
  template <typename Serializer>
  void tag_invoke(load_tag, Serializer& s, CustomStruct& data) {
    uint64_t lenInBytes;
    // Load the byte size of our data
    s.load(lengthInBytes);

    // Copy the string from our serialization buffer to std::string
    data.str.assign(s.data(), lengthInBytes);
    // Explicitely tell the serializer to move by lengthInBytes because we only gave the std::string
    // a pointer and length. We did not read data any data from the buffer, so its head did not move.
    s.seek(s.tell() + lengthInBytes);

    // Load foo
    s.load(data.foo);

    // Set not_important to some value. We did not save it, so we expect it to be set
    // externally at some point.
    data.not_important = false;
  }
}

...
CustomStruct in, out;
in.str = "gaia";

ser::ser_buffer_binary s;
ser::save(s, in);
// Move to the start of the buffer and load its contents to out
s.seek(0);
ser::load(s, out);
// Let's release the memory we allocated
delete in.ptr;
delete out.ptr;
```

You will usually use internal specialization when you have the access to your data container and at the same time do not want to expose its internal structure. Or if you simply like intrusive coding style better. In order to use it the following 3 member functions need to be provided:

```cpp
struct CustomStruct {
  std::string str;
  bool not_important;
  int foo;
  
  template <typename Serializer>
  void save(Serializer& s) const {
    const auto lenInBytes = (uint64_t)data.str.size();
    s.save(lenInBytes);
    s.save_raw(data.str.data(), lenInBytes, ser::serialization_type_id::c8);
    s.save(data.foo);
  }
  
  template <typename Serializer>
  void load(Serializer& s) {
    uint64_t lenInBytes;
    s.load(lengthInBytes);
    data.str.assign(s.data(), lengthInBytes);
    s.seek(s.tell() + lengthInBytes);
    s.load(data.foo);
    data.not_important = false;
  }
};
```

 It doesn't matter which kind of specialization you use. If both are used the external one takes priority.

### Runtime serialization

Runtime serialization uses `ser::serializer` (type erasure over serializer objects). It is primarily used by ECS world save/load, where the serializer implementation can be swapped at runtime.
By default, `ecs::World` binds an internal `ser::bin_stream`.

To create a custom runtime serializer, implement a type exposing:
- `save_raw` / `load_raw`
- `tell` / `seek`
- `bytes`, optionally `data` and `reset`

```cpp
class CustomBinarySerializer {
  // Reuse the default backend and customize behavior around it.
  ser::bin_stream m_stream;
  uint64_t m_writtenBytes = 0;

public:
  void save_raw(const void* src, uint32_t size, ser::serialization_type_id id) {
    m_writtenBytes += size;       // custom accounting/telemetry
    m_stream.save_raw(src, size, id);
  }

  void load_raw(void* dst, uint32_t size, ser::serialization_type_id id) {
    m_stream.load_raw(dst, size, id);
  }

  const char* data() const {
    return m_stream.data();
  }

  void reset() {
    m_writtenBytes = 0;
    m_stream.reset();
  }

  uint32_t tell() const {
    return m_stream.tell();
  }

  uint32_t bytes() const {
    return m_stream.bytes();
  }

  void seek(uint32_t pos) {
    m_stream.seek(pos);
  }

  uint64_t bytes_written_total() const {
    return m_writtenBytes;
  }
};
```

This way you can create your own runtime format and behavior (alignment policy, versioning, metadata handling, etc.).

Runtime serialization is tied to ECS world. You can hook it up via `World::set_serializer`.

```cpp
ecs::World world;
// Make the world use the custom serializer
CustomBinarySerializer customSerializer;
world.set_serializer(customSerializer);
// Make the world use the default serializer
world.set_serializer(nullptr);
```

When you need explicit initialization from one object, create a serializer context first:

```cpp
ser::bin_stream stream;
ser::serializer_ctx ctx = ser::serializer::bind_ctx(stream);
ser::serializer s{ctx};
```

Your serializer must remain valid for the entire time it is used by `ecs::World`. The world stores a non-owning runtime reference to it. Therefore, if the serializer disappeared and you forgot to call `set_serializer(nullptr)`, the world would end up with a dangling reference.

### World serialization

World serialization can be accessed via `World::save` and `World::load` functions. 

```cpp
// Save contents of our world into the current world serializer's buffer
ecs::World world;
world.save();

// Load contents of the current world serializer's buffer into our world
world.cleanup();
world.load();
```

World state can also be exported as JSON:

```cpp
ecs::World world;
...

ser::ser_json writer;
const bool ok = world.save_json(writer);
const std::string json = writer.str();
```

Or via convenience overload:

```cpp
bool ok = false;
const std::string json = world.save_json(ok);
```

`save_json` emits structured JSON for components with runtime fields.
Components without runtime fields fall back to a raw byte array payload (`"$raw"`).
Behavior can be adjusted with flags:
- `ser::BinarySnapshot`
- `ser::RawFallback`

JSON produced by `save_json` can be loaded back via `load_json`:

```cpp
ecs::World worldOut;
...
worldOut.load_json(json);
```

If you need detailed semantic issues (unknown fields, unsupported payload shapes, lossy conversions), use:

```cpp
ser::JsonDiagnostics diagnostics;
const bool parsed = worldOut.load_json(json, diagnostics);
```

`parsed` reports JSON shape/parse success. Semantic warnings/errors are carried in `diagnostics`.

`load_json` first consumes the embedded `"binary"` snapshot payload when present. If `"binary"` is omitted, it falls back to semantic JSON loading from `"archetypes"` / `"entities"` / `"components"` data.

Semantic JSON loading is best-effort: components should already be registered, and unknown or unsupported content is skipped and reported through `JsonDiagnostics`.

Binary `World::save` / `World::load` (and the `"binary"` payload inside JSON) is an exact copy of a saved world. Register the same user components, in the same order, with the same names and the same storage, then call `load()`. If you added, removed, renamed, reordered, or resized a component, `load()` returns false and does not change the target world. That check exists so two components of the same size cannot silently swap their data. Gaia's built-in components can still differ: extra built-in ids in this build are remapped, including ids stored in `Component` values. `World::load()` retires pre-load observers and systems (re-register them after loading), clears world command buffers (`World::teardown()` and `World::cleanup()` do the same), invalidates external `ecs::SafeEntity` handles into the world (release them before calling `load()`), and requires calling `cleanup()` first if `teardown()` has already run. Unlike `World::teardown()` and `World::cleanup()` (which join already-submitted `System_::job_handle()` jobs first), `World::load()` is nonblocking and rejects when submitted system jobs are active. Call `load()` only on an idle world (outside locks, `ExecScope`, observer dispatch, system execution, or another `load()`). To load data after your component list has changed, use semantic JSON. It skips unknown or unsupported content and reports it through `JsonDiagnostics`.

```cpp
ecs::World world0;
// Register components
(void)world0.add<Position>();
(void)world0.add<Rotation>();
(void)world0.add<Foo>();
// Save contents of our world into a buffer
world0.save();

ecs::World world1;
// Register components
(void)world1.add<Position>();
(void)world1.add<Rotation>();
(void)world1.add<Foo>();
// Load contents of a buffer into our second world
world1.set_serializer(world0.get_serializer());
world1.load();
```

JSON support is enabled by default. Define `GAIA_JSON_ENABLED` as `0` before including Gaia headers, or pass `-DGAIA_JSON_ENABLED=0` to the compiler, to omit JSON serialization, runtime schema manifests, and JSON component patches.

## Runtime components

Runtime schemas give component fields stable names and reflected types. Generic APIs use this information to inspect, edit, and serialize component values without knowing their C++ type at the call site.

Each component has one runtime schema. Register it before the component's first use. The schema then stays fixed for that component.

There are two registration paths:
* use `ecs::ComponentDesc` when the component itself is defined at runtime
* use `World::add<T>(const RuntimeTypeDesc&)` to add a schema to an existing C++ component

For a simple struct, define its fields, register the component once, and then use the normal component, cursor, or JSON APIs. Nested types, dynamic vectors, presentation hints, schema export, and validated patches are optional features.

For general JSON usage, see [Serialization](#serialization).

### Registration

Use `ecs::ComponentDesc` when a component is defined from runtime data rather than a C++ type. Provide its name, size, alignment, storage mode, and fields, then pass it to `World::add(...)`.

```cpp
ecs::ComponentDesc desc{};
desc.name = util::str_view("Cooldown", 8);
desc.size = sizeof(float);
desc.alig = alignof(float);
desc.storageType = ecs::DataStorageType::Table;
const ecs::RuntimeFieldInit fields[] = {
  {util::str_view("seconds", 7), ecs::F32, 0, 0}
};
desc.runtimeType.fields = fields;
desc.runtimeType.fieldCount = 1;

ecs::ComponentCacheItem& cooldownCI = w.add(desc);
```

The field and component-name buffers only need to remain valid until `World::add(...)` returns. Register the schema before adding component instances or loading data that references it. Registering the same component again returns its existing metadata and does not replace its schema.

### Field metadata

Each `RuntimeFieldInit` gives one field a name, a reflected type such as `ecs::F32`, `ecs::S32`, or `ecs::Bool`, and its byte offset. Set count to `0` for a scalar field or to the element count for a fixed inline array. This is all the metadata a simple component needs.

`RuntimeFieldInit` is the registration input. After registration, `ComponentCacheItem::field(...)` returns the immutable `RuntimeFieldDesc` used for metadata inspection. Use `ComponentCacheItem::field_name(...)` and `field_unit(...)` to read its registered name and unit. Most applications do not need to access this stored form directly.

#### Optional tool metadata

The remaining field metadata is optional. Set `semantic` to an application-defined named entity when tools need to distinguish values with the same storage type, such as a vector, asset reference, or localization key. Keep that entity and any scopes used by its name alive while the schema is in use.

Set `jsonEncoding` to `ecs::RuntimeJsonEncoding::Utf8String` when a `Char8` sequence should be represented as one JSON string. Field flags can prevent validated edits, hide fields from the default tool presentation, or suggest multiline text input. Fields can also provide a unit, an accepted minimum and maximum, and a preferred input step.

Fields, enum and bitmask constants, and the type itself can carry a `description`: a short explanation of what the value means, for tools to show beside it. `ComponentCacheItem::field_description(...)`, `constant_description(...)` and `type_description()` read it back, and the schema manifest writes it only when it is set, so schemas without descriptions keep their manifest and hash. A description is shorter than `ecs::RuntimeDescriptionMaxLength`.

### Typed runtime schemas

Use `World::add<T>(const RuntimeTypeDesc&)` when an existing C++ component should also be available to generic tools, cursors, and JSON serialization. Register the schema before the component's first use. This does not change normal typed access or the component's storage behavior.

```cpp
struct Position {
  float x, y, z;
};

const ecs::RuntimeFieldInit positionFields[] = {
  {util::str_view("x"), ecs::F32, (uint32_t)offsetof(Position, x), 0},
  {util::str_view("y"), ecs::F32, (uint32_t)offsetof(Position, y), 0},
  {util::str_view("z"), ecs::F32, (uint32_t)offsetof(Position, z), 0}
};

ecs::RuntimeTypeDesc positionSchema{};
positionSchema.fields = positionFields;
positionSchema.fieldCount = 3;
const ecs::ComponentCacheItem& positionCI = w.add<Position>(positionSchema);

const ecs::Entity entity = w.add();
w.add<Position>(entity, {1.0f, 2.0f, 3.0f});
```

For a simple typed struct, registration is now complete. The following sections are only needed for external tooling or more advanced value shapes.

### Schema manifests and validated edits

Most applications do not need to export schemas or apply JSON patches. These APIs are for tools that inspect and edit component values outside the normal typed or cursor workflow.

Use `World::save_runtime_schema_json(...)` to export the world-level runtime schema manifest. The result includes all registered schemas with the names, types, constraints, and presentation metadata needed by a tool.

Call `World::runtime_schema_hash()` when sending the manifest to another process or retaining edits for later. The hash is cached and invalidated automatically when runtime schemas, scopes, or referenced names change, so repeated validation checks stay O(1). Pass that hash to `World::patch_comp_json(...)` so an edit is rejected if the registered runtime schema has changed.

`patch_comp_json(...)` updates one scalar field or one array or vector element. Select the value with an RFC 6901 JSON Pointer relative to the component. For example, `/x` selects a field, `/nested/value` selects a nested field, and `/values/1` selects an element. Pass the replacement as a complete JSON value.

```cpp
ser::JsonDiagnostics diagnostics;
const auto schemaJson = w.save_runtime_schema_json();
const uint64_t expectedRuntimeSchema = w.runtime_schema_hash();
const bool changed = w.patch_comp_json(
    entity, positionCI.entity, "/x", "12.5", diagnostics, {}, expectedRuntimeSchema);
```

A successful call writes the value and emits the component's normal `OnSet` notification. A failed call leaves the component unchanged and reports the reason through `JsonDiagnostics`. Edits fail for stale schema hashes, invalid paths or JSON, incompatible types, hidden or read-only fields, and values outside the field's declared range.

To replace a complete struct, array, vector, or opaque value, use the normal typed, raw, or cursor write APIs instead.

`component_to_json_at(...)` reads with the same pointers. It writes only the selected value, exactly as `component_to_json(...)` writes that value inside the whole component. The selection can be a field, a nested struct, a whole array, or one element. An empty pointer selects the whole component. Read-only and hidden fields can be read. The value can live outside any world, because the call takes a registered type and a pointer to one value.

```cpp
ser::ser_json writer;
ser::JsonDiagnostics diagnostics;
const bool found = ecs::component_to_json_at(positionCI, &position, "/x", writer, diagnostics);
// writer.str() == "12.5"
```

A pointer that selects nothing writes nothing. The call returns `false` and reports `InvalidPatchPath` through the diagnostics.

### Nested structs and fixed arrays

Fields can reference runtime struct types. Register the nested type first, then use its component entity as the field type in the outer descriptor. Cursors use that type metadata to keep walking into nested fields.

```cpp
constexpr uint32_t FloatSize = sizeof(float);
constexpr uint32_t Vec3Size = FloatSize * 3;
constexpr uint32_t TransformSize = Vec3Size * 2;

const ecs::RuntimeFieldInit vec3Fields[] = {
  {util::str_view("x", 1), ecs::F32, 0, 0},
  {util::str_view("y", 1), ecs::F32, FloatSize, 0},
  {util::str_view("z", 1), ecs::F32, FloatSize * 2, 0}
};

ecs::ComponentDesc vec3Desc{};
vec3Desc.name = util::str_view("Vec3", 4);
vec3Desc.size = Vec3Size;
vec3Desc.alig = alignof(float);
vec3Desc.storageType = ecs::DataStorageType::Table;
vec3Desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
vec3Desc.runtimeType.fields = vec3Fields;
vec3Desc.runtimeType.fieldCount = 3;
ecs::ComponentCacheItem& vec3CI = w.add(vec3Desc);

const ecs::RuntimeFieldInit transformFields[] = {
  {util::str_view("position", 8), vec3CI.entity, 0, 0},
  {util::str_view("velocity", 8), vec3CI.entity, Vec3Size, 0}
};

ecs::ComponentDesc transformDesc{};
transformDesc.name = util::str_view("Transform", 9);
transformDesc.size = TransformSize;
transformDesc.alig = alignof(float);
transformDesc.storageType = ecs::DataStorageType::Table;
transformDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
transformDesc.runtimeType.fields = transformFields;
transformDesc.runtimeType.fieldCount = 2;
ecs::ComponentCacheItem& transformCI = w.add(transformDesc);

ecs::Entity e = w.add();
float transformPayload[] = {
  0.0f, 1.0f, 2.0f, // position
  3.0f, 4.0f, 5.0f  // velocity
};
w.add_raw(e, transformCI.entity, transformPayload, sizeof(transformPayload));

ecs::ComponentCursor cursor = w.cursor_mut(e, transformCI.entity);
if (cursor.field("position") && cursor.field("y")) {
  cursor.f32(10.0f);
}
```

For a fixed inline array of runtime structs, set the field count to the element count and select an element before walking fields. For example, a `Vec3[2]` field is addressed as `cursor.field("samples")`, then `cursor.elem(1)`, then `cursor.field("z")`. Direct field lookup on the array scope is rejected so it does not silently address element zero.

When the array shape is itself part of the schema, register a named array type entity instead of repeating a field count. Set `typeKind = ecs::RuntimeTypeKind::Array`, `elementType` to the reflected element type entity, `elementCount` to the fixed length, and `size` to `elementSize * elementCount`. Fields then reference the array type with count `0`; cursor and JSON behavior matches the inline count form.

Named array types can nest by using another array type as `elementType`. Cursor traversal selects one dimension at a time: a `Vec3[2][2]` field can be addressed as `cursor.field("grid")`, `cursor.elem(row)`, `cursor.elem(column)`, then `cursor.field("z")`. Semantic JSON emits the same shape as nested arrays, such as `"grid":[[{"x":1,"y":2,"z":3},{"x":4,"y":5,"z":6}], ...]`.

The same metadata drives semantic world JSON. A `Vec3` field is emitted as an object such as `"position":{"x":1,"y":2,"z":3}`, and a fixed inline `Vec3[2]` field is emitted as an array of two objects. Register the same runtime type/component descriptors before `load_json(...)` so Gaia-ECS can rebuild the payload bytes deterministically.

### Opaque adapters

Most runtime-created components do not need opaque adapters. If the component bytes already contain the fields you want tools and cursors to see, register a normal runtime `Struct` with field metadata and stop there.

```cpp
const ecs::RuntimeFieldInit transformFields[] = {
  {util::str_view("x", 1), ecs::F32, 0, 0},
  {util::str_view("y", 1), ecs::F32, 4, 0},
  {util::str_view("z", 1), ecs::F32, 8, 0}
};

ecs::ComponentDesc transformDesc{};
transformDesc.name = util::str_view("Transform", 9);
transformDesc.size = sizeof(float) * 3;
transformDesc.alig = alignof(float);
transformDesc.storageType = ecs::DataStorageType::Table;
transformDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
transformDesc.runtimeType.fields = transformFields;
transformDesc.runtimeType.fieldCount = 3;
ecs::ComponentCacheItem& transformCI = w.add(transformDesc);
```

Opaque adapters are only for components whose physical bytes are not the semantic value: for example a handle, compressed blob, VM object id, or external asset id. In that case the component stores the physical payload, `opaqueAsType` names the semantic runtime type, and `opaqueAdapter` projects the physical payload into semantic bytes.

Without `ComponentDesc::runtimeType.opaqueAdapter`, cursors expose opaque scopes through `type_kind()` and `opaque_as_type()` but reject field traversal.

```cpp
constexpr uint32_t TransformSize = sizeof(float) * 3;

struct TransformHandle {
  uint32_t index = 0;
};

struct TransformAdapterCtx {
  uint32_t count = 0;
  uint8_t payloads[4][TransformSize]{};
};

TransformAdapterCtx transformCtx{};
transformCtx.count = 1;

ecs::RuntimeOpaqueAdapter transformAdapter{};
transformAdapter.ctx = &transformCtx;
transformAdapter.project = [](void* ctx, const ecs::RuntimeOpaqueScope& opaque,
                              ecs::RuntimeOpaqueValue& outValue) {
  auto& transforms = *(TransformAdapterCtx*)ctx;
  const auto* handle = (const TransformHandle*)opaque.data;
  if (handle == nullptr || handle->index >= transforms.count)
    return false;

  outValue.data = transforms.payloads[handle->index];
  if (opaque.mutData != nullptr)
    outValue.mutData = transforms.payloads[handle->index];
  outValue.size = TransformSize;
  return true;
};
transformAdapter.commit = [](void*, ecs::RuntimeOpaqueScope&, ecs::RuntimeOpaqueValue& value) {
  return value.data != nullptr && value.size == TransformSize;
};

ecs::ComponentDesc transformHandleDesc{};
transformHandleDesc.name = util::str_view("TransformHandle", 15);
transformHandleDesc.size = sizeof(TransformHandle);
transformHandleDesc.alig = alignof(TransformHandle);
transformHandleDesc.storageType = ecs::DataStorageType::Table;
transformHandleDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
transformHandleDesc.runtimeType.opaqueAsType = transformCI.entity;
transformHandleDesc.runtimeType.opaqueAdapter = &transformAdapter;
ecs::ComponentCacheItem& transformHandleCI = w.add(transformHandleDesc);
```

The cursor walks the projected semantic type as if it were normal reflected runtime data:

```cpp
ecs::ComponentCursor cursor = w.cursor_mut(e, transformHandleCI.entity);
if (cursor.field("x")) {
  cursor.f32(42.0f);
}
```

Mutable cursor writes commit every active adapter along the current cursor path from innermost to outermost (calling `commit` on opaque adapters and `commitElement` on sequence adapters when provided), then finish the root component write so `OnSet` observers see the owning component change. Semantic JSON uses the same adapter: save projects the semantic value and writes it through reflected metadata; load projects a mutable semantic value, fills it from JSON, and commits the projection.

### Dynamic vectors

Dynamic vector/list runtime types describe variable-length sequences whose physical storage is adapter-owned. Set `typeKind = ecs::RuntimeTypeKind::Vector`, `elementType` to the reflected element type entity, and `elementCount = 0`. If no adapter is registered, the vector is metadata-only: cursors expose `element_type()` for introspection, while `count()`, `elem(...)`, `resize(...)`, and semantic JSON traversal reject deterministically.

Register an adapted vector by assigning `ComponentDesc::runtimeType.sequenceAdapter`. Gaia-ECS never assumes the sequence layout. The component bytes may be a pointer/count header, VM handle, arena handle, or other owner-defined token. The adapter receives the selected sequence scope and returns element scopes to the cursor and JSON layer.

```cpp
struct PointsHeader {
  uint32_t count = 0;
  uint32_t capacity = 0;
  uint8_t* data = nullptr;
};

ecs::RuntimeSequenceAdapter pointsAdapter{};
pointsAdapter.count = [](void*, const ecs::RuntimeSequenceScope& sequence, uint32_t& outCount) {
  const auto* header = (const PointsHeader*)sequence.data;
  if (header == nullptr || header->count > header->capacity)
    return false;
  outCount = header->count;
  return true;
};
pointsAdapter.element = [](void*, const ecs::RuntimeSequenceScope& sequence, uint32_t index,
                           ecs::RuntimeSequenceElement& outElement) {
  const auto* header = (const PointsHeader*)sequence.data;
  if (header == nullptr || header->data == nullptr || index >= header->count)
    return false;

  constexpr uint32_t Vec3Size = sizeof(float) * 3;
  outElement.data = header->data + (uintptr_t)Vec3Size * index;
  if (sequence.mutData != nullptr)
    outElement.mutData = header->data + (uintptr_t)Vec3Size * index;
  outElement.size = Vec3Size;
  return true;
};
pointsAdapter.resize = [](void*, ecs::RuntimeSequenceScope& sequence, uint32_t count) {
  auto* header = (PointsHeader*)sequence.mutData;
  if (header == nullptr || count > header->capacity)
    return false;
  header->count = count;
  return true;
};

ecs::ComponentDesc pointsDesc{};
pointsDesc.name = util::str_view("Points", 6);
pointsDesc.size = sizeof(PointsHeader);
pointsDesc.alig = alignof(PointsHeader);
pointsDesc.storageType = ecs::DataStorageType::Table;
pointsDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
pointsDesc.runtimeType.elementType = vec3CI.entity;
pointsDesc.runtimeType.sequenceAdapter = &pointsAdapter;
ecs::ComponentCacheItem& pointsCI = w.add(pointsDesc);
```

The cursor surface is the same vocabulary used by fixed arrays: call `count()` to read the current element count, `elem(index)` to select one element, and then use normal field or primitive accessors on the selected element.

```cpp
ecs::ComponentCursor cursor = w.cursor_mut(e, pointsCI.entity);
auto count = cursor.count();
if (count && count.value > 0 && cursor.elem(0) && cursor.field("x")) {
  cursor.f32(42.0f);
}
```

Mutable cursor writes commit every active adapter along the current cursor path from innermost to outermost (calling `commitElement` on sequence adapters and `commit` on opaque adapters when provided), then finish the root component write so `OnSet` observers see the owning component change. Semantic JSON uses the same adapter: save calls `count` and `element`; load requires `resize` before per-element loading. Without `resize`, vector JSON load is treated as a best-effort failure rather than guessing ownership or allocation policy.

Set `jsonEncoding = ecs::RuntimeJsonEncoding::Utf8String` on a vector with `ecs::Char8` elements to save it as one JSON string instead of an array of characters. Provide the sequence adapter's `resize` callback if the string also needs to be loaded from JSON.

### Enum and bitmask metadata

Use runtime enum and bitmask types when tools or JSON documents should work with named values instead of unexplained numbers. Define the names and values with `RuntimeConstantInit`, set `underlyingType` to the reflected integer storage type, and look up registered constants by name or exact value.

```cpp
const ecs::RuntimeConstantInit movementConstants[] = {
  {util::str_view("Idle", 4), 0},
  {util::str_view("Walk", 4), 1},
  {util::str_view("Run", 3), 2}
};

ecs::ComponentDesc movementDesc{};
movementDesc.name = util::str_view("MovementMode", 12);
movementDesc.size = sizeof(uint32_t);
movementDesc.alig = alignof(uint32_t);
movementDesc.storageType = ecs::DataStorageType::Table;
movementDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
movementDesc.runtimeType.underlyingType = ecs::U32;
movementDesc.runtimeType.constants = movementConstants;
movementDesc.runtimeType.constantCount = 3;
ecs::ComponentCacheItem& movementCI = w.add(movementDesc);

const ecs::RuntimeConstantDesc* run = movementCI.constant("Run");
if (run != nullptr) {
  // run->value == 2
}
```

`RuntimeConstantInit` is the registration input. After registration, `ComponentCacheItem::constant(...)` and `constant_by_value(...)` return immutable `RuntimeConstantDesc` metadata. Use `ComponentCacheItem::constant_name(...)` to read the registered constant name.

Bitmask types use the same constant descriptor shape with `ecs::RuntimeTypeKind::Bitmask`; each one-bit constant value describes one named flag.

Semantic JSON uses numeric enum and bitmask values by default. Pass an explicit `ser::RuntimeJsonPolicy` when a user-facing document should use enum names and arrays of bitmask flag names:

```cpp
ser::RuntimeJsonPolicy policy{};
policy.symbolicEnums = true;
policy.symbolicBitmasks = true;

ser::ser_json writer;
ecs::component_to_json(actorCI, actorPayload, writer, policy);

ser::JsonDiagnostics diagnostics;
ser::ser_json reader(writer.str().data(), (uint32_t)writer.str().size());
ecs::json_to_component(actorCI, actorPayload, reader, diagnostics, policy);
```

Known enum values are written as strings such as `"Run"`. Bitmasks composed entirely from registered one-bit constants are written as arrays such as `["Static","Trigger"]`. Direct runtime enum and bitmask components use the same representation as reflected fields. Values that cannot be represented without losing bits stay numeric, including the full signed and unsigned 64-bit integer range. Import accepts numeric values in either mode, preserves exact integral exponent forms, reports truncated fractional values, and rejects malformed JSON number grammar before mutation. An unknown symbolic name adds an `UnknownRuntimeConstant` warning and leaves that value unchanged. Symbolic bitmask input accepts each registered one-bit name at most once; zero, composite, repeated, or overlapping flags add an `InvalidRuntimeConstant` warning and leave the bitmask unchanged.

The same policy can be passed to `World::save_json(...)` and `World::load_json(...)`. Use `ser::JsonSaveFlags::RawFallback` without `BinarySnapshot` when the symbolic semantic document will be edited and loaded again; a binary snapshot takes precedence over semantic component values during load.

Data that must be complete, such as configuration files, can opt into a strict import. `policy.requireAllFields` reports each struct field the JSON leaves out, nested ones included, as a `MissingField` error. `policy.enforceRanges` reports a value outside its field's authored minimum or maximum as a `RangeViolation` error and leaves the field unchanged. Both are off by default: an absent field then keeps its value, and only validated patches check ranges.

A value of the wrong JSON kind, such as a number for a `bool` field or a string for a number, stops the import. `json_to_component(...)` returns `false` and adds an `InvalidJson` error at that field's path, so the author can see which field to fix.

### Raw access and cursors

Once the component is registered, you can add and edit it without a C++ component type:

```cpp
ecs::Entity e = w.add();
float seconds = 2.5f;
if (!w.add_raw(e, cooldownCI.entity, &seconds, sizeof(seconds))) {
  // The entity, component, or payload size is invalid.
}

ecs::ComponentCursor cursor = w.cursor_mut(e, cooldownCI.entity);
if (cursor.field("seconds")) {
  if (!cursor.f32(1.0f)) {
    // The selected field cannot be written.
  }

  auto updated = cursor.f32();
  if (updated) {
    // updated.value contains the current seconds value.
  }
}
```

`get_raw(...)` and `mut_raw(...)` access a complete AoS runtime component as bytes. They work with components in table or sparse storage. `mut_raw(...)` does not emit write notifications. Call `modify_raw(...)` afterwards when set hooks or `OnSet` observers must run. `set_raw(...)` copies the complete value and emits the notification for you.

Runtime SoA components store each field separately. Use `get_raw_field(entity, component, fieldIndex)` to read one field and `mut_raw_field(...)` to edit one. Iterator callbacks can use `view_raw_field(termIdx, fieldIdx)` and `view_raw_field_mut(...)` for the current contiguous field range without resolving each entity separately. `sview_raw_field_mut(...)` stays silent until paired with `modify_raw(termIdx)`. The field index follows the field order used when the component was registered. Entity-scoped field access supports components and exact relationship pairs in table storage, but not sparse components. Iterator field views support directly stored table components and exact relationship pair terms with table SoA payloads. Call `modify_raw(...)` after editing through `mut_raw_field(...)` when write notifications are required.

`ComponentCursor` selects reflected fields for both AoS and SoA components. Primitive setters such as `f32(...)` emit the component write notification automatically. Fixed arrays and adapted dynamic vectors use `count()` and `elem(index)` before reading or writing an element.

The entity-scoped forms are `acc(entity).get_raw_field(...)` and `acc_mut(entity).mut_raw_field(...)`.

### Data on runtime relationships

A runtime relationship can store data for each target.

For example, an `Affinity` relationship can store a different score for every person an entity knows:
```cpp
struct Affinity {
  float score;
};

const ecs::RuntimeFieldInit affinityFields[] = {
  {util::str_view("score", 5), ecs::F32, 0, 0}
};

ecs::ComponentDesc affinityDesc{};
affinityDesc.name = util::str_view("Affinity", 8);
affinityDesc.size = sizeof(Affinity);
affinityDesc.alig = alignof(Affinity);
affinityDesc.storageType = ecs::DataStorageType::Table;
affinityDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
affinityDesc.runtimeType.fields = affinityFields;
affinityDesc.runtimeType.fieldCount = 1;

ecs::ComponentCacheItem& affinity = w.add(affinityDesc);
```

Create the exact relationship by combining the relation and target. Pass that pair to the same raw and cursor APIs used for runtime components:

```cpp
ecs::Entity alice = w.add();
ecs::Entity bob = w.add();
w.name(bob, "Bob");
ecs::Entity affinityToBob = (ecs::Entity)ecs::Pair(affinity.entity, bob);

Affinity initial{0.75f};
if (w.add_raw(alice, affinityToBob, &initial, sizeof(initial))) {
  ecs::ComponentCursor cursor = w.cursor_mut(alice, affinityToBob);
  if (cursor.field(util::str_view("score", 5))) {
    auto score = cursor.f32();
    if (score) {
      // score.value == 0.75f
    }
    (void)cursor.f32(0.9f);
  }
}
```

The relation defines the stored data. The target identifies which relationship the value belongs to.

Compile-time relationship payloads use the same ownership: `World::add(entity, pair, value)` attaches the pair on the owner and writes its payload. Command buffers queue that owner-side write with `cb.add(entity, pair, value)` and `cb.set(entity, pair, value)`. `cb.add<T>(pair, value)` writes component `T` on the pair record itself, not on the owner.

Queries can match one exact relationship or every target of the same relation:

```cpp
auto affinityForBob = w.query().all(affinityToBob);
auto affinityForAnyone = w.query().all(ecs::Pair(affinity.entity, ecs::All));
```

Use an exact pair when reading or writing its value because a wildcard query can match several targets. Adding, removing, and changing relationship data triggers the same lifecycle hooks and `OnSet` notifications as component data.

Semantic JSON writes the relationship as `(Relation,Target)`, such as `(Affinity,Bob)`. Register the relation before loading and give each target a stable name before saving. Relationship payloads inherit the same layout and storage rules as ordinary components: table storage supports AoS and SoA payloads, while sparse storage supports AoS payloads only.

### Querying runtime components

Runtime component entities can be used directly in queries. Read payload bytes through raw views when iterating matching entities.

```cpp
auto q = w.query().all(cooldownCI.entity);
q.each([&](ecs::Entity ent) {
  ecs::ComponentRawView raw = w.get_raw(ent, cooldownCI.entity);
  if (raw.valid()) {
    // raw.data points at the component bytes for this entity.
  }
});
```

Iterator callbacks can use `view_raw(termIdx)` for directly chunk-backed AoS payloads. Use
`view_raw_any(component)` when sparse or inherited runtime payloads must be resolved separately for each entity.
Bound sparse components read directly from the bound store on hits, while fallback or inherited rows resolve through
the world. The returned entity-resolved view is valid only during the callback. Unsupported components (such as SoA,
wildcards, variables, or unregistered entities) return an empty view, while absent rows on supported components return
an invalid payload (`raw[i].valid() == false`).
The mutable `view_raw_any_mut(component)` path emits normal write notifications after the callback.
`sview_raw_any_mut(component)` stays silent until `modify_raw(component)` returns true. Both mutable paths require
every iterated entity to own the component directly. A callback can track up to 32 distinct sparse components. A
later mutable view is invalid, and `modify_raw(component)` returns false when that limit or the ownership requirement
is not satisfied.
Directly stored table runtime SoA component and exact-pair terms use `view_raw_field(termIdx, fieldIdx)` for a
contiguous read-only field array. See [Iteration](#iteration) for the supported storage and ownership contracts.

## Containers

Gaia dynamic arrays (`cnt::darray` and `cnt::darray_ext`) keep only `size()` live elements.
`reserve()` allocates capacity without default-constructing spare values. Growth relocates live values and releases their old storage. `resize()` past capacity allocates exactly the new size by default; `resize(count, cnt::ResizePolicy::Scale)` grows capacity by half again instead, as appending does, so growing an array a few elements at a time relocates it only a logarithmic number of times. The SoA variants take the same policy.
`retain()` preserves survivor order, keeps assignment destinations alive during compaction, then destroys the removed tail. It scans once, moves each displaced survivor once, and updates the size directly without entering the capacity-growth path. Range erasure supports overlapping suffix shifts.
Append, emplacement, insertion, and fill-resize may use values from the same array. Those inputs are consumed before relocation or shifting invalidates them.
`shrink_to_fit()` releases unused heap capacity. Extended arrays return to inline storage when `size()` fits, including empty arrays.

The AoS and SoA variants of `cnt::darray`, `cnt::darray_ext`, and `cnt::sarray_ext` share the retention scan in `cnt::detail::retain_array`. AoS compacts live objects by assignment and destroys the discarded tail. SoA compacts fields through Gaia's layout views. A predicate may modify its current element but must not change the array's size or storage.

Relocation into raw AoS storage uses `mem::move_ctor_elements`, which constructs the destination and leaves source destruction to the caller. `mem::move_element` and `mem::move_elements` require live AoS destinations. SoA range moves use source and destination capacities to calculate field strides. Storage ownership and sanitizer annotations stay in the individual containers.

## Multithreading

### Worlds, threads, and allocation arenas

Do not mutate the same World from two threads at once. That includes calling `Query::each()` or `System::exec()` on one World from two threads, even when the queries match disjoint components.

`QueryExecType::Parallel` splits one query across workers under a coordinator-held World lock. Use `ecs::QueryJobBatch` to register multiple queries and dependencies, then call `run()` on the coordinator. It owns job preparation, submission and completion, and applies deferred effects before preparing the next visibility phase. Concurrent callbacks must have compatible component access.

For manual scheduler integration, `Query::job()` prepares work up front on the coordinator and `ecs::QueryJobScope` groups its completion effects. Neither API makes arbitrary concurrent `each()` calls or concurrent job preparation safe. See [scheduler adapters](#scheduler-adapters) for both workflows.

`mem::SmallBlockAllocator`, `ecs::ChunkAllocator`, and `mem::PagedAllocator` are shared by every World in the process and are not locked by default.

To run several Worlds at once, set `GAIA_ALLOC_ARENA_LOCK` to `1` before including gaia.h, or pass `-DGAIA_ALLOC_ARENA_LOCK=1`. The allocators then take a spinlock on `alloc` / `free` / `flush`. That does not make one World safe to mutate from two threads. The default is `0`. With the lock off, assert builds abort if two threads enter an allocator together.

At shutdown the arenas release cached pages and keep their control state available to older static owners. Later frees release each page as soon as it becomes empty.

The job system (`mt::ThreadPool`) has its own synchronization and is not affected by this flag.

### Jobs
To fully utilize your system's potential **Gaia-ECS** allows you to spread your tasks into multiple threads. This can be achieved in multiple ways.

Tasks that can not be split into multiple parts or it does not make sense for them to be split can use `ThreadPool::sched`. It registers a job in the job system and immediately submits it so worker threads can pick it up:
```cpp
mt::Job job0 {[]() {
  InitializeScriptEngine();
}};
mt::Job job1 {[]() {
  InitializeAudioEngine();
}};

ThreadPool &tp = ThreadPool::get();

// Schedule jobs for parallel execution
mt::JobHandle jobHandle0 = tp.sched(job0);
mt::JobHandle jobHandle1 = tp.sched(job1);

// Wait for jobs to complete
tp.wait(jobHandle0);
tp.wait(jobHandle1);
```

When crunching larger data sets it is often beneficial to split the load among threads automatically. This is what `ThreadPool::sched_par` is for. 

```cpp
static uint32_t SumNumbers(std::span<const uint32_t> arr) {
  uint32_t sum = 0;
  for (uint32_t val: arr)
    sum += val;
  return sum;
}
...

constexpr uint32_t N = 1'000'000;
cnt::darray<uint32_t> arr;
...

std::atomic_uint32_t sum = 0;
mt::JobParallel job {[&arr, &sum](const mt::JobArgs& args) {
  sum += SumNumbers({arr.data() + args.idxStart, args.idxEnd - args.idxStart});
  }};

// Schedule multiple jobs to run in parallel. Make each job process up to 1234 items.
mt::JobHandle jobHandle = tp.sched_par(job, N, 1234);
// Alternatively, we can tell the job system to figure out the group size on its own
// by simply omitting the group size or using 0:
// mt::JobHandle jobHandle = tp.sched_par(job, N);
// mt::JobHandle jobHandle = tp.sched_par(job, N, 0);

// Wait for jobs to complete
tp.wait(jobHandle);

// Use the result
GAIA_LOG_N("Sum: %u\n", sum);
```

### Job dependencies

Sometimes we need to wait for the result of another operation before we can proceed. To achieve this we need to use low-level API and handle job registration and submitting jobs on our own.
>**NOTE:<br/>** 
This is because once submitted we can not modify the job anymore. If we could, dependencies would not necessary be adhered to.<br/>
Let us say there is a job A that depends on job B. If job A is submitted before creating the dependency, a worker thread could execute the job before the dependency is created. As a result, the dependency would not be respected and job A would be free to finish before job B.

```cpp
mt::Job job0;
job0.func = [&arr, i]() {
  arr[i] = i;
};
mt::Job job1;
job1.func = [&arr, i]() {
  arr[i] *= i;
};
mt::Job job2;
job2.func = [&arr, i]() {
  arr[i] += i;
};

// Register our jobs in the job system
auto job0Handle = tp.add(job0);
auto job1Handle = tp.add(job1);
auto job2Handle = tp.add(job2);

// Create dependencies
tp.dep(job0Handle, job1Handle);
tp.dep(job1Handle, job2Handle);

// Submit jobs so worker threads can pick them up.
// The order in which jobs are submitted does not matter.
tp.submit(job2Handle);
tp.submit(job1Handle);
tp.submit(job0Handle);

// Wait for the last job to complete.
tp.wait(job2Handle);
```

### Priorities

Nowadays, CPUs have multiple cores. Each of them is capable of running at different frequencies depending on the system's power-saving requirements and workload. Some CPUs contain cores designed to be used specifically in high-performance or efficiency scenarios. Or, some systems even have multiple CPUs.

Therefore, it is important to have the ability to utilize these CPU features with the right workload for our needs. Gaia-ECS allows jobs to be assigned a priority tag. You can either create a high-priority jobs (default) or low-priority ones.

The operating system should try to schedule the high-priority jobs to cores with highest level of performance (either performance cores, or cores with highest frequency etc.). Low-priority jobs are to target slowest cores (either efficiency cores, or cores with lowest frequency).

Where possible, the given system's QoS is utilized (Windows, MacOS). In case of operating systems based on Linux/FreeBSD that do not support QoS out-of-the-box, thread priorities are utilized.

Thread affinity is left untouched because this plays better with QoS and gives the operating system more control over scheduling.

During scheduling, Gaia-ECS keeps worker-local queues and worker-to-worker stealing within the same priority class. If a worker releases a dependent job with a different priority, that job is routed to the matching global queue instead of being kept in the releasing worker's local queue. If that target queue is temporarily full, Gaia-ECS waits for the matching worker class to drain it instead of immediately running cross-priority work inline, unless there are no spawned workers for that priority and inline fallback is required for forward progress. The main thread may still help drain both priority classes while waiting or calling `update()`.

```cpp
// Create a job designated for performance cores
mt::Job job0;
job0.priority = JobPriority::High;
job0.func = ...;
tp.sched(job0);

// Create a job designated for efficiency cores
mt::Job job0;
job0.priority = JobPriority::Low;
job0.func = ...;
tp.sched(job0);
```

### Job behavior

Job behavior can be partial customized. For example, if we want to manage its lifetime manually, on its creation we can tell the threadpool.
```cpp
mt::Job job;
// This job's lifetime won't be managed by the threadpool
job.flags = mt::JobCreationFlags::ManualDelete;
job.func = ...;
mt::JobHandle handle = tp.sched(job);
tp.wait(handle);
// We release the job handle ourselves
tp.del(handle);
```

A job owns its callable until the job is deleted. A default job destroys the callable, and everything it captured, on the thread that ran it before the job is reported done, so captures must be safe to destroy there. A `ManualDelete` job keeps its callable for reuse until `ThreadPool::del()`. Callables larger than `mt::JobFunc::InlineSize` bytes are allocated on the heap.

### Background jobs

Frame jobs are expected to finish within the frame that owns them. Work that can legitimately span multiple frames, such as asset streaming, cache building, or other engine-side background tasks, can be routed to background workers instead.

Background jobs are scheduled with `ThreadPool::sched_background`. They use a separate queue and are not drained by `ThreadPool::update`, so the main thread does not accidentally consume multi-frame work while helping the current frame finish. If no background workers are configured, `ThreadPool::wait` is the explicit fallback path that can execute queued background work on the calling thread.

```cpp
auto& tp = mt::ThreadPool::get();

// Reserve one worker for multi-frame background work.
tp.set_background_workers(1);

mt::Job job;
job.flags = mt::JobCreationFlags::ManualDelete;
job.priority = mt::JobPriority::Low;
job.func = []() {
  StreamTextureChunk();
};

mt::JobHandle handle = tp.sched_background(job);

// Later, when the result is needed:
tp.wait(handle);
tp.del(handle);
```

When the main thread should pick the result up whenever it is ready instead of waiting for it, poll the job once per frame with `ThreadPool::done`. It never blocks and never runs a job, and once it returns true everything the job wrote is visible to the calling thread. Only `ManualDelete` jobs can be polled, because an automatically deleted job releases its handle when it finishes.

```cpp
// Every frame:
if (tp.done(handle)) {
  UseTextureChunk();
  tp.del(handle);
}
```

Background workers are separate from frame workers, but both groups share the thread pool's worker limit. `ThreadPool::workers` reports frame workers only, and `ThreadPool::background_workers` reports background workers only. Background jobs still use `JobPriority` for OS thread priority and QoS hints, but they do not age into frame queues and frame workers do not steal from background queues.

### Threads

The total number of frame execution contexts for the pool is set via `ThreadPool::set_max_workers`. One context is the main thread, so the number of spawned frame workers is one less than the requested count. By default, the number of frame execution contexts is equal to the number of available CPU threads. However, no matter how many threads are requested, the final number is capped by the thread pool's internal worker limit. Background workers are configured separately with `ThreadPool::set_background_workers` and share the same cap. The number of available threads on your hardware can be retrieved via `ThreadPool::hw_thread_cnt`.

```cpp
auto& tp = mt::ThreadPool::get();

// Get the number of hardware threads.
const uint32_t hwThreads = tp.hw_thread_cnt();

// Create "hwThreads - 1" frame worker threads. Make all of them high priority workers.
tp.set_max_workers(hwThreads, hwThreads);

// Create "hwThreads - 1" frame worker threads. Make 1 of them a high priority worker.
// If more than 1 worker thread was created, the rest is dedicated
// for low-priority jobs.
tp.set_max_workers(hwThreads, 1);

// No frame worker threads are used. If there were any before, they are destroyed.
// All processing is happening on the main thread.
tp.set_max_workers(0, 0);
```

The number of frame worker threads for a given performance level can be adjusted via `ThreadPool::set_workers_high_prio` and `ThreadPool::set_workers_low_prio`. The default split uses the detected efficiency-core count where available. If detection is unavailable, all frame workers use high priority.

```cpp
auto& tp = mt::ThreadPool::get();

// Get the number of worker threads available for this system.
const uint32_t workers = tp.workers();

// Set the number of worker threads dedicated for performance cores.
// E.g. if workers==5, this dedicates 4 worker threads for high-performance workloads
// and turns the remaining 1 into an efficiency worker.
tp.set_workers_high_prio(workers - 1);

// Make all workers high-performance ones.
tp.set_workers_high_prio(workers);

// Set the number of worker threads dedicated for efficiency cores.
// E.g. if workers==5, this dedicates 4 worker threads for efficiency workloads loads
// and turns the remaining 1 into a high-performance worker.
tp.set_workers_low_prio(workers - 1);

// Make all workers low-performance ones.
tp.set_workers_low_prio(workers);
```

The main thread normally does not participate as a worker thread. However, if needed, it can join workers by calling `ThreadPool::update` from the main thread.

```cpp
auto& tp = mt::ThreadPool::get();

ecs::World w1, w2;
while (!stopProgram) {
  // Create many jobs here
  // ...

  // Update both worlds
  w1.update();
  w2.update();

  // Help execute jobs on the main thread, too
  tp.update();
}
```

If you need to designate a certain thread as the main thread, you can do it by calling `ThreadPool::make_main_thread` from that thread.

Jobs can also spawn child jobs and call `wait()` from inside worker threads without deadlocking — waiting workers help drain ready work until their target finishes. If your application keeps per-worker scratch buffers or needs thread-local setup/teardown (for example, initializing a profiler or cleaning up third-party thread-local state), use `worker_idx()`, `total_workers()`, and `set_worker_hooks(...)`:

```cpp
auto& tp = mt::ThreadPool::get();
mt::WorkerHooks hooks{};
hooks.pCtx = myProfiler;
hooks.onStart = [](void* pCtx, uint32_t workerIdx) { /* register worker thread */ };
hooks.onExit = [](void* pCtx, uint32_t workerIdx) { /* clean up thread-local state */ };
tp.set_worker_hooks(hooks);
```

Note, the operating system has the last word here. It might decide to schedule low-priority threads to high-performance cores or high-priority threads to efficiency cores depending on how the scheduler decides it should be.

### Running queries on your own threads

If your engine already has its own thread pool, fiber system, or task graph (such as Taskflow, EnkiTS, TBB, OpenMP, or a custom frame graph), you do not have to route everything through `ecs::Sched`. Instead, you can pull prepared work straight out of Gaia-ECS and run it on whatever threads you choose.

Three small types make this work:

1. **`ecs::ExecPool`** — holds one cache-line-aligned `ecs::WorkerExecCtx` per worker thread. While workers run, any chunk version updates, `OnSet` notifications, sorted-query invalidations, and `it.cmd_buffer_st()` structural commands go into that worker's private arena without locking. Keep one pool alive and reuse it every frame.
2. **`ecs::ExecScope`** — opened on the coordinator thread around a parallel phase. It freezes the `World` while workers are active and, when you call `commit()` after joining your threads, replays every recorded command and observer in deterministic order.
3. **`ecs::QueryWork`** — a reusable snapshot of the chunks and row ranges matched by a `Query`. You prepare it on the coordinator, inspect how many batches or entities matched (`batch_cnt()`, `entity_cnt()`, `batch_rows(i)`), split the batch range across your own threads, and call `work.run_range(...)`.

```cpp
ecs::ExecPool pool(w, myThreadCount); // keep and reuse across frames
ecs::QueryWork work;                  // keep and reuse across frames
auto q = w.query().all<Position&>().all<const Velocity>();

auto kernel = [](Position& p, const Velocity& v) {
  p.x += v.x;
};

{
  ecs::ExecScope scope(w, {&pool, false});
  if (work.prepare_typed<decltype(kernel)>(q) == ecs::QueryJobStatus::Ready) {
    const uint32_t batches = work.batch_cnt();
    myScheduler.parallel_for(batches, [&](uint32_t idxStart, uint32_t idxEnd, uint32_t workerIdx) {
      work.run_range({idxStart, idxEnd}, pool.worker(workerIdx), kernel);
    });
  }
  scope.commit(); // commits deferred versions, commands, and observers deterministically
}
```

#### Locked vs. frozen Worlds (concurrent reads and queries)

During an ordinary single-threaded `Query::each()`, Gaia-ECS **locks** the `World` (`world.locked() == true`). Locking prevents structural changes (adding/removing entities or components), but internal caches and counters — such as the world version counter, lazy relation traversal caches, and query group caches — are still updated on the calling thread. Because of those internal updates, two threads must not share a `World` that is only locked.

Opening an `ecs::ExecScope` goes one step further and **freezes** the `World` (`world.frozen() == true`, which also implies `world.locked() == true`). While a `World` is frozen, shared internal caches and counters stay read-only and cache misses fall back to thread-local scratch buffers. This lets multiple worker threads safely run the following on the same `World` at the same time:

- Pre-compiled retained queries (`w.query().all<...>().compile()`, then `q.each(...)`) whose component writes are disjoint
- Uncached queries (`w.uquery()...`)
- Direct component and relation lookups (`w.get()`, `w.has()`, `w.target()`, `w.targets()`, `w.sources()`, `w.is()`)

Compile retained cached queries on the coordinator with `.compile()` before dispatching workers, and refresh any dirty cached queries by calling `w.sync_queries()` (or passing `{&pool, true}` to `ExecScope`. `World::systems_run()` refreshes dirty cached queries automatically before parallel batches and is O(1) when nothing changed). Do not create brand-new uncompiled cached `w.query()` objects or register new component types from worker threads while frozen.

#### Driving a compiled `ExecGraph` from your own scheduler

You can also let `ecs::ExecGraph` figure out phases and dependencies, then step through those phases inside your own frame graph:

```cpp
graph.compile(); // call once per frame, rebuilds only when something relevant changed

for (uint32_t p = 0; p < graph.phase_cnt(); ++p) {
  if (graph.phase_is_main_thread(p)) {
    graph.run_main_thread_phase(p);
    continue;
  }

  ecs::ExecScope scope(w, {&pool, false});
  ecs::ExecGraph::PreparedPhase phase;
  if (graph.prepare_phase(p, scope, phase) == ecs::QueryJobStatus::Ready) {
    // Dispatch phase.nodes() according to phase.deps() on your own scheduler,
    // calling phase.run_range(localIdx, {idxStart, idxEnd}, pool.worker(workerIdx)).
    run_phase_on_my_scheduler(phase, pool);
  }
  scope.commit();
}
```

The phases stay fixed until the next `compile()`. Make any change that affects conflict detection (such as component inheritance or registered query access) before `compile()`, not from a node whose successors still execute under the current frame's plan.

### Scheduler adapters

If you already have your own task scheduler or are integrating Gaia-ECS into a larger engine, ECS parallel execution can be routed through a custom scheduler instead of the built-in Gaia thread pool.

In addition to the core callbacks (`sched`, `sched_par`, `add`, `add_par`, `submit`, `dep`, `wait`, `del`), `ecs::Sched` provides optional callbacks (`done`, `worker_cnt`, `worker_idx`, `submit_n`, `wait_n`). Leaving any of them null falls back safely, while implementing `worker_cnt` and `worker_idx` lets Gaia-ECS index directly into per-worker `ExecPool` slots with zero synchronization. `World::systems_run()`, `QueryJobBatch::run()`, and `ExecGraph::run()` batch parallel submission and waiting through `submit_n` and `wait_n` when available. If a wrapper copies `ecs::sched_def()` and overrides `submit` or `wait` without replacing `submit_n` or `wait_n`, `ecs::sched_submit_n` and `ecs::sched_wait_n` automatically fall back to the overridden per-token callbacks instead of bypassing them.

Scheduler task descriptors carry `SchedFlags`. When `SchedFlags::Background` is present, the adapter should route the task to a scheduler lane that is allowed to outlive the current frame. The default Gaia-ECS scheduler maps this flag to `ThreadPool::sched_background`. External adapters need to preserve it for both `SchedTaskDesc` and `SchedParDesc` so background work does not silently fall back to a frame-bound queue.

```cpp
struct MySchedCtx {
  MyEngine::Scheduler* scheduler;
};

static ecs::SchedToken MyRunTask(void* pCtx, const ecs::SchedTaskDesc* pDesc) {
  auto& ctx = *(MySchedCtx*)pCtx;
  const auto desc = *pDesc;
  const bool background = ecs::sched_flags_has(desc.flags, ecs::SchedFlags::Background);
  const auto lane = background ? MyEngine::Lane::Background : MyEngine::Lane::Frame;

  auto token = ctx.scheduler->run(
    [desc]() {
      desc.invoke(desc.pCtx);
    },
    lane);

  ecs::SchedToken out{};
  out.value[0] = token.raw0;
  out.value[1] = token.raw1;
  return out;
}

static ecs::SchedToken MyRunParallel(void* pCtx, const ecs::SchedParDesc* pDesc) {
  auto& ctx = *(MySchedCtx*)pCtx;
  const auto desc = *pDesc;
  const bool background = ecs::sched_flags_has(desc.flags, ecs::SchedFlags::Background);
  const auto lane = background ? MyEngine::Lane::Background : MyEngine::Lane::Frame;

  auto token = ctx.scheduler->parallel_for(
    desc.itemCount,
    [desc](uint32_t idxStart, uint32_t idxEnd) {
      desc.invoke(desc.pCtx, idxStart, idxEnd);
    },
    lane);

  ecs::SchedToken out{};
  out.value[0] = token.raw0;
  out.value[1] = token.raw1;
  return out;
}

static void MyWait(void* pCtx, ecs::SchedToken token) {
  auto& ctx = *(MySchedCtx*)pCtx;
  ctx.scheduler->wait(token.value[0], token.value[1]);
}

static void MyDel(void* pCtx, ecs::SchedToken token) {
  auto& ctx = *(MySchedCtx*)pCtx;
  ctx.scheduler->release(token.value[0], token.value[1]);
}

MySchedCtx schedCtx{&engineScheduler};

ecs::Sched sched{};
sched.pCtx = &schedCtx;
sched.sched = &MyRunTask;
sched.sched_par = &MyRunParallel;
sched.wait = &MyWait;
sched.del = &MyDel;

ecs::World w;
w.set_sched(sched);
```

After installing the scheduler via `World::set_sched`, ECS paths that use `QueryExecType::Parallel`, `QueryExecType::ParallelPerf`, or `QueryExecType::ParallelEff` route their multithreaded workload through it:

```cpp
ecs::Query q = w.query().all<Position>();
q.each([](const Position&) {
  // ... runs through your custom scheduler
}, ecs::QueryExecType::Parallel);

w.system().all<Velocity>().mode(ecs::QueryExecType::Parallel).on_each([](Velocity&) {
  // ... runs through your custom scheduler
});
```

### Migrating query jobs from 1.0.0

The query-job changes below are **behaviorally breaking compared with 1.0.0**, even though existing `query.job(callback, mode)` calls still compile. Ordinary synchronous `each()` usage, including blocking parallel `each()`, does not require migration. `QueryJobBatch` is optional, not a requirement for every ECS job.

- **Matching happens at preparation time.** In 1.0.0, `Default` jobs entered `each()` when executed. Some parallel query paths also used that fallback. All query jobs now select their rows and evaluate changed filters when `job()` is called on the coordinator. Component values remain live, not copied. A dependency between already-created `SchedJob` objects only orders execution. It does not refresh the successor's matches.
- **Default jobs protect World structure earlier.** Nonempty jobs now hold structural protection from preparation through cleanup, including `Default` jobs. Finish setup before creating jobs. Prepare overlapping jobs before submitting any, then submit, wait and delete them on the coordinator. Do not change World structure or execute nested queries from their callbacks. The 1.0.0 API already warned against structural changes that invalidate a pending query.
- **Empty Default jobs no longer create a deferred task.** A query with no matching rows returns an invalid job at preparation time. Use the optional `QueryJobStatus*` argument to distinguish `Empty` from `InvalidMode`, `UnsupportedScheduler` or `MissingOverride`.
- **Deferred jobs require deferred scheduler support.** The 1.0.0 immediate fallback through `sched` or `sched_par` is no longer used by `Query::job()`. Custom adapters need `add` for Default jobs or `add_par` for parallel jobs, plus `submit`, `wait` and `del`. Immediate-only adapters can still serve blocking parallel `each()`.
- **Waiting for one job may not publish its effects yet.** Chunk change versions, observer notifications and structural commands remain deferred while sibling jobs or enclosing locks protect the World. Do not rely on an individual wait to make these effects visible while other jobs are pending.
- **Iterator command buffers are work-item local inside prepared jobs.** `it.cmd_buffer_st()` no longer selects the shared World buffer there. Record commands in it and let coordinator completion replay them. Preregister component types used by worker commands, and keep temporary entity IDs within the buffer that created them. Outside prepared jobs, this API still selects the World's buffer. `it.cmd_buffer_mt()` remains shared.
- **Inherited writable arguments need local overrides.** Prepared typed jobs reject missing local overrides with `MissingOverride` rather than creating them during worker execution. Create the overrides before preparation, or stage them through a predecessor's command buffer and prepare the writable query after those commands have been applied.

For dependent queries, the recommended migration is [registering a `QueryJobBatch`](#running-several-queries) with `add()`, expressing effects-visible ordering with `dep()`, then calling `run()`. The batch prepares each successor after its prerequisites and their deferred effects complete. It also owns submission, waits and cleanup. Use [manual query jobs](#manual-query-jobs) and the new `QueryJobScope` only when the application needs to own individual job handles.

### Query batch details

Start with [running several queries](#running-several-queries). The following details cover reusable registrations, failure handling and advanced scheduling choices.

`add(query, callback, mode = QueryExecType::Default)` copies the callback and returns a batch-local handle. It does not match the query or lock the World. The batch owns callbacks and execution jobs, not the queries or World. Keep those objects alive and at stable addresses for the batch's lifetime. Each run reads the queries' current configuration and uses fresh callback copies. Store persistent application state outside those copies.

- `dep(first, second)` completes the first job and applies its deferred effects before matching the second query. Use this when structural commands, observer reactions or changed filters must be visible to the successor.
- `barrier()` separates all earlier registrations from subsequent registrations. Later queries are prepared after earlier groups complete and apply their effects.
- `run()` synchronously prepares each phase, wires dependencies, submits and waits on phase work in batches via `submit_n` and `wait_n`, and deletes its jobs. Its compiled phase plan is cached across runs and automatically rebuilt whenever a registered query's `sched_version()` or component inheritance (`Is`) changes. No work survives the call. The batch can be run again.

Declared query access conflicts add payload-order dependencies automatically. Explicit dependencies take precedence over registration order. Unordered conflicting registrations follow registration order. Access through captured objects or undeclared World lookups remains the application's responsibility. A query marked `main_thread()` runs synchronously on the calling coordinator in its own phase, with completion boundaries before and after it, regardless of the requested execution mode.

Use batch methods only on the coordinator, not from scheduler workers. Do not overlap `run()` with unrelated prepared jobs on the same World. Worker registrations require `submit`, `wait` and `del`, with `add` for `Default` execution and `add_par` for parallel execution. The scheduler needs `dep` only when the plan has dependencies within one phase, including inferred access conflicts. Visibility boundaries do not require it. Main-thread-only batches need no scheduler callbacks. These requirements are checked before preparing jobs and conservatively include registrations that match no rows.

`run()` reports `Completed` even when registered queries match no rows. `Empty` means there are no registrations. Check other results such as `Busy`, `Cycle`, `WrongWorld`, `UnsupportedScheduler` and `PreparationFailed` instead of treating them as empty work. For `PreparationFailed`, `batch.failure()` identifies the rejected registration and its `QueryJobStatus`:

```cpp
if (batch.run() == ecs::QueryJobBatch::Result::PreparationFailed) {
  const auto failure = batch.failure();
  // failure.handle.index identifies the registration returned by add().
  if (failure.status == ecs::QueryJobStatus::MissingOverride) {
    // Create the required local overrides before retrying the batch.
  }
}
```

The diagnostic is cleared at the start of each non-busy run. A `Busy` attempt preserves it. Its status is meaningful only when `failure.handle.owner` is non-null. Graph and scheduler errors have no query-preparation diagnostic. A preparation failure can occur after earlier phases have already completed and does not roll them back. Invalid execution modes are rejected before any callbacks run, including for main-thread registrations. Dependency methods return `false` for invalid handles or mutation during a run. Backward dependencies across a barrier are rejected as cycles.

#### Payload-only dependencies

Use `dep()` by default. As an optimization, `dep_payload(first, second)` orders callback execution without requiring an effects-visibility boundary. Both queries can be prepared against the same World state. The successor can read updated component values, but the edge does not refresh its matching or changed filters, or deliver prerequisite commands and observer reactions. Use this only when those effects are not needed by the successor.

### Manual query jobs

An external scheduler does not require this lower-level API. Keep using `QueryJobBatch` unless your application needs to own individual scheduler jobs. For manual integration, queries and systems can instead be added as scheduler-owned work without submitting immediately. Use `ecs::QueryJobScope` to group completion effects while retaining ownership of the job wrappers:

```cpp
auto positions = w.query().all<Position&>();
auto velocities = w.query().all<Velocity&>();
ecs::QueryJobScope scope(w);
ecs::QueryJobStatus status;
auto positionJob = positions.job([](Position& p) { p.x += 1; },
    ecs::QueryExecType::Default, &status);
auto velocityJob = velocities.job([](Velocity& v) { v.x += 1; });
positionJob.submit();
velocityJob.submit();
positionJob.wait();
velocityJob.wait();
const bool finished = scope.finish();
GAIA_ASSERT(finished);
// Check status if positionJob is invalid to distinguish empty work from failure.
```

`SchedJob` is move-only and owns its scheduler token and prepared callback state. When coordinating multiple `SchedJob` objects manually, `ecs::sched_submit_jobs(sched, jobs)` and `ecs::sched_wait_jobs(sched, jobs)` submit or wait on a span of `SchedJob*` in one batch through `submit_n` and `wait_n`. `Query::job(callback, execType = QueryExecType::Default, status = nullptr)` prepares matching, enabled rows, sorting, and changed filters right away on the coordinator. This snapshots row membership and callback metadata, not component values. For manual dependencies, call `successor.dep(prerequisite)` before submission. Such an edge orders execution but cannot make an already prepared query match newly added rows or newly changed chunks. Unlike the owning batch's `dep()`, it does not create a new matching phase.

The optional third argument is an `ecs::QueryJobStatus*`. `Ready` means a job was prepared. `Empty` returns an invalid job because there are no matching rows. `InvalidMode`, `UnsupportedScheduler` and `MissingOverride` also return invalid jobs, but indicate failure rather than empty work. An unavailable or incomplete deferred scheduler is rejected without consuming changed-filter state.

`Default` adds one serial worker task over the prepared set. Parallel modes expose parallel-for work. Grouped, selected-group, sorted, entity-seeded, sparse and inherited query paths also execute prepared work rather than entering `each()` on a worker. Parallel callbacks do not preserve sorted or grouped callback order.

`QueryJobScope` enrolls jobs prepared while it is active and holds the structural lock. Prepare all overlapping jobs before submitting any. Submit, wait and delete wrappers on the coordinator. After every enrolled job has been waited for or cancelled with `del()`, `finish()` releases the scope's lock and finalizes the scope. It returns `false` while an enrolled job remains unfinished. Effects are applied in preparation order only when no enclosing structural lock remains. A `true` result therefore does not guarantee visibility under an enclosing lock. Finish before destroying the scope. It does not own, submit or wait for your jobs. Without a scope, coordinator waits or deletions finalize jobs, but deferred effects wait until other prepared jobs release the World's structural locks. Waiting for one job alone is not a structural visibility boundary while sibling jobs still hold those locks.

Keep queries, shared caches, callback context and World alive and structurally unchanged while jobs are prepared. Concurrent callbacks must have compatible component access. Do not mutate World structure directly, execute nested queries or prepare jobs concurrently. These APIs do not support arbitrary concurrent `each()` calls on one World.

**Recording structural changes in jobs**

Inside a prepared query callback, `it.cmd_buffer_st()` returns a private command buffer for that prepared work item, including in parallel modes. Record `add`, `set`, `del`, copy or instantiate commands there instead of changing World structure directly. Commands are replayed on the coordinator at a safe completion boundary. Replay follows job preparation order and then prepared range order, not worker completion order or the order in which jobs are waited for or deleted. This applies to scoped, batched and unscoped jobs. An ExecScope with its own ExecPool replays as one unit, in commit order relative to unscoped jobs. Do not commit the buffer from a worker. Outside prepared jobs, `it.cmd_buffer_st()` still returns the World's single-threaded buffer. `it.cmd_buffer_mt()` remains the shared World multi-threaded buffer.

Register every component type used by worker commands on the coordinator before preparing jobs, for example with `w.add<Position>()`. Recording a command must not register a new type while workers are running. Temporary entity IDs belong only to the buffer that created them. Use them only in subsequent commands in that same buffer, not in another job or range, a captured cross-worker list or a direct World lookup. Do not retain a private buffer or its temporary IDs for a later run.

Typed inherited reads bind their component owners during preparation. Writable inherited callback arguments require preexisting local overrides for every affected entity, in both archetype/chunk and sparse storage. A job needing a missing override is rejected with `MissingOverride`. Create overrides on the coordinator before preparing work, or record an explicit `add` or `set` through an iterator's command buffer and put the writable query in a later batch phase using `dep()` or `barrier()`. Use `add` when attaching a missing component. `set` requires the component to exist, possibly through inheritance, and can stage a local override. A staged command does not provide a writable reference inside the recording callback. The local override must already exist when the writable job is prepared.

For a fully deferred external scheduler, implement `add` / `add_par`, `submit`, `dep`, `wait`, and `del`. If only `sched` / `sched_par` are provided, Gaia-ECS can still run blocking parallel query/system execution through the adapter, but `Query::job(...)` / `System::job()` cannot produce truly deferred dependency-ready work because the scheduler has no separate add step.

Deferred adapters should make the same background decision inside `add` and `add_par`, store it with the scheduler-owned token, and keep `submit` from moving background work back into a frame queue.

If no scheduler is installed, Gaia-ECS falls back to its built-in `gaia::mt::ThreadPool`.

This adapter hook affects ECS parallel query/system execution and explicit `ecs::sched_*` submissions. The low-level `gaia::mt::ThreadPool` API remains available directly when you want to use Gaia's jobsystem yourself.

## Customization

Certain aspects of the library can be customized.

### Logging

All logging is handled via **GAIA_LOG_x** function. There are 4 logging levels:
```cpp
GAIA_LOG_D("This is a debug log");
GAIA_LOG_N("This is an info log");
GAIA_LOG_W("This is a warning log");
int x = 0;
float f = 10.123f;
GAIA_LOG_E("This is an error log. %d,%.2f", x, f);
```

Overriding how logging behaves is possible via `util::set_log_func` and `util::set_log_line_func`. The first one overrides the entire gaia logging behavior. The second one keeps the internal logic intact, and only changes how logging a single line is handled.

To override the entire logging logic you can do:
```cpp
void MyCustomLogger(util::LogLevel level, const char* fmt, va_list args) {
  char buf[2048];
  GAIA_STRFMT(buf, sizeof(buf), fmt, args);
	// Do whatever you want — e.g., forward to engine logger.
  printf("[CUSTOM] %s\n", buf);
}

util::set_log_func(MyCustomLogger);
GAIA_LOG_N("gaia-ecs"); // this will use MyLineLogger
util::set_log_func(nullptr);
GAIA_LOG_N("gaia-ecs"); // this will use the default implementation
```

If you just want to handle formatted, null-terminated messages (the usual case) and do not want to worry about anything else:
```cpp
void MyLineLogger(util::LogLevel level, const char* msg) {
  // Print a line-terminated message
  printf("[CUSTOM LINE] %s\n", msg);
}

util::set_log_line_func(MyLineLogger);
GAIA_LOG_N("gaia-ecs"); // this will use MyLineLogger
util::set_log_line_func(nullptr);
GAIA_LOG_N("gaia-ecs"); // this will use the default implementation
```

Because you might want to commit all your logs only at a specific point in time you can also override the flushing behavior:
```cpp
void MyLogFlusher(util::LogLevel level) {
  fflush(stdout);
}

util::set_log_flush_func(MyLogFlusher);
util::log_flush(); // this will use MyLogFlusher to flush flogs
util::set_log_flush_func(nullptr);
util::log_flush(); // this will use the default implementation
```

By default all loging is done directy to stdout (debug, info) or stderr (warning, error). No custom caching is implemented.

If this is undesired, and you want to use gaia-ecs also as a simple logging server, you can do so by invoking following commands before you start using the library:
```cpp
util::set_log_func(util::detail::log_cached);
util::set_log_flush_func(util::detail::log_flush_cached);
```

Once called, all logs below the level of warning are going to be cached. They will be flushed either when the cache is full, when a warning or an error is logged, or when the flush is requested manually via **util::log_flush**.

The size of the cache can be controlled via preprocessor definitions **GAIA_LOG_BUFFER_SIZE** (how large logs can grow in bytes before flush is triggered) and **GAIA_LOG_BUFFER_ENTRIES** (how many log entries are possible before flush is triggered).

# Requirements

## Compiler
Compiler with a support of [C++17](https://en.cppreference.com/w/cpp/17) is required.<br/>
The project is [continuously tested](https://github.com/richardbiely/gaia-ecs/actions/workflows/build.yml) and guaranteed to build warning-free on the following compilers:<br/>
- [MSVC](https://visualstudio.microsoft.com/) 15 (Visual Studio 2017) or later<br/>
- [Clang](https://clang.llvm.org/) 7 or later<br/>
- [GCC](https://www.gnu.org/software/gcc/) 10 or later<br/>

## Dependencies
[CMake](https://cmake.org) 3.14 or later is required to prepare the build. Other tools are officially not supported at the moment. However, nothing stops you from placing [gaia.h](#single-header) into your project.

Unit testing is handled via [doctest](https://github.com/onqtam/doctest.git). It can be controlled via -DGAIA_BUILD_UNITTEST=ON/OFF when configuring the project (OFF by default).

macOS Apple Clang does not compile Linux-only code such as POSIX semaphores. It also does not emit some Clang 18 diagnostics that GitHub coverage treats as errors. Run `make test-linux-clang` to compile the unit tests with Ubuntu Clang inside Docker.

# Installation

## CMake
The following shows the steps needed to build the library:

```bash
# Check out the library
git clone https://github.com/richardbiely/gaia-ecs.git
# Go to the library root
cd gaia-ecs
# Make a build directory
cmake -E make_directory "build"
# Generate cmake build files (Release for Release configuration)
cmake -DCMAKE_BUILD_TYPE=Release -S . -B "build"
# ... or if you use CMake older than 3.13 you can do:
# cmake -E chdir "build" cmake -DCMAKE_BUILD_TYPE=Release ../
# Build the project
cmake --build "build" --config Release
```

To target a specific build system you can use the [`-G` parameter](https://cmake.org/cmake/help/latest/manual/cmake-generators.7.html#manual:cmake-generators(7)):
```bash
# Microsoft Visual Studio 2022, 64-bit, x86 architecture 
cmake -G "Visual Studio 17 2022" -A x64 ...
# Microsoft Visual Studio 2022, 64-bit, ARM architecture 
cmake -G "Visual Studio 17 2022" -A ARM64 ...
# XCode
cmake -G Xcode ...
# Ninja
cmake -G Ninja
```

>**NOTE**<br/>
When using MacOS you might run into a few issues caused by the specifics of the platform unrelated to Gaia-ECS. Quick way to fix them is listed below.
>
> CMake issue:<br/>
> After you update to a new version of Xcode you might start getting "Ignoring CMAKE_OSX_SYSROOT value: ..." warnings when building the project. Residual cmake cache is to blame here. A solution is to delete files generated by cmake.
>
> Linker issue:<br/>
> When not building the project from Xcode and using `ld` as your linker, if XCode 15 or later is installed on your system you will most likely run into various issues: https://developer.apple.com/documentation/xcode-release-notes/xcode-15-release-notes#Linking. In the CMake project a workaround is implemented which adds "-Wl,-ld_classic" to linker settings but if you use a different build system or settings you might want to do same. This workaround can be enabled via "-DGAIA_MACOS_BUILD_HACK=ON".

To build the project using **Emscripten** you can do the following:
```bash
# Generate cmake build files inside build-wasm directory
emcmake cmake -S . -B build-wasm -DGAIA_BUILD_EXAMPLES=ON
# Build the project
cmake --build build-wasm/src/examples/example_wasm -j
# Run the project inside the webbrowser.
emrun --browser chrome --port 8080 --serve_root build-wasm/src/examples/example_wasm gaia_example_wasm.html
```

### Project settings
Following is a list of parameters you can use to customize your build

Parameter | Description      
-|-
**GAIA_BUILD_UNITTEST** | Builds the [unit test project](#testing)
**GAIA_BUILD_BENCHMARK** | Builds the [benchmark project](#benchmarks)
**GAIA_BUILD_EXAMPLES** | Builds [example projects](#examples)
**BUILD_TESTING** | Registers available example smoke tests with CTest when examples are built (ON by default)
**GAIA_GENERATE_CC** | Exports `compile_commands.json` and copies it to `ninja/compile_commands.json` for tooling when the active generator supports it
**GAIA_GENERATE_DOCS** | Builds the [documentation](#documentation)
**GAIA_GENERATE_SINGLE_HEADER** | Generates a [single-header](#single-header) version of the framework (`ON` by default when Gaia is the top-level project)
**GAIA_FORMAT_SINGLE_HEADER** | Formats the generated single header with `clang-format` when available (`ON` by default)
**GAIA_PROFILER_CPU** | Enables CPU [profiling](#profiling) features
**GAIA_PROFILER_MEM** | Enabled memory [profiling](#profiling) features
**GAIA_PROFILER_BUILD** | Builds the [profiler](#profiling) ([Tracy](https://github.com/wolfpld/tracy) by default)
**GAIA_USE_SANITIZER** | Applies the specified set of [sanitizers](#sanitizers)
**GAIA_FUNC_WRAPPER_SMALLBLOCK** | Uses `SmallBlockAllocator` for `SmallFunc` and `MoveFunc` callables that are too large for their inline buffer. Enabled by default. Set to `0` to allocate those larger callables with the platform heap instead.
**GAIA_ALLOC_ARENA_LOCK** | Process-wide spinlock on alloc/free/flush of `mem::SmallBlockAllocator`, `ecs::ChunkAllocator`, and `mem::PagedAllocator`. Off by default (`0`). Set to `1` to allow independent Worlds to mutate concurrently. With the lock off, assert builds abort if two threads enter an allocator at once. See [Worlds, threads, and allocation arenas](#worlds-threads-and-allocation-arenas).
**GAIA_FORCE_DEBUG** | Forces `GAIA_DEBUG` and Gaia asserts on even in optimized configurations
**GAIA_DISABLE_ASSERTS** | Disables all Gaia asserts even in Debug builds

### Asserts
Gaia asserts when asserts are enabled. Debug builds enable them by default. Optimized builds strip them unless you set `GAIA_FORCE_DEBUG`. Keep asserts enabled while developing. Do not treat stripped asserts as missing bounds checks.

Asserts catch contract misuse. They are not a Release error-handling path. Guarding every possible bad input on every call would be too expensive in hot paths. The better design is a contract of valid input. Gaia trusts that contract in optimized builds.

### Debug builds
Build Debug configurations with `-Og` instead of the default `-O0` on GCC and Clang. Gaia is a header-only template library. At `-O0` none of its small accessors are inlined, so every `has`, `get`, `set` and view pays several layers of function calls. Asserts and `GAIA_DEBUG` follow `NDEBUG`, not the optimization level, so they stay enabled at `-Og`. Debug info is kept too; a debugger may show some locals as optimized out.

```bash
cmake -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS_DEBUG="-g -Og" -S . -B "build"
```

### Sanitizers
Possible options are listed in [cmake/sanitizers.cmake](https://github.com/richardbiely/gaia-ecs/blob/main/cmake/sanitizers.cmake).<br/>
Note, that some options don't work together or might not be supported by all compilers.
```bash
cmake -DCMAKE_BUILD_TYPE=Release -DGAIA_USE_SANITIZER=address -S . -B "build"
```

### Single-header
**Gaia-ECS** is shipped also as a [single header file](https://github.com/richardbiely/gaia-ecs/blob/main/single_include/gaia.h) which you can simply drop into your project and start using.

To generate the amalgamated header use the following command inside your root directory on Unix:
```bash
./make_single_header.sh [--format|--no-format] [clang-format-executable]
```

On Windows you can call:
```bash
./make_single_header.bat [--format|--no-format] [clang-format-executable]
```

Default behavior is to format the generated header when `clang-format` is available. Use `--no-format` to skip the formatting pass.

Creation of the single header can be automated via `-DGAIA_GENERATE_SINGLE_HEADER=ON` (ON by default when Gaia is the top-level project).
Projects that add Gaia with FetchContent or `add_subdirectory` compile the committed header unless they turn the option on. The generator reads and writes inside the Gaia source tree (`PROJECT_SOURCE_DIR`), so regenerating leaves their checkout of Gaia modified, and FetchContent then fails to update it once the header changes upstream.

Formatting is controlled by `-DGAIA_FORMAT_SINGLE_HEADER=ON/OFF` and defaults to `ON`.
If formatting is enabled but `clang-format` is not available the header is still generated, it just skips the formatting pass.

## Conan
Gaia-ECS also ships with a Conan 2 recipe in [`pkg/conan`](https://github.com/richardbiely/gaia-ecs/tree/main/pkg/conan).

To validate the package locally:
```bash
conan create pkg/conan --build=missing -s build_type=Release -s compiler.cppstd=17
```

# Repository structure

## Examples
The repository contains some code examples for guidance.<br/>
Examples are built if GAIA_BUILD_EXAMPLES is enabled when configuring the project (OFF by default).

Project name | Description      
-|-
[External](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example_external)|A dummy example showing how to use the framework in an external project.
[Standalone](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example1)|A dummy example showing how to use the framework in a standalone project.
[DLL](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example_dll) and [app](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example_app)|The DLL exports the World wrapper’s constructor, cleanup and destructor so allocation and release stay in the same module.
[Basic](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example2)|Simple example using some basic features of the framework.
[Query jobs](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example_query_jobs)|Parallel iteration and dependent query batches. Runs the same batch with Gaia's scheduler and a small external scheduler adapter, with no manual job management in application code.
[Roguelike](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example_roguelike)|Playable five-floor dungeon demonstrating application architecture, systems, phases, prefabs, relationships, change detection, command buffers, and deterministic collision. See the [example README](https://github.com/richardbiely/gaia-ecs/blob/main/src/examples/example_roguelike/README.md).
[WASM](https://github.com/richardbiely/gaia-ecs/tree/main/src/examples/example_wasm)|WebAssembly example that runs in the browser and now includes a lightweight Explorer-style UI for inspecting entities/components in real time.

>**NOTE:** To build the WASM example with **Emscripten**:
```bash
emcmake cmake -S . -B build-wasm -DGAIA_BUILD_EXAMPLES=ON
cmake --build build-wasm/src/examples/example_wasm -j
emrun --browser chrome --port 8080 --serve_root build-wasm/src/examples/example_wasm gaia_example_wasm.html
```

## Benchmarks
To be able to reason about the project's performance and prevent regressions benchmarks were created.

Benchmarking relies on [picobench](https://github.com/iboB/picobench). It can be controlled via -DGAIA_BUILD_BENCHMARK=ON/OFF when configuring the project (OFF by default).

Project name | Description      
-|-
[Duel](https://github.com/richardbiely/gaia-ecs/tree/main/src/perf/duel)|Compares various coding approaches — basic OOP with scattered heap data, OOP with allocators to control memory fragmentation, and different data-oriented designs—against our ECS framework. Data-oriented performance (DOD) is the target we aim to match or approach, as it represents the fastest achievable level.
[App](https://github.com/richardbiely/gaia-ecs/tree/main/src/perf/app)|Somewhat similar to Duel but measures in a more complex scenario. Inspired by [ECS benchmark](https://github.com/abeimler/ecs_benchmark).
[Perf](https://github.com/richardbiely/gaia-ecs/tree/main/src/perf/perf)|Measures performance of various parts of the project.
[Multithreading](https://github.com/richardbiely/gaia-ecs/tree/main/src/perf/mt)|Measures performance of the job system.

## Profiling
It is possible to measure the performance and memory usage of the framework via any 3rd party tool. However, support for [Tracy](https://github.com/wolfpld/tracy) is added by default.

![tracy_1](docs/img/tracy_1.png)
![tracy_2](docs/img/tracy_2.png)

CPU profiling can be controlled via `-DGAIA_PROFILER_CPU=ON/OFF` (OFF by default).

Memory profiling can be controlled via `-DGAIA_PROFILER_MEM=ON/OFF` (OFF by default).

The Tracy profiler GUI can be built via `-DGAIA_PROFILER_BUILD=ON` (OFF by default). The GUI is always built as an optimized host tool in one shared repo-local build directory:

```text
build/tools/tracy-profiler-build
```

The runnable output path is stable across project builds (Debug, Release, and RelWithDebInfo, etc.):

```text
build/tools/tracy-profiler/tracy-profiler
build/tools/tracy-profiler/tracy-profiler.exe
```

>**NOTE:<br/>** This is a low-level feature mostly targeted for maintainers. However, if paired with your own profiler code it can become a very helpful tool.

Custom profiler support can be added by overriding GAIA_PROF_* preprocessor definitions:
```cpp
#define GAIA_PROF_FRAME my_profilers_frame_function
#define GAIA_PROF_SCOPE my_profilers_zone_function
...
#include <gaia.h>
```

## Testing
The project is thoroughly tested via thousands of unit tests covering essentially every feature of the framework. Benchmarking relies on [picobench](https://github.com/iboB/picobench).

It can be controlled via -DGAIA_BUILD_UNITTEST=ON/OFF (OFF by default).

## Documentation

The documentation is based on [doxygen](http://www.doxygen.nl). Building it manually is controlled via -DGAIA_GENERATE_DOCS=ON/OFF (OFF by default).

Doxygen reads the source headers under `include/gaia` and this README directly. It does not parse the generated `single_include/gaia.h` file.

The documentation build treats missing parameter, return-value, template-parameter, and enum-value documentation as errors.

The API reference is created in HTML format in ```your_build_directory/docs/html``` directory.

The latest version is always available [online](https://richardbiely.github.io/gaia-ecs/).

### Agent skill

Usage guidance for coding agents is provided in [`.agents/skills/gaia-ecs/SKILL.md`](https://github.com/richardbiely/gaia-ecs/blob/main/.agents/skills/gaia-ecs/SKILL.md).

# Future
To see what the future holds for this project navigate [here](https://github.com/users/richardbiely/projects/1/views/1)

# Contributions

Requests for features, PRs, suggestions, and feedback are highly appreciated.

Make sure to visit the project's [discord](https://discord.gg/wJjK72yze2) or the [discussions section](https://github.com/richardbiely/gaia-ecs/discussions) here on GitHub. If necessary, you can contact me directly either via the e-mail (you can find it on my [profile page](https://github.com/richardbiely)) or you can visit my [X](https://www.x.com/richardbiely).

If you find the project helpful, do not forget to leave a star. You can also support its development by becoming a [sponsor](https://www.github.com/sponsors/richardbiely), or making a donation via [PayPal](https://paypal.me/richardbiely).

Thank you for using the project. You rock! :)

# License

Code and documentation Copyright (c) 2021-2026 Richard Biely.

Code released under the [MIT license](https://github.com/richardbiely/gaia-ecs/blob/master/LICENSE).

![gaia-ecs-small](docs/img/logo_small.png)
