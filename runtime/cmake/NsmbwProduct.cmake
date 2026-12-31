# Experimental NSMBW recompiled product.
#
# This is NOT another entry in PublicProducts.cmake's WiiCompiled/RetroRewind pair: those are
# alternate builds of the *same* game (a shared base plus a selectable mod overlay - you build
# one or the other). NSMBW's four .rel modules are not alternatives to main.dol; the real game
# loads all four into memory alongside it at once, so this graph is "translate everything, merge
# it into one object graph, link one executable" - see docs/MASTER_PLAN.md Phase 4/5's notes on
# why WiiCompiled's product model didn't fit before this file existed.
#
# Off by default so a normal MKW configure/build is completely unaffected.
option(MKW_BUILD_NSMBW "Build the experimental NSMBW recompiled product" OFF)

if(MKW_BUILD_NSMBW)
    # Which game version this build translates (docs/futureplans.md section 3). P1 = PAL rev 1, the
    # version the tree is written against: everything as before. Any other (E1 = USA rev 1) reads
    # generated_nsmbw-<version>/ (projects/nsmbw/tools/gen_version_tables.py and the translator
    # steps in docs/BUILDING.md) and turns on the address layer (runtime/include/nsmbw_va.h).
    set(NSMBW_GAME_VERSION "P1" CACHE STRING "Game version this build translates (P1 = PAL rev 1, E1 = USA rev 1, E2 = experimental USA rev 2, J2 = experimental Japan rev 2, P2 = experimental PAL rev 2)")
    option(NSMBW_EXPERIMENTAL_J1 "Build a private Japanese revision 1 research library; no public packaging" OFF)
    set(_NSMBW_J1_MARKER "${CMAKE_CURRENT_BINARY_DIR}/NSMBW_EXPERIMENTAL_J1.txt")
    if(NSMBW_GAME_VERSION STREQUAL "J1")
        if(NOT NSMBW_EXPERIMENTAL_J1)
            message(FATAL_ERROR "J1 translation research only; private native build requires explicit NSMBW_EXPERIMENTAL_J1=ON")
        endif()
        if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32)
            message(FATAL_ERROR "J1 research build requires Linux or Windows")
        endif()
        if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/NSMBWCompiled${CMAKE_EXECUTABLE_SUFFIX}" AND NOT EXISTS "${_NSMBW_J1_MARKER}")
            message(FATAL_ERROR "Use a separate build directory for J1 research")
        endif()
    elseif(NSMBW_EXPERIMENTAL_J1 OR EXISTS "${_NSMBW_J1_MARKER}")
        message(FATAL_ERROR "J1 research build directory/option cannot be used for another revision")
    endif()
    option(NSMBW_EXPERIMENTAL_K "Build a private Korean research library; no public packaging" OFF)
    set(_NSMBW_K_MARKER "${CMAKE_CURRENT_BINARY_DIR}/NSMBW_EXPERIMENTAL_K.txt")
    if(NSMBW_GAME_VERSION STREQUAL "K")
        if(NOT NSMBW_EXPERIMENTAL_K)
            message(FATAL_ERROR "K translation research only; private native build requires explicit NSMBW_EXPERIMENTAL_K=ON")
        endif()
        if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32)
            message(FATAL_ERROR "K research build requires Linux or Windows")
        endif()
        if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/NSMBWCompiled${CMAKE_EXECUTABLE_SUFFIX}" AND NOT EXISTS "${_NSMBW_K_MARKER}")
            message(FATAL_ERROR "Use a separate build directory for K research")
        endif()
    elseif(NSMBW_EXPERIMENTAL_K OR EXISTS "${_NSMBW_K_MARKER}")
        message(FATAL_ERROR "K research build directory/option cannot be used for another revision")
    endif()
    option(NSMBW_EXPERIMENTAL_W "Build a private Taiwanese research library; no public packaging" OFF)
    set(_NSMBW_W_MARKER "${CMAKE_CURRENT_BINARY_DIR}/NSMBW_EXPERIMENTAL_W.txt")
    if(NSMBW_GAME_VERSION STREQUAL "W")
        if(NOT NSMBW_EXPERIMENTAL_W)
            message(FATAL_ERROR "W translation research only; private native build requires explicit NSMBW_EXPERIMENTAL_W=ON")
        endif()
        if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32)
            message(FATAL_ERROR "W research build requires Linux or Windows")
        endif()
        if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/NSMBWCompiled${CMAKE_EXECUTABLE_SUFFIX}" AND NOT EXISTS "${_NSMBW_W_MARKER}")
            message(FATAL_ERROR "Use a separate build directory for W research")
        endif()
    elseif(NSMBW_EXPERIMENTAL_W OR EXISTS "${_NSMBW_W_MARKER}")
        message(FATAL_ERROR "W research build directory/option cannot be used for another revision")
    endif()
    option(NSMBW_EXPERIMENTAL_E2 "Build a private E2 candidate without PAL reference validation" OFF)
    set(_NSMBW_EXPERIMENTAL_MARKER "${CMAKE_CURRENT_BINARY_DIR}/NSMBW_EXPERIMENTAL_E2.txt")
    if(NSMBW_EXPERIMENTAL_E2)
        if((NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32) OR NOT NSMBW_GAME_VERSION STREQUAL "E2")
            message(FATAL_ERROR "NSMBW_EXPERIMENTAL_E2 requires Linux or Windows and NSMBW_GAME_VERSION=E2")
        endif()
        if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/NSMBWCompiled${CMAKE_EXECUTABLE_SUFFIX}" AND
           NOT EXISTS "${_NSMBW_EXPERIMENTAL_MARKER}")
            message(FATAL_ERROR "Use a separate build directory for experimental E2")
        endif()
    elseif(EXISTS "${_NSMBW_EXPERIMENTAL_MARKER}")
        message(FATAL_ERROR "This build directory contains experimental E2 outputs. Use a separate build directory.")
    endif()
    if(NSMBW_EXPERIMENTAL_E2)
        set(NSMBW_GEN_DIR "${MKW_RUNTIME_SOURCE_DIR}/../generated_nsmbw-E2-candidate")
        if(NOT EXISTS "${NSMBW_GEN_DIR}/UNVERIFIED_CANDIDATE.txt")
            message(FATAL_ERROR "Missing E2 candidate inputs: run build_from_disc_linux.py --version E2 --experimental-e2")
        endif()
        message(WARNING "Building experimental E2 for local verification. PAL reference comparison has not run.")
    elseif(NSMBW_GAME_VERSION STREQUAL "P1")
        set(NSMBW_GEN_DIR "${MKW_RUNTIME_SOURCE_DIR}/../generated_nsmbw")
    else()
        set(NSMBW_GEN_DIR "${MKW_RUNTIME_SOURCE_DIR}/../generated_nsmbw-${NSMBW_GAME_VERSION}")
        if(NOT EXISTS "${NSMBW_GEN_DIR}/version/nsmbw_va_tokens.h")
            message(FATAL_ERROR "Missing ${NSMBW_GEN_DIR}/version: run projects/nsmbw/tools/gen_version_tables.py ${NSMBW_GAME_VERSION}")
        endif()
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "K" AND NOT EXISTS "${NSMBW_GEN_DIR}/K_TRANSLATION_RESEARCH.txt")
        message(FATAL_ERROR "K native research requires independently audited P1/P2/K generated inputs")
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "W" AND NOT EXISTS "${NSMBW_GEN_DIR}/W_TRANSLATION_RESEARCH.txt")
        message(FATAL_ERROR "W native research requires independently audited P1/P2/K/W generated inputs")
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "J1" AND NOT EXISTS "${NSMBW_GEN_DIR}/J1_TRANSLATION_RESEARCH.txt")
        message(FATAL_ERROR "J1 native research requires independently audited P1/J1 generated inputs")
    endif()
    set(_NSMBW_J2_MARKER "${CMAKE_CURRENT_BINARY_DIR}/NSMBW_EXPERIMENTAL_J2.txt")
    if(NSMBW_GAME_VERSION STREQUAL "J2")
        if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/NSMBWCompiled${CMAKE_EXECUTABLE_SUFFIX}" AND NOT EXISTS "${_NSMBW_J2_MARKER}")
            message(FATAL_ERROR "Use a separate build directory for experimental J2")
        endif()
        file(WRITE "${_NSMBW_J2_MARKER}" "Experimental J2 build. Local testing only.\n")
    elseif(EXISTS "${_NSMBW_J2_MARKER}")
        message(FATAL_ERROR "J2 test build directory cannot be reused for a different revision")
    endif()
    set(_NSMBW_P2_MARKER "${CMAKE_CURRENT_BINARY_DIR}/NSMBW_EXPERIMENTAL_P2.txt")
    if(NSMBW_GAME_VERSION STREQUAL "P2")
        if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/NSMBWCompiled${CMAKE_EXECUTABLE_SUFFIX}" AND NOT EXISTS "${_NSMBW_P2_MARKER}")
            message(FATAL_ERROR "Use a separate build directory for experimental P2")
        endif()
        file(WRITE "${_NSMBW_P2_MARKER}" "Experimental P2 build. Local testing only.\n")
    elseif(EXISTS "${_NSMBW_P2_MARKER}")
        message(FATAL_ERROR "P2 test build directory cannot be reused for a different revision")
    endif()
    set(NSMBW_SHARD_MANIFEST
        "${NSMBW_GEN_DIR}/build_shards/shards.cmake"
        CACHE FILEPATH "Translator-owned NSMBW combined shard manifest")
    if(NOT EXISTS "${NSMBW_SHARD_MANIFEST}")
        message(FATAL_ERROR
            "Missing NSMBW shard manifest: ${NSMBW_SHARD_MANIFEST}. "
            "Run 'Translator.Cli emit-nsmbw-build-shards --modules-file projects/nsmbw/modules.txt "
            "--native-source-dir projects/nsmbw/native' first.")
    endif()
    if(NSMBW_EXPERIMENTAL_E2)
        file(REAL_PATH "${NSMBW_SHARD_MANIFEST}" _NSMBW_ACTUAL_SHARD_MANIFEST)
        file(REAL_PATH "${NSMBW_GEN_DIR}/build_shards/shards.cmake" _NSMBW_CANDIDATE_SHARD_MANIFEST)
        if(NOT _NSMBW_ACTUAL_SHARD_MANIFEST STREQUAL _NSMBW_CANDIDATE_SHARD_MANIFEST)
            message(FATAL_ERROR "Experimental E2 requires the E2 candidate shard manifest")
        endif()
        file(WRITE "${_NSMBW_EXPERIMENTAL_MARKER}" "Experimental E2 build. Local testing only.\n")
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "J2")
        file(REAL_PATH "${NSMBW_SHARD_MANIFEST}" _NSMBW_J2_ACTUAL_SHARDS)
        file(REAL_PATH "${NSMBW_GEN_DIR}/build_shards/shards.cmake" _NSMBW_J2_EXPECTED_SHARDS)
        if(NOT _NSMBW_J2_ACTUAL_SHARDS STREQUAL _NSMBW_J2_EXPECTED_SHARDS)
            message(FATAL_ERROR "J2 requires its own shard manifest")
        endif()
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "P2")
        file(REAL_PATH "${NSMBW_SHARD_MANIFEST}" _NSMBW_P2_ACTUAL_SHARDS)
        file(REAL_PATH "${NSMBW_GEN_DIR}/build_shards/shards.cmake" _NSMBW_P2_EXPECTED_SHARDS)
        if(NOT _NSMBW_P2_ACTUAL_SHARDS STREQUAL _NSMBW_P2_EXPECTED_SHARDS)
            message(FATAL_ERROR "P2 requires its own shard manifest")
        endif()
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "K")
        file(REAL_PATH "${NSMBW_SHARD_MANIFEST}" _NSMBW_K_ACTUAL_SHARDS)
        file(REAL_PATH "${NSMBW_GEN_DIR}/build_shards/shards.cmake" _NSMBW_K_EXPECTED_SHARDS)
        if(NOT _NSMBW_K_ACTUAL_SHARDS STREQUAL _NSMBW_K_EXPECTED_SHARDS)
            message(FATAL_ERROR "K research requires its own shard manifest")
        endif()
        file(WRITE "${_NSMBW_K_MARKER}" "Experimental K research build. Local testing only; native hooks not certified.\n")
        message(WARNING "K research build only; structural mapping does not certify native hook semantics.")
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "W")
        file(REAL_PATH "${NSMBW_SHARD_MANIFEST}" _NSMBW_W_ACTUAL_SHARDS)
        file(REAL_PATH "${NSMBW_GEN_DIR}/build_shards/shards.cmake" _NSMBW_W_EXPECTED_SHARDS)
        if(NOT _NSMBW_W_ACTUAL_SHARDS STREQUAL _NSMBW_W_EXPECTED_SHARDS)
            message(FATAL_ERROR "W research requires its own shard manifest")
        endif()
        file(WRITE "${_NSMBW_W_MARKER}" "Experimental W research build. Local testing only; native hooks not certified.\n")
        message(WARNING "W research build only; structural mapping does not certify native hook semantics.")
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "J1")
        file(REAL_PATH "${NSMBW_SHARD_MANIFEST}" _NSMBW_J1_ACTUAL_SHARDS)
        file(REAL_PATH "${NSMBW_GEN_DIR}/build_shards/shards.cmake" _NSMBW_J1_EXPECTED_SHARDS)
        if(NOT _NSMBW_J1_ACTUAL_SHARDS STREQUAL _NSMBW_J1_EXPECTED_SHARDS)
            message(FATAL_ERROR "J1 research requires its own shard manifest")
        endif()
        file(WRITE "${_NSMBW_J1_MARKER}" "Experimental J1 research build. Local testing only; native hooks not certified.\n")
        message(WARNING "J1 research build only; structural mapping does not certify native hook semantics.")
    endif()
    include("${NSMBW_SHARD_MANIFEST}")
    message(STATUS "NSMBW translator graph: ${NSMBW_FUNCTION_COUNT} unique functions across main.dol + 4 RELs")

    if(NOT NSMBW_SHARDS)
        message(FATAL_ERROR "NSMBW shard manifest contains no shards")
    endif()

    option(NSMBW_RELEASE "First-launch disc picker for the public release" OFF)
    option(NSMBW_STRIP_RELEASE_DEBUG
        "Strip DWARF debug sections in NSMBW_RELEASE builds (cuts ~168 MiB per DLL)" ON)
    option(NSMBW_OPTIMIZE_TRANSLATED_SIZE
        "Compile translated PPC shards with -Os to cut .text resident RAM and improve i-cache locality" ON)

    add_library(nsmbw_translated OBJECT ${NSMBW_SHARDS} ${NSMBW_REGISTRATION_SOURCES})
    mkw_configure_translated_target(nsmbw_translated)
    if(NSMBW_OPTIMIZE_TRANSLATED_SIZE)
        # Overrides -O2 from mkw_configure_translated_target while keeping
        # -fno-fast-math -ffp-contract=off -fno-slp-vectorize intact.
        target_compile_options(nsmbw_translated PRIVATE -Os)
    endif()
    target_precompile_headers(nsmbw_translated PRIVATE "${MKW_RUNTIME_SOURCE_DIR}/include/mkw_pch.h")

    # Hand-written native overrides for this project (projects/nsmbw/native/, e.g. the
    # 0x00000060 unknown-boot-call stub). Ordinary C++, not translated PPC, so it gets the
    # normal object-target settings instead of the translated-code compile options.
    file(GLOB NSMBW_NATIVE_SOURCES CONFIGURE_DEPENDS
        "${MKW_RUNTIME_SOURCE_DIR}/../projects/nsmbw/native/*.cpp")
    if(NSMBW_NATIVE_SOURCES)
        add_library(nsmbw_native OBJECT ${NSMBW_NATIVE_SOURCES})
        mkw_configure_object_target(nsmbw_native)
        mkw_apply_common_compile_options(nsmbw_native)
        # Many of these files are structural copies of translated functions (nsmbw_wide_camera.cpp's
        # per-frame camera, the zone zoom, ...), whose float casts are the PPC's single-precision
        # rounding points, exactly like the translated shards. -ffast-math (from the common options)
        # let the compiler drop them: the camera's lower y limit in World 2-2's sky zone stayed the
        # double -1055.999983 instead of fadds's -1056.0, the truncating store made it -1055.999878,
        # and the actor spawner's integer tile maths then missed the zone's exit triggers by one row
        # (GitHub issue 13, 2026-11-29). Same options as the shards; listed last, so they win.
        target_compile_options(nsmbw_native PRIVATE ${MKW_TRANSLATED_PPC_FP_OPTIONS})
    endif()

    # One combined initializer for main.dol + all 4 RELs (Translator.Cli generate-nsmbw-data-init
    # --rel-projects ...) - not per-module: each project's own generate-data-init only knows
    # about a single dol+rel pair, and every one of those separately-generated files defines the
    # same extern "C" InitializeDataSections()/IsDataSectionsInitialized() symbols, which would
    # collide at link time the moment more than one was included.
    set(NSMBW_DATA_INIT_FILE "${NSMBW_GEN_DIR}/data_sections_init.cpp")
    set(NSMBW_DATA_INIT_BLOB_ASM "${NSMBW_GEN_DIR}/data_sections_init_blobs.S")
    set(NSMBW_GUEST_SYMBOL_TABLE_FILE "${NSMBW_GEN_DIR}/guest_symbol_table.cpp")
    if(NOT EXISTS "${NSMBW_DATA_INIT_FILE}")
        message(FATAL_ERROR
            "Missing combined NSMBW data initializer: ${NSMBW_DATA_INIT_FILE}. Run "
            "'Translator.Cli generate-nsmbw-data-init --project projects/nsmbw/nsmbw.yml "
            "--rel-projects projects/nsmbw/nsmbw-d_basesNP.yml,projects/nsmbw/nsmbw-d_en_bossNP.yml,"
            "projects/nsmbw/nsmbw-d_enemiesNP.yml,projects/nsmbw/nsmbw-d_profileNP.yml' first.")
    endif()
    set(NSMBW_DATA_INIT_SOURCES "${NSMBW_DATA_INIT_FILE}")
    if(EXISTS "${NSMBW_DATA_INIT_BLOB_ASM}")
        enable_language(ASM)
        set_source_files_properties("${NSMBW_DATA_INIT_BLOB_ASM}" PROPERTIES
            LANGUAGE ASM SKIP_UNITY_BUILD_INCLUSION ON)
        list(APPEND NSMBW_DATA_INIT_SOURCES "${NSMBW_DATA_INIT_BLOB_ASM}")
    endif()
    if(EXISTS "${NSMBW_GUEST_SYMBOL_TABLE_FILE}")
        list(APPEND NSMBW_DATA_INIT_SOURCES "${NSMBW_GUEST_SYMBOL_TABLE_FILE}")
    else()
        list(APPEND NSMBW_DATA_INIT_SOURCES "${MKW_RUNTIME_SOURCE_DIR}/cmake/guest_symbol_table_stub.cpp")
    endif()
    add_library(nsmbw_data_init OBJECT ${NSMBW_DATA_INIT_SOURCES})
    mkw_configure_object_target(nsmbw_data_init)
    mkw_apply_common_compile_options(nsmbw_data_init)

    # NSMBW's own copy of the generic runtime (memory model, PPC/CPU-context dispatch, HLE OS
    # stubs) - reusing mkw_runtime_common directly is not an option, for two reasons found while
    # wiring this up:
    #   1. It already contains runtime/src/main.cpp, which defines main()/WinMain() - linking it
    #      alongside this file's own entry point (below) would be a duplicate-entry-point error.
    #   2. runtime/src/abi_bridge.cpp and hle/os/os_alarm.cpp hardcode
    #      #include "generated/RuntimeConfig.h" resolved against the workspace root, which for an
    #      already-compiled mkw_runtime_common object means MKW's own SDA bases are baked in, not
    #      NSMBW's - r2/r13 would seed wrong and corrupt every small-data access. The BEFORE
    #      include directory below points that same #include at NSMBW's own generated copy
    #      instead, without touching either shared source file.
    # This does mean recompiling most of runtime/src a second time - a real build-time cost, but
    # not a correctness risk, and not worth avoiding by forking those two files just for this.
    file(GLOB_RECURSE NSMBW_RUNTIME_COMMON_SOURCES CONFIGURE_DEPENDS "${MKW_RUNTIME_SOURCE_DIR}/src/*.cpp")
    list(REMOVE_ITEM NSMBW_RUNTIME_COMMON_SOURCES
        "${MKW_RUNTIME_SOURCE_DIR}/src/main.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/base_product.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/retro_rewind_product.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_product.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_button_glyphs.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_controls.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_layout_patch.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_art.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_draw.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_options_menu.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_movie_skip.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_title_quit.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_death_counter.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_level_timer.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_hud_live.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_course_records.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_mouse.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_title_biome.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_text.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_setup.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_mods.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_update.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_update_prompt.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_update_install.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_linux.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/host_cpu_baseline.cpp")
    if(NOT WIN32)
        list(REMOVE_ITEM NSMBW_RUNTIME_COMMON_SOURCES "${MKW_RUNTIME_SOURCE_DIR}/src/wup028_adapter.cpp")
    endif()
    # music_attenuation.cpp needs a C++/WinRT SDK (MKW_CPPWINRT_INCLUDE_DIR) not configured for
    # this build; the two symbols other files actually call from it are stubbed in
    # projects/nsmbw/native/nsmbw_runtime_shims.cpp instead (see that file's own comment).
    # (hle/gx/gx_texture.cpp's real g_TlutObjMeta bug and hle/storage/riivolution.cpp's missing
    # #include, both found the same way - compiling each file standalone instead of merged into
    # mkw_runtime_common's unity build, which happened to paper over both - are fixed directly in
    # the shared source instead of excluded; see nand_path.h and gx_texture.cpp.)
    #
    # ax_effects.cpp (audio DSP reverb) is excluded outright: it hardcodes a direct C++ call into
    # one specific MKW dol address with no corresponding NSMBW function, and has no override worth
    # preserving in exchange (unlike hle/net/network_config.cpp, hle/os/os_alarm.cpp,
    # hle/os/os_init.cpp and hle/os/os_scheduler.cpp - all four also hardcode a callback/chain
    # call into one specific MKW address, but each registers other generic Wii overrides too -
    # IOS network ioctls, thread scheduling, OSFatal, SIInit - worth keeping, so they stay
    # included and their one dangling callback address is stubbed in nsmbw_runtime_shims.cpp
    # instead of losing the whole file).
    list(REMOVE_ITEM NSMBW_RUNTIME_COMMON_SOURCES
        "${MKW_RUNTIME_SOURCE_DIR}/src/music_attenuation.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/hle/audio/ax_effects.cpp")
    add_library(nsmbw_runtime_common OBJECT ${NSMBW_RUNTIME_COMMON_SOURCES})
    mkw_configure_object_target(nsmbw_runtime_common)
    target_include_directories(nsmbw_runtime_common BEFORE PRIVATE
        "${NSMBW_GEN_DIR}")
    target_compile_features(nsmbw_runtime_common PRIVATE cxx_std_20)
    # MKW_RUNTIME_PRODUCT_NSMBW: distinguishes this compile of the shared runtime/src tree from
    # mkw_runtime_common's. Needed where a guest-code-address native override in a shared file is
    # only valid for MKW's link layout - NSMBW's own compiled binary can (and does) place an
    # unrelated real function at that same absolute address, so building the override in
    # unconditionally would either shadow real NSMBW behavior or duplicate-symbol the link. See its
    # use in hle/input/kpad.cpp, hle/ios.cpp, hle/os/os_alarm.cpp, hle/storage/nand_isfs.cpp.
    target_compile_definitions(nsmbw_runtime_common PRIVATE
        SDL_MAIN_HANDLED _DISABLE_STRING_ANNOTATION _DISABLE_VECTOR_ANNOTATION
        MKW_RUNTIME_PRODUCT_NSMBW)
    target_link_libraries(nsmbw_runtime_common PRIVATE
        aurora::gx aurora::pad aurora::si aurora::vi aurora::mtx
        mkw::pugixml mkw::toml11 mkw::cryptopp)
    if(WIN32)
        target_link_libraries(nsmbw_runtime_common PRIVATE shell32 windowsapp)
    else()
        target_link_libraries(nsmbw_runtime_common PRIVATE mkw::libco)
    endif()

    # PublicProducts.cmake applies MKW_HOST_MARCH_FLAG (-march=x86-64-v3 by default, v2 for the compat exe) to its own targets in one
    # foreach right at the end of that file - which has already run by the time this file is
    # included, so it never sees these targets. Without it, the always-inline x86 SIMD intrinsics
    # in runtime/include/isa/ppc_isa_float.h and ppc_isa_quantized.h (_mm_fmadd_ps, _mm_shuffle_epi8)
    # fail to compile: clang refuses to inline a function requiring FMA/SSSE3 into a caller that
    # was compiled without those target features enabled.
    foreach(nsmbw_target IN ITEMS nsmbw_translated nsmbw_native nsmbw_data_init nsmbw_runtime_common)
        if(TARGET ${nsmbw_target})
            target_compile_options(${nsmbw_target} PRIVATE ${MKW_HOST_MARCH_FLAG})
        endif()
    endforeach()

    # The bundled xxHash selects its XXH3 vector path at compile time. Match the
    # game DLL's CPU baseline for full texture digests without changing cache keys.
    # Leave externally supplied libraries and shared product builds alone.
    if(NOT MKW_BUILD_MKW AND TARGET xxhash AND COMMAND FetchContent_GetProperties)
        FetchContent_GetProperties(xxhash SOURCE_DIR bundled_xxhash_dir)
        get_target_property(xxhash_source xxhash SOURCE_DIR)
        if(xxhash_source STREQUAL "${bundled_xxhash_dir}/cmake_unofficial")
            target_compile_options(xxhash PRIVATE ${MKW_HOST_MARCH_FLAG})
        endif()
    endif()

    # The address layer's tables for a non-PAL build (nsmbw_va.h). Every NSMBW target gets them,
    # including the game DLL target defined below.
    set(NSMBW_VERSION_TARGETS nsmbw_translated nsmbw_native nsmbw_data_init nsmbw_runtime_common)

    # Debug info for interactive debugging and profiling (resolve_profile.py) in dev builds.
    # Release builds strip DWARF by default (NSMBW_STRIP_RELEASE_DEBUG=ON), cutting ~168 MiB
    # (~64%) of .debug_* sections per shipped DLL.
    if(NOT NSMBW_RELEASE OR NOT NSMBW_STRIP_RELEASE_DEBUG)
        foreach(nsmbw_debug_target IN ITEMS nsmbw_native nsmbw_runtime_common)
            if(TARGET ${nsmbw_debug_target})
                target_compile_options(${nsmbw_debug_target} PRIVATE -g)
            endif()
        endforeach()
    endif()

    # The game: a DLL since 2026-11-14 (docs/futureplans.md section 3). NSMBWCompiled.exe (the
    # launcher target below) loads one DLL per game version and CPU level and calls its exported
    # NsmbwGameMain() (nsmbw_product.cpp). The file is NSMBWCompiled-<version>[-compat].dll; the
    # version is P1 (PAL rev 1), the only one built so far, and -compat marks an MKW_HOST_ISA=v2 build.
    set(NSMBW_GAME_DLL_NAME "NSMBWCompiled-${NSMBW_GAME_VERSION}")
    if(MKW_HOST_ISA_LEVEL LESS 3)
        string(APPEND NSMBW_GAME_DLL_NAME "-compat")
    endif()
    set(NSMBW_GLYPH_SOURCE "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_button_glyphs.cpp")
    include(CheckCXXSourceCompiles)
    # Some Clang versions advertise #embed but produce signed values for bytes above 0x7f.
    # Check the exact unsigned initializer form used by the embedded PNGs.
    set(_NSMBW_EMBED_PROBE "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/nsmbw_embed_probe.bin")
    string(ASCII 137 80 _NSMBW_EMBED_PROBE_BYTES)
    file(WRITE "${_NSMBW_EMBED_PROBE}" "${_NSMBW_EMBED_PROBE_BYTES}")
    check_cxx_source_compiles(
        "constexpr unsigned char data[] = {\n#embed \"${_NSMBW_EMBED_PROBE}\"\n};\nstatic_assert(sizeof(data) == 2 && data[0] == 0x89 && data[1] == 0x50);\nint main() {}"
        NSMBW_EMBED_UNSIGNED_BYTES)
    if(NOT NSMBW_EMBED_UNSIGNED_BYTES)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        file(GLOB_RECURSE NSMBW_GLYPH_PNGS CONFIGURE_DEPENDS
            "${MKW_RUNTIME_SOURCE_DIR}/../projects/nsmbw/assets/button_glyphs/*.png")
        set(NSMBW_EMBED_SCRIPT "${MKW_RUNTIME_SOURCE_DIR}/../projects/nsmbw/tools/expand_embeds.py")
        set(NSMBW_GLYPH_EXPANDED "${CMAKE_CURRENT_BINARY_DIR}/nsmbw_button_glyphs.cpp")
        add_custom_command(OUTPUT "${NSMBW_GLYPH_EXPANDED}"
            COMMAND Python3::Interpreter "${NSMBW_EMBED_SCRIPT}" "${NSMBW_GLYPH_SOURCE}" "${NSMBW_GLYPH_EXPANDED}"
            DEPENDS "${NSMBW_GLYPH_SOURCE}" "${NSMBW_EMBED_SCRIPT}" ${NSMBW_GLYPH_PNGS}
            VERBATIM)
        set(NSMBW_GLYPH_SOURCE "${NSMBW_GLYPH_EXPANDED}")
    endif()
    add_library(NSMBWGame SHARED "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_product.cpp"
        "${NSMBW_GLYPH_SOURCE}"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_controls.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_layout_patch.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_art.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_draw.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_options_menu.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_movie_skip.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_title_quit.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_death_counter.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_level_timer.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_hud_live.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_course_records.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_mouse.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_title_biome.cpp"
        "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_menu_text.cpp")
    set_target_properties(NSMBWGame PROPERTIES PREFIX "" OUTPUT_NAME "${NSMBW_GAME_DLL_NAME}")
    mkw_configure_object_target(NSMBWGame)
    target_include_directories(NSMBWGame PRIVATE "${MKW_RUNTIME_SOURCE_DIR}/src/product")
    # Same product define as nsmbw_runtime_common: runtime_config.h's inline functions read it, and
    # an inline function compiled differently in two objects of one module is an ODR violation.
    target_compile_definitions(NSMBWGame PRIVATE MKW_RUNTIME_PRODUCT_NSMBW)
    # Release builds (-DNSMBW_RELEASE=ON, made by package_nsmbw.ps1 in build_release\) ask for the
    # disc on first launch and extract it with the bundled DolphinTool.exe. Dev builds never do.
    if(NSMBW_RELEASE)
        target_compile_definitions(NSMBWGame PRIVATE NSMBW_RELEASE)
    endif()
    target_compile_features(NSMBWGame PRIVATE cxx_std_20)
    list(APPEND NSMBW_VERSION_TARGETS NSMBWGame)
    # Retail Wii MEM2 size (64 MiB) applied uniformly across every TU linked into NSMBWGame so
    # Memory::kMem2Size has one identical definition (no ODR mismatch across shards/native/runtime).
    foreach(nsmbw_target IN LISTS NSMBW_VERSION_TARGETS)
        if(TARGET ${nsmbw_target})
            target_compile_definitions(${nsmbw_target} PRIVATE MKW_MEM2_SIZE_BYTES=67108864u)
        endif()
    endforeach()
    if(NOT NSMBW_GAME_VERSION STREQUAL "P1")
        foreach(nsmbw_target IN LISTS NSMBW_VERSION_TARGETS)
            if(TARGET ${nsmbw_target})
                target_include_directories(${nsmbw_target} PRIVATE "${NSMBW_GEN_DIR}/version")
                target_compile_definitions(${nsmbw_target} PRIVATE
                    NSMBW_VERSION_TABLES NSMBW_VERSION_${NSMBW_GAME_VERSION})
            endif()
        endforeach()
    endif()
    target_compile_options(NSMBWGame PRIVATE ${MKW_HOST_MARCH_FLAG})
    if(NSMBW_RELEASE AND NSMBW_STRIP_RELEASE_DEBUG)
        target_link_options(NSMBWGame PRIVATE -Wl,--strip-debug)
    else()
        # -g alone only affects compiling; the linker strips debug sections unless told to keep them.
        # The 16 MB stack is on the launcher: Windows takes a thread's default stack size from the exe.
        target_compile_options(NSMBWGame PRIVATE -g)
        target_link_options(NSMBWGame PRIVATE -g)
    endif()
    # mkw_cpu_baseline stays in the DLL as a safety net: its constructor runs during LoadLibrary,
    # before any AVX2 initializer, and stops with a message if the launcher loaded the wrong DLL.
    target_sources(NSMBWGame PRIVATE
        $<TARGET_OBJECTS:nsmbw_translated>
        $<TARGET_OBJECTS:nsmbw_native>
        $<TARGET_OBJECTS:nsmbw_data_init>
        $<TARGET_OBJECTS:nsmbw_runtime_common>
        $<TARGET_OBJECTS:mkw_cpu_baseline>)
    target_link_libraries(NSMBWGame PRIVATE
        aurora::gx aurora::pad aurora::si aurora::vi aurora::mtx
        mkw::pugixml mkw::toml11 mkw::cryptopp)
    if(WIN32)
        target_link_libraries(NSMBWGame PRIVATE
            dbghelp user32 winmm ws2_32 iphlpapi secur32 crypt32 windowsapp setupapi winusb shell32 ole32 bcrypt)
    else()
        target_link_libraries(NSMBWGame PRIVATE mkw::libco)
        target_link_options(NSMBWGame PRIVATE -Wl,--no-undefined)
    endif()

    # The launcher, NSMBWCompiled.exe (nsmbw_launcher.cpp): checks the CPU, loads the game DLL and
    # calls it. Deliberately built without MKW_HOST_MARCH_FLAG, so it runs on any x86-64 CPU and can
    # explain what is missing. Building this target builds the DLL too (add_dependencies), so the
    # usual `cmake --build build_nsmbw --target NSMBWCompiled` still builds everything.
    # nsmbw_launcher_setup.cpp is the setup screen (disc, HD pack, mods slot); it reads and writes
    # Config.toml through runtime_config.h, the same header the game uses, so it needs that header's
    # include paths, toml11 and the NSMBW product define (which picks NSMBW's config template).
    if(WIN32)
        set(NSMBW_LAUNCHER_SOURCES
            "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher.cpp"
            "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_setup.cpp"
            "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_mods.cpp"
            "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_mod_config.cpp"
            "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_update.cpp"
            "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_update_prompt.cpp"
            "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_update_install.cpp")
    else()
        set(NSMBW_LAUNCHER_SOURCES "${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_launcher_linux.cpp")
    endif()
    add_executable(NSMBWCompiled ${NSMBW_LAUNCHER_SOURCES} "${MKW_CPU_BASELINE_SOURCE}")
    mkw_configure_object_target(NSMBWCompiled)
    target_compile_definitions(NSMBWCompiled PRIVATE MKW_RUNTIME_PRODUCT_NSMBW)
    if(NSMBW_EXPERIMENTAL_E2)
        target_compile_definitions(NSMBWCompiled PRIVATE NSMBW_EXPERIMENTAL_E2)
    endif()
    # The release version, set only here. It goes into the exe's version resource (further down),
    # the launcher's update check compares it with the newest GitHub release tag v<version>
    # (nsmbw_launcher_update.cpp), and package_nsmbw.ps1 reads this line to name the zip.
    set(NSMBW_VERSION_DOT "0.4.1")
    string(REPLACE "." "," NSMBW_VERSION_COMMA "${NSMBW_VERSION_DOT},0")
    target_compile_definitions(NSMBWCompiled PRIVATE NSMBW_VERSION="${NSMBW_VERSION_DOT}")
    # The crash log's last lines name the version and game (only that file, so a version bump
    # recompiles one source).
    set_source_files_properties("${MKW_RUNTIME_SOURCE_DIR}/src/product/nsmbw_crash_summary.cpp" PROPERTIES
        COMPILE_DEFINITIONS "NSMBW_VERSION=\"${NSMBW_VERSION_DOT}\";NSMBW_GAME_TAG=\"${NSMBW_GAME_VERSION}\"")
    target_link_libraries(NSMBWCompiled PRIVATE mkw::toml11 mkw::pugixml)  # pugixml: the mod menu reads Riivolution XML
    if(WIN32)
        # Common-controls v6 manifest: themed buttons and group boxes in the setup window instead of
        # the Windows 95 look. Only that dependency: no DPI or supportedOS entries, which would change
        # how Windows treats the game running in the same process.
        enable_language(RC)
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nsmbw_launcher.manifest"
"<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>
<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">
  <dependency>
    <dependentAssembly>
      <assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" version=\"6.0.0.0\"
                        processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>
    </dependentAssembly>
  </dependency>
</assembly>
")
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nsmbw_launcher_manifest.rc"
            "1 24 \"${CMAKE_CURRENT_BINARY_DIR}/nsmbw_launcher.manifest\"\n")
        target_sources(NSMBWCompiled PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/nsmbw_launcher_manifest.rc")
    endif()
    # Target-level, not source properties: those would also change the shared mkw_cpu_baseline
    # object library compiled from the same file. NO_CTOR leaves only the MkwHostCpuMeetsLevel query.
    if(NSMBW_GAME_VERSION STREQUAL "J1")
        target_compile_definitions(NSMBWCompiled PRIVATE NSMBW_EXPERIMENTAL_J1)
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "J2")
        target_compile_definitions(NSMBWCompiled PRIVATE NSMBW_EXPERIMENTAL_J2)
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "P2")
        target_compile_definitions(NSMBWCompiled PRIVATE NSMBW_EXPERIMENTAL_P2)
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "K")
        target_compile_definitions(NSMBWCompiled PRIVATE NSMBW_EXPERIMENTAL_K)
    endif()
    if(NSMBW_GAME_VERSION STREQUAL "W")
        target_compile_definitions(NSMBWCompiled PRIVATE NSMBW_EXPERIMENTAL_W)
    endif()
    target_compile_definitions(NSMBWCompiled PRIVATE
        MKW_CPU_BASELINE_NO_CTOR MKW_HOST_ISA_LEVEL=${MKW_HOST_ISA_LEVEL})
    set_target_properties(NSMBWCompiled PROPERTIES UNITY_BUILD OFF)
    target_compile_features(NSMBWCompiled PRIVATE cxx_std_20)
    add_dependencies(NSMBWCompiled NSMBWGame)
    set(linux_setup "${MKW_RUNTIME_SOURCE_DIR}/../projects/nsmbw/linux")
    # Each translated guest call (MKW_STATIC_TRANSLATED_CALL/InvokeDirectCpu) is a real, nested
    # native C++ call - PPC call trees several dozen frames deep (seen repeatedly during NSMBW
    # boot) turn into native stacks deep enough to overflow the platform's 1MB default. Reproduced
    # a deterministic native SIGSEGV (no guest AccessViolation, so not a guest-memory-bounds issue)
    # right after clearing several boot blockers that let execution progress further/deeper than
    # before - raise the reserved stack well past what's been observed so far. This must be on the
    # exe: the main thread, and every thread created with the default size, take it from the exe
    # header, and a DLL's --stack is ignored.
    if(WIN32)
        target_link_options(NSMBWCompiled PRIVATE -Wl,--stack,16777216)
        if(NSMBW_EXPERIMENTAL_E2)
            add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/nodtool.exe" "${CMAKE_CURRENT_BINARY_DIR}/nodtool-LICENSE"
                COMMAND "${CMAKE_COMMAND}" "-DOUT=${CMAKE_CURRENT_BINARY_DIR}" -DNODTOOL_WINDOWS=ON
                    -P "${linux_setup}/fetch_nodtool.cmake"
                DEPENDS "${linux_setup}/fetch_nodtool.cmake" VERBATIM)
            add_custom_target(nsmbw_disc_extractor DEPENDS
                "${CMAKE_CURRENT_BINARY_DIR}/nodtool.exe" "${CMAKE_CURRENT_BINARY_DIR}/nodtool-LICENSE")
            add_dependencies(NSMBWCompiled nsmbw_disc_extractor)
        endif()
    else()
        include("${linux_setup}/launcher.cmake")
        nsmbw_configure_linux_launcher()
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/nodtool" "${CMAKE_CURRENT_BINARY_DIR}/nodtool-LICENSE"
            COMMAND "${CMAKE_COMMAND}" "-DOUT=${CMAKE_CURRENT_BINARY_DIR}" -P "${linux_setup}/fetch_nodtool.cmake"
            DEPENDS "${linux_setup}/fetch_nodtool.cmake" VERBATIM)
        add_custom_target(nsmbw_disc_extractor DEPENDS
            "${CMAKE_CURRENT_BINARY_DIR}/nodtool" "${CMAKE_CURRENT_BINARY_DIR}/nodtool-LICENSE")
        add_dependencies(NSMBWCompiled nsmbw_disc_extractor)
        set_target_properties(NSMBWCompiled NSMBWGame PROPERTIES
            BUILD_RPATH_USE_ORIGIN ON INSTALL_RPATH "$ORIGIN;$ORIGIN/../lib")
    endif()
    if(WIN32 AND NSMBW_RELEASE)
        # GUI subsystem: no console window. mingw-w64's startup still calls main().
        target_link_options(NSMBWCompiled PRIVATE -mwindows)
    endif()
    if(NSMBW_RELEASE AND NSMBW_STRIP_RELEASE_DEBUG)
        target_link_options(NSMBWCompiled PRIVATE -Wl,--strip-debug)
    endif()
    if(WIN32)
        target_link_libraries(NSMBWCompiled PRIVATE user32 shell32 ole32 uuid winhttp comctl32 bcrypt)
    endif()

    # Same runtime-DLL copy PublicProducts.cmake's mkw_configure_product() does for
    # WiiCompiled/RetroRewind: aurora/SDL3/Dawn are shared libraries the exe loads at startup, not
    # linked in statically, so without this the exe fails immediately with STATUS_DLL_NOT_FOUND
    # (confirmed the hard way - it printed nothing and exited 0xC0000135) before ever reaching
    # main(). NSMBWCompiled doesn't call mkw_configure_product() (that function also wires up
    # MKW-specific pieces), so the parts NSMBW needs are pulled in on their own instead - the
    # DLLs here, and the runtime data files below.
    if(EXISTS "${MKW_AURORA_DIR}/cmake/AuroraCopyRuntimeDLLs.cmake")
        include("${MKW_AURORA_DIR}/cmake/AuroraCopyRuntimeDLLs.cmake")
        # The game DLL is what links aurora/SDL3/Dawn; it and the launcher share one output folder.
        aurora_copy_runtime_dlls(NSMBWGame)
    endif()
    if(WIN32)
        foreach(nsmbw_runtime_dll libc++.dll libunwind.dll)
            execute_process(
                COMMAND "${CMAKE_CXX_COMPILER}" "--print-file-name=${nsmbw_runtime_dll}"
                OUTPUT_VARIABLE nsmbw_runtime_dll_path
                OUTPUT_STRIP_TRAILING_WHITESPACE)
            if(NOT EXISTS "${nsmbw_runtime_dll_path}")
                get_filename_component(nsmbw_compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
                set(nsmbw_runtime_dll_path "${nsmbw_compiler_bin}/${nsmbw_runtime_dll}")
            endif()
            if(NOT EXISTS "${nsmbw_runtime_dll_path}" AND CMAKE_CROSSCOMPILING)
                # The Linux-hosted LLVM-MinGW package puts target DLLs in the target's bin.
                set(nsmbw_runtime_dll_path
                    "${nsmbw_compiler_bin}/../x86_64-w64-mingw32/bin/${nsmbw_runtime_dll}")
            endif()
            if(NOT EXISTS "${nsmbw_runtime_dll_path}")
                message(FATAL_ERROR "llvm-mingw runtime DLL not found: ${nsmbw_runtime_dll}")
            endif()
            add_custom_command(TARGET NSMBWCompiled POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${nsmbw_runtime_dll_path}" $<TARGET_FILE_DIR:NSMBWCompiled>)
        endforeach()
    endif()

    # Runtime data files the exe loads from its own directory. Both lookups fall back to walking
    # up from the working directory to runtime/assets/, which is why a run inside this checkout
    # never noticed they weren't copied: the first run on a machine without the source tree
    # (2026-09-27) failed at NAND init ("Unable to initialize managed NAND",
    # runtime/include/nand_path.h:145) and then at AIInit (uncaught "Missing bundled Wii DSP
    # coefficient ROM (dsp_coef.bin)", runtime/src/hle/audio/ax_mix.cpp:54).
    # NSMBW's own seed pipeline cache (recipes collected from play sessions with
    # projects/nsmbw/tools/merge_pipeline_cache.py; MKW's runtime/assets/pipeline copy holds Mario
    # Kart's shaders). aurora merges it into the player's cache at boot and compiles every recipe in
    # the background, so a first launch does not freeze mid-game on its first shader compiles
    # (3.1 s on the first world-map visit on an Iris Xe, 2026-10-16).
    set(NSMBW_PIPELINE_SEED "${MKW_RUNTIME_SOURCE_DIR}/../projects/nsmbw/assets/pipeline/initial_pipeline_cache.db")
    if(EXISTS "${NSMBW_PIPELINE_SEED}")
        add_custom_command(TARGET NSMBWCompiled POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${NSMBW_PIPELINE_SEED}" "$<TARGET_FILE_DIR:NSMBWCompiled>/initial_pipeline_cache.db")
    endif()
    # Seed list of the HD-pack files each scene uses (aurora_texture_preload_scene; grow it with
    # projects/nsmbw/tools/merge_texture_preload.py). With it, a first launch already loads the
    # title's 44 MB of pack textures while the screen is black instead of stuttering as the logo
    # appears (86 ms frame, 2026-11-07).
    set(NSMBW_TEXTURE_PRELOAD_SEED "${MKW_RUNTIME_SOURCE_DIR}/../projects/nsmbw/assets/textures/initial_texture_preload.txt")
    if(EXISTS "${NSMBW_TEXTURE_PRELOAD_SEED}")
        add_custom_command(TARGET NSMBWCompiled POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${NSMBW_TEXTURE_PRELOAD_SEED}" "$<TARGET_FILE_DIR:NSMBWCompiled>/initial_texture_preload.txt")
    endif()
    set(NSMBW_WII_BOOTSTRAP_SOURCE_DIR "${MKW_RUNTIME_SOURCE_DIR}/assets/wii")
    if(NOT EXISTS "${NSMBW_WII_BOOTSTRAP_SOURCE_DIR}/shared2/wc24")
        message(FATAL_ERROR "Missing Wii first-run bootstrap payload: ${NSMBW_WII_BOOTSTRAP_SOURCE_DIR}")
    endif()
    add_custom_command(TARGET NSMBWCompiled POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${NSMBW_WII_BOOTSTRAP_SOURCE_DIR}" "$<TARGET_FILE_DIR:NSMBWCompiled>/wii_bootstrap")

    set(NSMBW_DSP_COEFFICIENT_ROM "${MKW_RUNTIME_SOURCE_DIR}/assets/dsp/dsp_coef.bin")
    if(NOT EXISTS "${NSMBW_DSP_COEFFICIENT_ROM}")
        message(FATAL_ERROR "Missing Wii DSP coefficient ROM: ${NSMBW_DSP_COEFFICIENT_ROM}")
    endif()
    add_custom_command(TARGET NSMBWCompiled POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${NSMBW_DSP_COEFFICIENT_ROM}" "$<TARGET_FILE_DIR:NSMBWCompiled>/dsp_coef.bin")

    # Exe icon and version info (Windows resource). The icon is Nintendo artwork, so it lives in
    # the gitignored projects/nsmbw/branding/ and is only embedded when present locally - a clean
    # checkout still builds, just with the default icon.
    set(NSMBW_ICON "${MKW_RUNTIME_SOURCE_DIR}/../projects/nsmbw/branding/nsmbw.ico")
    if(WIN32 AND EXISTS "${NSMBW_ICON}")
        enable_language(RC)
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nsmbw_resources.rc"
"1 ICON \"${NSMBW_ICON}\"
1 VERSIONINFO
FILEVERSION ${NSMBW_VERSION_COMMA}
PRODUCTVERSION ${NSMBW_VERSION_COMMA}
BEGIN
  BLOCK \"StringFileInfo\"
  BEGIN
    BLOCK \"040904B0\"
    BEGIN
      VALUE \"ProductName\", \"NSMBWCompiled\"
      VALUE \"FileDescription\", \"NSMBWCompiled - native PC recompilation\"
      VALUE \"FileVersion\", \"${NSMBW_VERSION_DOT}\"
      VALUE \"ProductVersion\", \"${NSMBW_VERSION_DOT}\"
      VALUE \"OriginalFilename\", \"NSMBWCompiled.exe\"
    END
  END
  BLOCK \"VarFileInfo\"
  BEGIN
    VALUE \"Translation\", 0x409, 1200
  END
END
")
        target_sources(NSMBWCompiled PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/nsmbw_resources.rc")
        message(STATUS "NSMBWCompiled: embedding icon ${NSMBW_ICON}")
    endif()

    message(STATUS "NSMBWCompiled launcher + ${NSMBW_GAME_DLL_NAME}${CMAKE_SHARED_LIBRARY_SUFFIX} targets ready.")
endif()
