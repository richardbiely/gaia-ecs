if(NOT GAIA_BUILD_SRC)
  return()
endif()

# Library configuration
if(GAIA_DEVMODE)
  add_definitions(-DGAIA_DEVMODE=1)
else()
  add_definitions(-DGAIA_DEVMODE=0)
endif()

if(GAIA_ECS_CHUNK_ALLOCATOR)
  add_definitions(-DGAIA_ECS_CHUNK_ALLOCATOR=1)
else()
  add_definitions(-DGAIA_ECS_CHUNK_ALLOCATOR=0)
endif()

if(GAIA_FORCE_DEBUG)
  add_definitions(-DGAIA_FORCE_DEBUG=1)
else()
  add_definitions(-DGAIA_FORCE_DEBUG=0)
endif()

if(GAIA_DISABLE_ASSERTS)
  add_definitions(-DGAIA_DISABLE_ASSERTS=1)
else()
  add_definitions(-DGAIA_DISABLE_ASSERTS=0)
endif()

if(NOT GAIA_USE_SANITIZER STREQUAL "")
  add_definitions(-DGAIA_USE_SANITIZER=1)
else()
  add_definitions(-DGAIA_USE_SANITIZER=0)
endif()

# Compiler settings
include(CheckCXXCompilerFlag)

set(CMAKE_CXX_STANDARD 17 CACHE STRING "")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_REQUIRED_QUIET TRUE)

message(STATUS "Compiling for C++${CMAKE_CXX_STANDARD}")

function(enable_cxx_compiler_flag_if_supported flag)
  string(FIND "${CMAKE_CXX_FLAGS}" "${flag}" flag_already_set)

  if(flag_already_set EQUAL -1)
    check_cxx_compiler_flag("${flag}" flag_supported)

    if(flag_supported)
      set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${flag}" PARENT_SCOPE)
    endif()

    unset(flag_supported CACHE)
  endif()
endfunction()

if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.29")
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND UNIX AND NOT APPLE)
    # Use mold as the default linker for clang if possible
    find_program(MOLD_LINKER mold)

    if(MOLD_LINKER)
      message(STATUS "Linker: ${MOLD_LINKER} MOLD")
      set(CMAKE_LINKER_TYPE "MOLD")
    endif()
  endif()
else()
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND UNIX AND NOT APPLE)
    # Use mold as the default linker for clang if possible
    find_program(MOLD_LINKER mold)

    if(MOLD_LINKER)
      message(STATUS "Linker: ${MOLD_LINKER} MOLD")
      add_link_options("-fuse-ld=${MOLD_LINKER}")
    else()
      # # LLD uses all system threads by default. Older vesions than 11 can't tweak this,
      # # later versions can do --threads=${HOST_PROC_COUNT}.
      # #
      # # include(ProcessorCount)
      # # ProcessorCount(HOST_PROC_COUNT)
      # # LLD>=11
      # # add_link_options("-fuse-ld=lld-${CLANG_VERSION_MAJOR};LINKER:--threads=${HOST_PROC_COUNT}")
      # # LLD<11
      # # add_link_options("-fuse-ld=lld;LINKER:--threads") (default state)
      # #
      # # Anyways, we want to use the default settings.
      # string(REPLACE "." ";" VERSION_LIST ${CMAKE_CXX_COMPILER_VERSION})
      # list(GET VERSION_LIST 0 CLANG_VERSION_MAJOR) # extract major compiler version

      # # Search for a given version of clang. E.g. lld-13 when clang 13 is used.
      # # Search for the default version of clang, too.
      # find_program(LLD_PROGRAM_MATCH_VER lld-${CLANG_VERSION_MAJOR})
      # find_program(LLD_PROGRAM lld)

      # if(LLD_PROGRAM_MATCH_VER) # lld matching compiler version
      # message(STATUS "Linker: ${LLD_PROGRAM_MATCH_VER} LLD")
      # add_link_options("-fuse-ld=lld-${CLANG_VERSION_MAJOR}")
      # elseif(LLD_PROGRAM) # default lld
      # message(STATUS "Linker: ${LLD_PROGRAM} LLD")
      # add_link_options("-fuse-ld=lld")
      # endif(LLD_PROGRAM_MATCH_VER)
    endif()

  elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU")
    # Use gold as the default linker for GNU if possible
    find_program(GNU_GOLD_PROGRAM gold)

    if(GNU_GOLD_PROGRAM)
      # Find the number of cores we can use
      include(ProcessorCount)
      ProcessorCount(HOST_PROC_COUNT)

      if(NOT HOST_PROC_COUNT EQUAL 0)
        message(STATUS "Linker: ${GNU_GOLD_PROGRAM}, GOLD")
        add_link_options("-fuse-ld=gold")
      else()
        message(STATUS "Linker: ${GNU_GOLD_PROGRAM}, GOLD (threads: ${HOST_PROC_COUNT})")
        add_link_options("-fuse-ld=gold;LINKER:--threads,--thread-count=${HOST_PROC_COUNT}")
      endif()
    endif(GNU_GOLD_PROGRAM)
  endif()
endif()

if(MSVC)
  # parallel build
  enable_cxx_compiler_flag_if_supported("/MP")

  # strictness rules
  enable_cxx_compiler_flag_if_supported("/W4")
  enable_cxx_compiler_flag_if_supported("/WX")

  # optimization flags
  if(NOT IsARM)
    enable_cxx_compiler_flag_if_supported("/arch:AVX2")
  endif()

  enable_cxx_compiler_flag_if_supported("/permissive-")

  # Link MSVC projects against static runtime library to avoid issues
  # with running the programs on some platforms (e.g. virtual machines).
  foreach(flag_var
    CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
    CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_MINSIZEREL
    CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELEASE
    CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_MINSIZEREL)
    string(REPLACE "/MD" "/MT" ${flag_var} "${${flag_var}}")
    string(REPLACE "/MDd" "/MTd" ${flag_var} "${${flag_var}}")
  endforeach()
else()
  # MacOS
  if(GAIA_MACOS_BUILD_HACK AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    # Workaround for the new linker starting with XCode 15
    # https://developer.apple.com/documentation/xcode-release-notes/xcode-15-release-notes#Linking
    # We need to use -Wl,-ld_classic for the linker for the backwards compatibility when buiding
    # outside of XCode because they messed things up.
    if(NOT CMAKE_GENERATOR MATCHES "Xcode")
      # Make sure xcodebuild is installed. Otherwise we won't be able to tell is the workaround
      # needs to be applied
      find_program(XCODEBUILD_EXECUTABLE xcodebuild)

      if(XCODEBUILD_EXECUTABLE)
        execute_process(COMMAND xcodebuild -version OUTPUT_VARIABLE XCODE_VERSION_STRING OUTPUT_STRIP_TRAILING_WHITESPACE)
        string(REGEX MATCH "([0-9]+)\\.[0-9]+" XCODE_MAJOR_VERSION ${XCODE_VERSION_STRING})

        if(XCODE_MAJOR_VERSION GREATER_EQUAL "15")
          add_link_options("-Wl,-ld_classic")
        endif()
      endif()
    endif()
  endif()

  # strictness rules
  # Tracy profiler is not written with strictness and warnings-as-errors in mind
  # so rather than reading spam in the build output we disable any strictness
  # rules and deprecation warnings when profiling.
  if(NOT GAIA_PROFILER_CPU AND NOT GAIA_PROFILER_MEM)
    enable_cxx_compiler_flag_if_supported("-Wall")
    enable_cxx_compiler_flag_if_supported("-Wextra")
    enable_cxx_compiler_flag_if_supported("-Wextra-semi")
    enable_cxx_compiler_flag_if_supported("-Wextra-tokens")
    enable_cxx_compiler_flag_if_supported("-pedantic")
    enable_cxx_compiler_flag_if_supported("-pedantic-errors")
    # Cannot be used yet. Template containers and cache-line structs pad by design.
    # enable_cxx_compiler_flag_if_supported("-Wpadded")
    # enable_cxx_compiler_flag_if_supported("-Wpadded-bitfield")
    enable_cxx_compiler_flag_if_supported("-Werror")
    # GCC -Wshadow flags uncaptured lambda locals and constructor
    # parameters that share a method or member name. Clang does not.
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      enable_cxx_compiler_flag_if_supported("-Wshadow")
    endif()
    enable_cxx_compiler_flag_if_supported("-Wcast-align")
    enable_cxx_compiler_flag_if_supported("-Wunused")
    # GCC -Wconversion fires on every store into a packed bit-field.
    # Clang does not. Keep it off GCC until those stores are rewritten.
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      enable_cxx_compiler_flag_if_supported("-Wconversion")
    endif()
    enable_cxx_compiler_flag_if_supported("-Wsign-conversion")
    # GCC -Wnull-dereference runs after inlining and flags every reference returned
    # from a lookup whose non-null contract is only checked by GAIA_ASSERT, which
    # optimized builds compile out. Clang checks this in the front end and stays clean.
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      enable_cxx_compiler_flag_if_supported("-Wnull-dereference")
    endif()
    enable_cxx_compiler_flag_if_supported("-Wdouble-promotion")
    enable_cxx_compiler_flag_if_supported("-Wformat=2")
    enable_cxx_compiler_flag_if_supported("-Wimplicit-fallthrough")
    enable_cxx_compiler_flag_if_supported("-Wduplicated-cond")
    enable_cxx_compiler_flag_if_supported("-Wduplicated-branches")
    enable_cxx_compiler_flag_if_supported("-Wlogical-op")
    # Cannot be used yet. EntityId and similar aliases are uint32_t.
    # GCC treats explicit casts to those aliases as useless.
    # enable_cxx_compiler_flag_if_supported("-Wuseless-cast")
    enable_cxx_compiler_flag_if_supported("-Wunused-parameter")
    enable_cxx_compiler_flag_if_supported("-Wunused-local-typedef")
  else()
    enable_cxx_compiler_flag_if_supported("-Wno-deprecated-declarations")
  endif()

  # optimization flags
  enable_cxx_compiler_flag_if_supported("-ftree-vectorize")
  enable_cxx_compiler_flag_if_supported("-march=native")
endif()

# Turn off RTTI and exception handling
# Ideally we would want something like following:
# set(CMAKE_CXX_EXCEPTIONS OFF)
# set(CMAKE_CXX_RTTI OFF)
# https://gitlab.kitware.com/cmake/cmake/-/merge_requests/4634
# However, it does not look like it is ever going to happen so let us do things manually.
if(MSVC)
  # Turn off RTTI
  string(REGEX REPLACE "/GR" "/GR-" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")

  # Turn off exceptions (including in STL)
  string(REGEX REPLACE "/EHsc" "/EHs-c-" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  add_definitions(-D_HAS_EXCEPTIONS=0)
else()
  # Turn off RTTI
  enable_cxx_compiler_flag_if_supported("-fno-rtti")

  # Turn off exceptions (including in STL)
  enable_cxx_compiler_flag_if_supported("-fno-exceptions")
endif()

if(NOT EMSCRIPTEN)
  set(IS_FETCH_AVAILABLE OFF)

  if(GAIA_BUILD_BENCHMARK OR GAIA_BUILD_UNITTEST OR GAIA_PROFILER_CPU OR GAIA_PROFILER_MEM OR GAIA_PROFILER_BUILD OR GAIA_GENERATE_SINGLE_HEADER)
    find_package(Git REQUIRED)
    Include(FetchContent OPTIONAL RESULT_VARIABLE FetchContent_FOUND)

    if(NOT FetchContent_FOUND)
      message(SEND_ERROR "FetchContent might be necessary but it is not available")
    else()
      set(IS_FETCH_AVAILABLE ON)
    endif()
  endif()

  if(GAIA_PROFILER_CPU OR GAIA_PROFILER_MEM OR GAIA_PROFILER_BUILD)
    if(IS_FETCH_AVAILABLE)
      find_package(tracy CONFIG QUIET 0.14.1)
      FetchContent_Declare(
        tracy
        GIT_REPOSITORY https://github.com/wolfpld/tracy.git
        GIT_TAG v0.14.1
        GIT_SHALLOW TRUE
      )

      if(NOT tracy_FOUND)
        set(TRACY_ENABLE ON CACHE BOOL "TRACY_ENABLE override")
        set(TRACY_ON_DEMAND ON CACHE BOOL "TRACY_ON_DEMAND override")

        FetchContent_MakeAvailable(tracy)
      elseif(GAIA_PROFILER_BUILD)
        FetchContent_GetProperties(tracy)

        if(NOT tracy_POPULATED)
          FetchContent_Populate(tracy)
        endif()
      endif()
    else()
      find_package(tracy CONFIG REQUIRED 0.14.0)

      if(GAIA_PROFILER_BUILD)
        message(FATAL_ERROR "GAIA_PROFILER_BUILD requires FetchContent so the Tracy profiler source can be built")
      endif()
    endif()

    if(GAIA_PROFILER_CPU)
      add_compile_definitions(GAIA_PROFILER_CPU=1)
    endif()

    if(GAIA_PROFILER_MEM)
      add_compile_definitions(GAIA_PROFILER_MEM=1)
    endif()

    if(GAIA_PROFILER_CPU OR GAIA_PROFILER_MEM)
      link_libraries(TracyClient)
    endif()

    if(GAIA_PROFILER_BUILD)
      set(GAIA_TRACY_PROFILER_SOURCE_DIR
        "${PROJECT_SOURCE_DIR}/build/tools/tracy-source"
        CACHE PATH "Shared Tracy profiler GUI source directory")
      set(GAIA_TRACY_PROFILER_DEFAULT_BUILD_DIR
        "${PROJECT_SOURCE_DIR}/build/tools/tracy-profiler-build")
      set(GAIA_TRACY_PROFILER_OLD_PLATFORM_BUILD_DIR
        "${PROJECT_SOURCE_DIR}/build/tools/tracy-profiler-build/${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")

      if(DEFINED GAIA_TRACY_PROFILER_BUILD_DIR
        AND GAIA_TRACY_PROFILER_BUILD_DIR STREQUAL GAIA_TRACY_PROFILER_OLD_PLATFORM_BUILD_DIR)
        unset(GAIA_TRACY_PROFILER_BUILD_DIR CACHE)
      endif()

      set(GAIA_TRACY_PROFILER_OUTPUT_DIR
        "${PROJECT_SOURCE_DIR}/build/tools/tracy-profiler"
        CACHE PATH "Stable Tracy profiler GUI output directory")
      set(GAIA_TRACY_PROFILER_BUILD_DIR "${GAIA_TRACY_PROFILER_DEFAULT_BUILD_DIR}"
        CACHE PATH "Shared Tracy profiler GUI build directory")
      set(GAIA_TRACY_PROFILER_STAMP
        "${GAIA_TRACY_PROFILER_BUILD_DIR}/.gaia_tracy_profiler.stamp")

      execute_process(
        COMMAND git -C "${tracy_SOURCE_DIR}" rev-parse HEAD
        OUTPUT_VARIABLE GAIA_TRACY_UPSTREAM_REF
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)

      if(GAIA_TRACY_UPSTREAM_REF STREQUAL "")
        set(GAIA_TRACY_UPSTREAM_REF "unknown")
      endif()

      set(GAIA_TRACY_UPSTREAM_REF_FILE "${PROJECT_SOURCE_DIR}/build/tools/tracy-upstream-ref.txt")
      file(MAKE_DIRECTORY "${PROJECT_SOURCE_DIR}/build/tools")
      set(gaia_write_tracy_ref ON)

      if(EXISTS "${GAIA_TRACY_UPSTREAM_REF_FILE}")
        file(READ "${GAIA_TRACY_UPSTREAM_REF_FILE}" gaia_existing_tracy_ref)
        string(STRIP "${gaia_existing_tracy_ref}" gaia_existing_tracy_ref)

        if(gaia_existing_tracy_ref STREQUAL GAIA_TRACY_UPSTREAM_REF)
          set(gaia_write_tracy_ref OFF)
        endif()
      endif()

      if(gaia_write_tracy_ref)
        file(WRITE "${GAIA_TRACY_UPSTREAM_REF_FILE}" "${GAIA_TRACY_UPSTREAM_REF}\n")
        file(REMOVE "${GAIA_TRACY_PROFILER_STAMP}")
      endif()

      add_custom_command(
        OUTPUT "${GAIA_TRACY_PROFILER_STAMP}"
        COMMAND ${CMAKE_COMMAND}
        -DTRACY_UPSTREAM_SOURCE_DIR:PATH=${tracy_SOURCE_DIR}
        -DTRACY_SHARED_SOURCE_DIR:PATH=${GAIA_TRACY_PROFILER_SOURCE_DIR}
        -DTRACY_PROFILER_BUILD_DIR:PATH=${GAIA_TRACY_PROFILER_BUILD_DIR}
        -DTRACY_PROFILER_OUTPUT_DIR:PATH=${GAIA_TRACY_PROFILER_OUTPUT_DIR}
        -DTRACY_EXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}
        -DTRACY_PROFILER_STAMP:PATH=${GAIA_TRACY_PROFILER_STAMP}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/SharedTracyProfiler.cmake"
        DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/SharedTracyProfiler.cmake"
        BYPRODUCTS
        "${GAIA_TRACY_PROFILER_OUTPUT_DIR}/tracy-profiler${CMAKE_EXECUTABLE_SUFFIX}"
        "${GAIA_TRACY_PROFILER_OUTPUT_DIR}/tracy-profiler.path"
        COMMENT "Building shared Tracy profiler GUI"
        VERBATIM
        USES_TERMINAL)
      add_custom_target(gaia_tracy_profiler ALL DEPENDS "${GAIA_TRACY_PROFILER_STAMP}")
      add_custom_target(build_tracy_profiler_gui DEPENDS "${GAIA_TRACY_PROFILER_STAMP}")
    endif()
  endif()

  # Benchmark
  if(GAIA_BUILD_BENCHMARK)
    if(IS_FETCH_AVAILABLE)
      find_package(picobench CONFIG QUIET 2.10.0)

      if(NOT picobench_FOUND)
        FetchContent_Declare(
          picobench
          GIT_REPOSITORY https://github.com/iboB/picobench.git
          GIT_TAG v2.10.0
        )

        FetchContent_MakeAvailable(picobench)
      endif()
    endif()

    add_subdirectory(perf)
  endif()

  # Unit test
  if(GAIA_BUILD_UNITTEST)
    if(IS_FETCH_AVAILABLE)
      if(NOT doctest_FOUND)
        FetchContent_Declare(
          doctest
          GIT_REPOSITORY "https://github.com/doctest/doctest.git"
          GIT_TAG v2.5.3
        )

        FetchContent_MakeAvailable(doctest)
      endif()
    else()
      find_package(doctest CONFIG REQUIRED v2.5.3)
    endif()

    add_subdirectory(test)
  endif()
endif()

# Examples
if(GAIA_BUILD_EXAMPLES)
  if(EMSCRIPTEN)
    add_subdirectory(examples/example_wasm)
  else()
    add_subdirectory(examples/example_dll)
    add_subdirectory(examples/example_app)
    add_subdirectory(examples/example1)
    add_subdirectory(examples/example2)
    add_subdirectory(examples/example3)
    add_subdirectory(examples/example_query_jobs)
    add_subdirectory(examples/example_roguelike)
  endif()
endif()
