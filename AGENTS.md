# AGENTS.md

## Purpose

This repository is Gaia-ECS. All changes, examples, benchmarks, tests, documentation, and explanations must stay grounded in Gaia-ECS itself. Do not drift into generic ECS patterns or assumptions.

## Core rules

- Use Gaia-ECS-native terminology, APIs, and constraints.
- Do not substitute patterns from other ECS libraries.
- Keep performance-critical paths simple, explicit, and measurable.
- Avoid speculative claims. Everything performance-related must be verified.
- Compilation time and runtime must both stay fast.
- Keep header dependencies acyclic and respect Gaia's header-tier order: base config (`config/config*.h`, `config/logging.h`) has zero dependencies on higher layers; `core/` and `meta/` sit below `mem/`, `cnt/`, `util/`, `ser/`, `mt/`, and `ecs/`; `mem/` primitives (`mem_alloc.h`, `mem_utils.h`, `data_layout_policy.h`) sit below `cnt/`, while pool allocators (`slab_pool.h`, `smallblock_allocator.h`, `paged_allocator.h`) may use non-allocating `cnt/` headers and logging; `ecs/` is the top layer and must not be included by lower layers.
- Never bypass Gaia's logging, assert, profiler, or allocator hooks with raw standard-library substitutes (such as replacing `GAIA_LOG_*` with `fprintf`/`abort`); Gaia's allocator hooks apply from `mem/` upward (base-config headers below `mem/` cannot include `mem/`).
- Preserve intentional performance and outlining idioms (such as cold-path lambdas in macros) unless a change is explicitly justified and verified.
- Review every diff in full—including documentation, configuration, and small edits—against surrounding structure, invariants, and requirements before reporting done or committing; never rush or treat any change as too small to verify.

## Container policy

- Do not use C++ standard library containers (e.g. `std::vector`, `std::unordered_map`, `std::array`) or `std::function`.
- Use Gaia-ECS-specific containers or custom data structures aligned with existing patterns and performance constraints.

## Determinism

- Systems must produce deterministic results given the same inputs unless explicitly documented otherwise.
- Do not introduce hidden nondeterminism such as unordered iteration, race conditions, or time-dependent logic.

## Memory

- Avoid dynamic allocations in hot paths.
- Prefer preallocation, pooling, or arena-style allocation patterns used in Gaia-ECS.
- Any new allocation pattern must be justified and measured.

## Structural changes

- Minimize structural changes during iteration such as entity/component add/remove.
- If unavoidable, document the cost and ensure iteration safety is preserved.

## Threading

- No parallel writes to the same component.
- Read-only access may run in parallel.
- Do not introduce synchronization or contention without measurement.

## Build and runtime performance

- Compilation times should improve or remain unchanged. Code simplification alone does not justify a reproducible compile-time regression. Do not introduce template-heavy, macro-heavy, or abstraction-heavy code without strong justification.
- Runtime performance should improve or remain unchanged. Code simplification alone does not justify a reproducible runtime regression. Prefer predictable, low-overhead code in hot paths.
- When iterating a `[from, to)` subrange of a contiguous view or span, slice the view once (`view.subspan(from, cnt)` or `data + from`) and iterate `0..cnt` with `GAIA_FOR` or a range-`for` over the subspan instead of a `from..to` loop or narrow induction variables.
- Changes must consider both compile-time cost and runtime cost, not just one of them.

## Testing requirements

- Build all targets and run the full unfiltered `ctest --output-on-failure` suite in both unoptimized (`build/Debug`) and optimized (`build/RelWithDebInfo` or `build/Release`) builds unless explicitly stated otherwise.
- Never filter out tests with `ctest -E` or claim verification is complete when targets (examples, feature-flag variants, or single-header tests) were skipped.
- New behavior should be covered by tests where practical.
- Bug fixes should include regression tests when feasible.

## Performance requirements

- Performance tests must be run in optimized builds.
- Do not use debug or otherwise unoptimized results as performance evidence.
- Any claimed performance improvement must include an A/B comparison against a relevant baseline.

## A/B comparison requirements

- State what changed.
- State how it was measured.
- State the test configuration.
- Provide before/after results.

## Benchmarking

- Benchmarks must isolate the change being measured.
- Do not combine multiple changes in one comparison.
- Include warm-up and stabilization runs.

## API discipline

- Do not introduce abstractions that hide cost.
- Public APIs must make performance characteristics explicit.
- Exported public headers, types, containers, and utilities with zero internal callers are user-facing API, not dead code. Never remove or deprecate public symbols without explicit approval, even if they lack internal callers or unit tests.

## Comments and documentation

- Code comments must use Doxygen format.
- Verify Doxygen documentation builds cleanly with zero warnings (`cmake --build build-docs --target docs`) whenever headers or documentation change.
- Public APIs, important internals, and non-obvious behavior must be documented clearly.
- The README must be updated whenever changes affect usage, behavior, architecture, build steps, performance characteristics, or developer workflow.
- Building with `GAIA_GENERATE_SINGLE_HEADER` is not necessary for normal work in this repository.
- Always regenerate `single_include/gaia.h` with `./make_single_header.sh` before commit and include it in the same commit.

## Agent skills

- The public Gaia-ECS usage skill lives in `.agents/skills/gaia-ecs/SKILL.md`. Use it when writing or reviewing Gaia-ECS usage code.
- Keep `.agents/skills/gaia-ecs/` self-contained and Gaia-ECS-native: never include local machine paths, unrelated projects, or comparisons with other ECS libraries.
- **Mandatory bookkeeping:** Whenever a change alters public APIs, component storage/layout semantics, query/system/observer behavior, multithreading rules, build options, or pitfalls, update `.agents/skills/gaia-ecs/SKILL.md`, `README.md`, Doxygen comments, and `single_include/gaia.h` in the same change. Leaving stale APIs or retired patterns in the skill is an unfinished task.

## Commit messages

- One issue per commit. Never bundle unrelated fixes or refactors into a single commit.
- Every commit in a multi-commit sequence must build on its own (no broken intermediate commits).
- Describe the root cause, behavioral change, and rationale only.
- Omit the commit body when the subject line already covers it; when a body adds non-obvious context, write plain descriptive prose and never restate the subject in imperative form.
- Do not pad code commits with routine checklist items such as unit tests, README updates, or `single_include/gaia.h` regeneration.
- Standalone documentation or test commits should still describe what was documented or tested.

## Debug vs Release

- Debug-only checks must not affect optimized builds.
- Assertions should catch misuse without impacting release performance.

## Reporting expectations

- Separate correctness claims from performance claims.
- If results are noisy or incomplete, state that clearly.
- Prefer reproducible benchmark setups over anecdotal observations.
