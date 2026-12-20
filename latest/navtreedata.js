/*
 @licstart  The following is the entire license notice for the JavaScript code in this file.

 The MIT License (MIT)

 Copyright (C) 1997-2020 by Dimitri van Heesch

 Permission is hereby granted, free of charge, to any person obtaining a copy of this software
 and associated documentation files (the "Software"), to deal in the Software without restriction,
 including without limitation the rights to use, copy, modify, merge, publish, distribute,
 sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:

 The above copyright notice and this permission notice shall be included in all copies or
 substantial portions of the Software.

 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
 BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
 DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

 @licend  The above is the entire license notice for the JavaScript code in this file
*/
var NAVTREE =
[
  [ "Gaia-ECS", "index.html", [
    [ "Table of Contents", "index.html#table-of-contents", null ],
    [ "Introduction", "index.html#introduction", [
      [ "ECS", "index.html#ecs", null ],
      [ "Implementation", "index.html#implementation", null ],
      [ "Project structure", "index.html#project-structure", null ]
    ] ],
    [ "Usage", "index.html#usage", [
      [ "Minimum requirements", "index.html#minimum-requirements", null ],
      [ "Basic operations", "index.html#basic-operations", [
        [ "Create or delete entity", "index.html#create-or-delete-entity", null ],
        [ "Name entity", "index.html#name-entity", null ],
        [ "Names and lookup", "index.html#names-and-lookup", null ],
        [ "Component scope", "index.html#component-scope", null ],
        [ "Storage modes and non-fragmenting membership", "index.html#storage-modes-and-non-fragmenting-membership", [
          [ "Selecting a storage mode", "index.html#selecting-a-storage-mode", null ],
          [ "Non-fragmenting membership", "index.html#non-fragmenting-membership", null ]
        ] ],
        [ "Component presence", "index.html#component-presence", null ],
        [ "Add or remove component", "index.html#add-or-remove-component", null ],
        [ "Component hooks", "index.html#component-hooks", null ],
        [ "Observers", "index.html#observers", [
          [ "Observers for relation pairs", "index.html#observers-for-relation-pairs", null ]
        ] ],
        [ "Bulk editing", "index.html#bulk-editing", null ],
        [ "Set or get component value", "index.html#set-or-get-component-value", null ],
        [ "Singleton components", "index.html#singleton-components", null ],
        [ "Copy entity", "index.html#copy-entity", null ],
        [ "Entity cleanup", "index.html#entity-cleanup", null ],
        [ "Batched creation", "index.html#batched-creation", null ],
        [ "Entity lifespan", "index.html#entity-lifespan", [
          [ "SafeEntity", "index.html#safeentity", null ],
          [ "WeakEntity", "index.html#weakentity", null ]
        ] ],
        [ "Archetype lifespan", "index.html#archetype-lifespan", null ]
      ] ],
      [ "Data processing", "index.html#data-processing", [
        [ "Query", "index.html#query", null ],
        [ "Simple query", "index.html#simple-query", null ],
        [ "Query traversal", "index.html#query-traversal", null ],
        [ "Traversal order", "index.html#traversal-order", null ],
        [ "Query variables", "index.html#query-variables", null ],
        [ "Multi-variable queries", "index.html#multi-variable-queries", null ],
        [ "Query low-level API", "index.html#query-low-level-api", null ],
        [ "Query string", "index.html#query-string", null ],
        [ "Uncached query", "index.html#uncached-query", null ],
        [ "Query remarks", "index.html#query-remarks", [
          [ "Query cache behavior", "index.html#query-cache-behavior", null ]
        ] ],
        [ "Iteration", "index.html#iteration", null ],
        [ "Iterate ids", "index.html#iterate-ids", null ],
        [ "Constraints", "index.html#constraints", null ],
        [ "Change detection", "index.html#change-detection", null ],
        [ "Grouping", "index.html#grouping", null ],
        [ "Sorting", "index.html#sorting", null ],
        [ "Parallel execution", "index.html#parallel-execution", null ],
        [ "Running several queries", "index.html#running-several-queries", null ]
      ] ],
      [ "Relationships", "index.html#relationships", [
        [ "Relationship basics", "index.html#relationship-basics", null ],
        [ "Targets", "index.html#targets", null ],
        [ "Relations", "index.html#relations", null ],
        [ "Entity dependencies", "index.html#entity-dependencies", null ],
        [ "Combination constraints", "index.html#combination-constraints", null ],
        [ "Exclusivity", "index.html#exclusivity", null ],
        [ "Entity inheritance", "index.html#entity-inheritance", null ],
        [ "Component inheritance", "index.html#component-inheritance", null ],
        [ "Prefabs", "index.html#prefabs", null ],
        [ "Cleanup rules", "index.html#cleanup-rules", null ],
        [ "Hierarchies", "index.html#hierarchies", null ]
      ] ],
      [ "Shared data", "index.html#shared-data", null ],
      [ "Delayed execution", "index.html#delayed-execution", [
        [ "Command Merging rules", "index.html#command-merging-rules", [
          [ "Entity Merging", "index.html#entity-merging", null ],
          [ "Component Merging", "index.html#component-merging", null ]
        ] ]
      ] ],
      [ "Systems", "index.html#systems", [
        [ "System basics", "index.html#system-basics", null ],
        [ "System dependencies", "index.html#system-dependencies", null ],
        [ "System jobs", "index.html#system-jobs", null ],
        [ "System callbacks and command buffers", "index.html#system-callbacks-and-command-buffers", null ]
      ] ],
      [ "Data layouts", "index.html#data-layouts", null ],
      [ "Serialization", "index.html#serialization", [
        [ "Compile-time serialization", "index.html#compile-time-serialization", null ],
        [ "Runtime serialization", "index.html#runtime-serialization", null ],
        [ "World serialization", "index.html#world-serialization", null ]
      ] ],
      [ "Runtime components", "index.html#runtime-components", [
        [ "Registration", "index.html#registration", null ],
        [ "Field metadata", "index.html#field-metadata", [
          [ "Optional tool metadata", "index.html#optional-tool-metadata", null ]
        ] ],
        [ "Typed runtime schemas", "index.html#typed-runtime-schemas", null ],
        [ "Schema manifests and validated edits", "index.html#schema-manifests-and-validated-edits", null ],
        [ "Nested structs and fixed arrays", "index.html#nested-structs-and-fixed-arrays", null ],
        [ "Opaque adapters", "index.html#opaque-adapters", null ],
        [ "Dynamic vectors", "index.html#dynamic-vectors", null ],
        [ "Enum and bitmask metadata", "index.html#enum-and-bitmask-metadata", null ],
        [ "Raw access and cursors", "index.html#raw-access-and-cursors", null ],
        [ "Data on runtime relationships", "index.html#data-on-runtime-relationships", null ],
        [ "Querying runtime components", "index.html#querying-runtime-components", null ]
      ] ],
      [ "Containers", "index.html#containers", null ],
      [ "Multithreading", "index.html#multithreading", [
        [ "Worlds, threads, and allocation arenas", "index.html#worlds-threads-and-allocation-arenas", null ],
        [ "Jobs", "index.html#jobs", null ],
        [ "Job dependencies", "index.html#job-dependencies", null ],
        [ "Priorities", "index.html#priorities", null ],
        [ "Job behavior", "index.html#job-behavior", null ],
        [ "Background jobs", "index.html#background-jobs", null ],
        [ "Threads", "index.html#threads", null ],
        [ "Running queries on your own threads", "index.html#running-queries-on-your-own-threads", [
          [ "Locked vs. frozen Worlds (concurrent reads and queries)", "index.html#locked-vs-frozen-worlds-concurrent-reads-and-queries", null ],
          [ "Driving a compiled <span class=\"tt\">ExecGraph</span> from your own scheduler", "index.html#driving-a-compiled-execgraph-from-your-own-scheduler", null ]
        ] ],
        [ "Scheduler adapters", "index.html#scheduler-adapters", null ],
        [ "Migrating query jobs from 1.0.0", "index.html#migrating-query-jobs-from-100", null ],
        [ "Query batch details", "index.html#query-batch-details", [
          [ "Payload-only dependencies", "index.html#payload-only-dependencies", null ]
        ] ],
        [ "Manual query jobs", "index.html#manual-query-jobs", null ]
      ] ],
      [ "Customization", "index.html#customization", [
        [ "Logging", "index.html#logging", null ]
      ] ]
    ] ],
    [ "Requirements", "index.html#requirements", [
      [ "Compiler", "index.html#compiler", null ],
      [ "Dependencies", "index.html#dependencies", null ]
    ] ],
    [ "Installation", "index.html#installation", [
      [ "CMake", "index.html#cmake", [
        [ "Project settings", "index.html#project-settings", null ],
        [ "Asserts", "index.html#asserts", null ],
        [ "Debug builds", "index.html#debug-builds", null ],
        [ "Sanitizers", "index.html#sanitizers", null ],
        [ "Single-header", "index.html#single-header", null ]
      ] ],
      [ "Conan", "index.html#conan", null ]
    ] ],
    [ "Repository structure", "index.html#repository-structure", [
      [ "Examples", "index.html#examples", null ],
      [ "Benchmarks", "index.html#benchmarks", null ],
      [ "Profiling", "index.html#profiling", null ],
      [ "Testing", "index.html#testing", null ],
      [ "Documentation", "index.html#documentation", null ]
    ] ],
    [ "Future", "index.html#future", null ],
    [ "Contributions", "index.html#contributions", null ],
    [ "License", "index.html#license", null ],
    [ "Namespaces", "namespaces.html", [
      [ "Namespace List", "namespaces.html", "namespaces_dup" ],
      [ "Namespace Members", "namespacemembers.html", [
        [ "All", "namespacemembers.html", "namespacemembers_dup" ],
        [ "Functions", "namespacemembers_func.html", "namespacemembers_func" ],
        [ "Variables", "namespacemembers_vars.html", null ],
        [ "Typedefs", "namespacemembers_type.html", null ],
        [ "Enumerations", "namespacemembers_enum.html", null ],
        [ "Enumerator", "namespacemembers_eval.html", null ]
      ] ]
    ] ],
    [ "Classes", "annotated.html", [
      [ "Class List", "annotated.html", "annotated_dup" ],
      [ "Class Index", "classes.html", null ],
      [ "Class Hierarchy", "hierarchy.html", "hierarchy" ],
      [ "Class Members", "functions.html", [
        [ "All", "functions.html", "functions_dup" ],
        [ "Functions", "functions_func.html", "functions_func" ],
        [ "Variables", "functions_vars.html", "functions_vars" ],
        [ "Typedefs", "functions_type.html", "functions_type" ],
        [ "Enumerations", "functions_enum.html", null ],
        [ "Enumerator", "functions_eval.html", null ],
        [ "Related Symbols", "functions_rela.html", null ]
      ] ]
    ] ],
    [ "Files", "files.html", [
      [ "File List", "files.html", "files_dup" ]
    ] ]
  ] ]
];

var NAVTREEINDEX =
[
"algorithm_8h_source.html",
"classgaia_1_1cnt_1_1darr__ext.html#a0aad625ff8fb437840b8edf2ffa69c7b",
"classgaia_1_1cnt_1_1darr__ext__soa.html#ae9e98bfb1719a4ee337431cdf2b9e333",
"classgaia_1_1cnt_1_1page__storage.html#a2b63f9baf400f1defe360cf11d063f51",
"classgaia_1_1cnt_1_1sarr__ext.html#a44617be4508cc8e02866ce7c4b9687b6",
"classgaia_1_1cnt_1_1sarr__soa.html#a594198f10bfa10e67b67a67db82f4c09",
"classgaia_1_1cnt_1_1sringbuffer.html#a2a6e63403f03dc0147b8597be92d5670",
"classgaia_1_1ecs_1_1Archetype.html#a40497a8000865c0ece51e9eb93e689f9",
"classgaia_1_1ecs_1_1Chunk.html#a85b66c1659ab5a2a8a8d25d33935b994",
"classgaia_1_1ecs_1_1ExecGraph_1_1PreparedPhase.html#a5d5ca1774975e83a8daf0e45fda3751d",
"classgaia_1_1ecs_1_1QueryInfo.html#ad1e749a3315789b7507674b8f6416be9",
"classgaia_1_1ecs_1_1World.html#a1fced15c918fb482960ce9f3551107bc",
"classgaia_1_1ecs_1_1World.html#a84c7151f8af5c1a6475e8f73bd09a539",
"classgaia_1_1ecs_1_1World.html#aef67861c095799464689a3b78502343f",
"classgaia_1_1ecs_1_1detail_1_1QueryImpl.html#a46bffe3f9d36d07e9fb82ee51671722c",
"classgaia_1_1ecs_1_1pair.html#a5bceb7a70fe2e62b7bb97b18892b8202",
"classgaia_1_1util_1_1MoveFunc_3_01R_07Args_8_8_8_08_4.html",
"functions_vars_p.html",
"namespacegaia_1_1core.html#a5cca46165fa888f2b19201daff21fd10",
"namespacegaia_1_1ecs.html#aa9c9cdd5cb4e32248105d33c8512a976a671dec8fc4e3dc847c1b0d7b67b4e6e1",
"namespacegaia_1_1ser.html#ad9a349ae048bd13594a316b91f0fe4cfa396f387f2e22fb295b941df41a05f0dc",
"structgaia_1_1cnt_1_1const__sparse__iterator.html#a94fec17e67f92ba398e0218b22c0b7ef",
"structgaia_1_1cnt_1_1ilist__item.html#a8a6c711a906ff98c795161c63c3c0ff1",
"structgaia_1_1cnt_1_1sparse__iterator_3_01T_00_01PageCapacity_00_01Allocator_00_01std_1_1enable_a04ec75195309ee4c5d26ce99aa078a9.html",
"structgaia_1_1core_1_1zero__t.html",
"structgaia_1_1ecs_1_1ComponentDesc.html#aefd2ab01117b86ca094deb9ad91ae85d",
"structgaia_1_1ecs_1_1ExecGraph_1_1Failure.html#ad9d42de7e3918da2dfbd234af9b24ee4",
"structgaia_1_1ecs_1_1QueryCtx_1_1Data.html#a10032c2935f4d6fd750fdeadf9334d3c",
"structgaia_1_1ecs_1_1QueryInput.html#a005199b0fad5199a1e583dc50e5b2dae",
"structgaia_1_1ecs_1_1RuntimeTypeDesc.html#a39b8bbcbe3a0f1efdd5cfd02b3d6fc27",
"structgaia_1_1ecs_1_1detail_1_1ComponentDesc.html#ad78f1987c21ae1409e610546d25cde0d",
"structgaia_1_1ecs_1_1detail_1_1SystemScheduleScratch.html#af0a01c898e8c042ff706af403755bebd",
"structgaia_1_1mem_1_1data__view__policy__aos.html#a1186a60cde324d29821fcc8711a81adf",
"structgaia_1_1mt_1_1Futex.html#a78f4fc3a334eb188546376e35d0f6dbe",
"structgaia_1_1util_1_1str.html#a513a49a9461ed6f33e7edab9f3c7cce9"
];

var SYNCONMSG = 'click to disable panel synchronization';
var SYNCOFFMSG = 'click to enable panel synchronization';
var LISTOFALLMEMBERS = 'List of all members';