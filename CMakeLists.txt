cmake_minimum_required(VERSION 3.20)
project(MGS-WearOS C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The generated game translation needs ~1-2 GB of RAM per compiler process. Gradle's
# Ninja runs one job per core, so cap compile jobs with -Pmgs.compileJobs=<n> (0 = no cap).
set(MGS_COMPILE_JOBS 0 CACHE STRING "Maximum parallel compile jobs (0 = unlimited)")
if(MGS_COMPILE_JOBS GREATER 0)
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS mgs_compile=${MGS_COMPILE_JOBS})
    set(CMAKE_JOB_POOL_COMPILE mgs_compile)
endif()

# SDL3 configuration for Android Wear OS
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_RENDER ON CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_SENSOR ON CACHE BOOL "" FORCE)
set(SDL_DIALOG OFF CACHE BOOL "" FORCE)
set(SDL_TRAY OFF CACHE BOOL "" FORCE)
set(SDL_POWER ON CACHE BOOL "" FORCE)
set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
if(ANDROID)
    set(SDL_OPENGLES ON CACHE BOOL "" FORCE)
else()
    set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
endif()

add_subdirectory(externals/SDL)

set(MGS_UPSTREAM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/engine")
set(PS1_RUNTIME_DIR "${MGS_UPSTREAM_DIR}/ps1Runtime")

set(FMT_SOURCES
    ${MGS_UPSTREAM_DIR}/third_party/fmt/src/format.cc
    ${MGS_UPSTREAM_DIR}/third_party/fmt/src/os.cc
)

set(PS1_RUNTIME_SOURCES
    ${PS1_RUNTIME_DIR}/src/gte.cpp
    ${PS1_RUNTIME_DIR}/src/recomp_abi_bridge.cpp
    ${PS1_RUNTIME_DIR}/src/recomp_module_dispatch.cpp
    ${PS1_RUNTIME_DIR}/src/games/crash3_object_presenter.cpp
    ${PS1_RUNTIME_DIR}/src/games/crash3_scenery_detail.cpp
    ${PS1_RUNTIME_DIR}/src/games/crash3_scenery_refinement.cpp
    ${PS1_RUNTIME_DIR}/src/games/crash3_scenery_construction.cpp
    ${PS1_RUNTIME_DIR}/src/games/crash3_profile.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_profile.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_disc.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_decomp.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_first_person.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_decomp/texture.c
    ${PS1_RUNTIME_DIR}/src/games/mgs_asset_cache.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_scene.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_frame_interpolation.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_pose.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_mesh_replay.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_source_material.cpp
    ${PS1_RUNTIME_DIR}/src/memory_access.cpp
    ${PS1_RUNTIME_DIR}/src/mips_interpreter.cpp
    ${PS1_RUNTIME_DIR}/src/mips_construction_lineage.cpp
    ${PS1_RUNTIME_DIR}/src/mips_value_flow.cpp
    ${PS1_RUNTIME_DIR}/src/metrics.cpp
    ${PS1_RUNTIME_DIR}/src/pgxp.cpp
    ${PS1_RUNTIME_DIR}/src/gool/emu_compat.cpp
    ${PS1_RUNTIME_DIR}/src/gool/gool_interp.cpp
    ${PS1_RUNTIME_DIR}/src/cdrom/cue_parser.cpp
    ${PS1_RUNTIME_DIR}/src/cdrom/bin_reader.cpp
    ${PS1_RUNTIME_DIR}/src/cdrom/iso9660.cpp
    ${PS1_RUNTIME_DIR}/src/cdrom/exe_extractor.cpp
    ${PS1_RUNTIME_DIR}/src/cdrom/virtual_fs.cpp
    ${PS1_RUNTIME_DIR}/src/cdrom/cdrom_controller.cpp
    ${PS1_RUNTIME_DIR}/src/cdrom/xa_adpcm.cpp
    ${PS1_RUNTIME_DIR}/src/bios/bios.cpp
    ${PS1_RUNTIME_DIR}/src/bios/kernel_threads.cpp
    ${PS1_RUNTIME_DIR}/src/bios/bios_access.cpp
    ${PS1_RUNTIME_DIR}/src/bios/syscall_a.cpp
    ${PS1_RUNTIME_DIR}/src/bios/syscall_b.cpp
    ${PS1_RUNTIME_DIR}/src/bios/syscall_c.cpp
    ${PS1_RUNTIME_DIR}/src/bios/heap.cpp
    ${PS1_RUNTIME_DIR}/src/bios/event_system.cpp
    ${PS1_RUNTIME_DIR}/src/bios/file_io.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/gpu.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/display_geometry.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/enhanced_surface.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_frame_interpolation.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_execution_plan.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_vulkan_bake.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_screen_effects.cpp
    ${PS1_RUNTIME_DIR}/src/games/mgs_surface_effects.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_vulkan_copy.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_vulkan_diagnostics.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_depth_family.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_visibility_manifest.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_visibility_audit.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_visibility_stack.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_preflight.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_recorder.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/modern_replay_submission.cpp
    ${PS1_RUNTIME_DIR}/src/gpu/vulkan_replay_capability.cpp
    ${PS1_RUNTIME_DIR}/src/spu/spu.cpp
    ${PS1_RUNTIME_DIR}/src/dma/dma.cpp
    ${PS1_RUNTIME_DIR}/src/input/memory_card_files.cpp
    ${PS1_RUNTIME_DIR}/src/input/input.cpp
    ${PS1_RUNTIME_DIR}/src/input/input_script.cpp
    ${PS1_RUNTIME_DIR}/src/input/tas_movie.cpp
    ${PS1_RUNTIME_DIR}/src/input/tas_route.cpp
    ${PS1_RUNTIME_DIR}/src/mdec/mdec.cpp
    ${PS1_RUNTIME_DIR}/src/timers/timers.cpp
    ${PS1_RUNTIME_DIR}/src/save_state.cpp
    ${PS1_RUNTIME_DIR}/src/save_files.cpp
    ${PS1_RUNTIME_DIR}/src/soak_probe.cpp
    ${PS1_RUNTIME_DIR}/src/config.cpp
    ${PS1_RUNTIME_DIR}/src/overlay_manager.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_hle.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_registry.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_libapi.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_libcd.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_libetc.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_libgte.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_libgpu.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_font.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_pad.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_libc.cpp
    ${PS1_RUNTIME_DIR}/src/psyq/psyq_state.cpp
)

file(GLOB RECOMP_SHARD_SRC CONFIGURE_DEPENDS
    "${PS1_RUNTIME_DIR}/src/recompiled_out.part*.cpp"
)

# Bring your own ROM: a tradução do jogo (recompiled_out*) não fica no repositório nem nos builds.
# Sem ela o runtime liga o stub; o código do jogo é gerado e compilado no aparelho do jogador.
if(EXISTS "${PS1_RUNTIME_DIR}/src/recompiled_out.cpp")
    set(RECOMP_MAIN_SRC "${PS1_RUNTIME_DIR}/src/recompiled_out.cpp")
else()
    set(RECOMP_MAIN_SRC "${PS1_RUNTIME_DIR}/src/recompiled_out_stub.cpp")
    set(RECOMP_SHARD_SRC "")
    message(STATUS "recompiled_out.cpp ausente: usando o stub (bring your own ROM)")
endif()

# Per-ABI CPU flags. arm64-v8a is the primary target (Galaxy Watch 4+ / Pixel Watch are
# Cortex-A53/A55 class); armeabi-v7a stays for older 32-bit-only watches.
if(ANDROID_ABI STREQUAL "arm64-v8a")
    set(MGS_ARCH_FLAGS "-march=armv8-a;-mtune=cortex-a55")
elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
    set(MGS_ARCH_FLAGS "-march=armv7-a;-mfpu=neon;-mfloat-abi=softfp")
else()
    set(MGS_ARCH_FLAGS "")
endif()

set_source_files_properties(
    engine/mgs_main.cpp
    engine/mgs_wear_input.c
    ${PS1_RUNTIME_SOURCES}
    PROPERTIES
    COMPILE_OPTIONS "-O3;-g0;${MGS_ARCH_FLAGS};-DNDEBUG"
)
set_source_files_properties(${RECOMP_SHARD_SRC} PROPERTIES
    COMPILE_OPTIONS "-O2;-g0;${MGS_ARCH_FLAGS};-DNDEBUG"
)
set_source_files_properties(${RECOMP_MAIN_SRC} PROPERTIES
    COMPILE_OPTIONS "-O0;-g0;-fno-inline-functions;-DNDEBUG"
)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/externals/SDL/include
    ${PS1_RUNTIME_DIR}/include
    ${PS1_RUNTIME_DIR}/src
    ${MGS_UPSTREAM_DIR}/mgsByo/include
    ${MGS_UPSTREAM_DIR}/third_party/fmt/include
    ${MGS_UPSTREAM_DIR}/third_party/toml11/include
)

# Bring your own ROM: the translator that runs on the player's device
# (analyzer, recompiler to C, disc preparation, libtcc loader). Its output
# lives only on the device; see engine/mgsByo and third_party/tinycc.
include(${CMAKE_CURRENT_SOURCE_DIR}/third_party/tinycc/tinycc.cmake)
include(${MGS_UPSTREAM_DIR}/mgsByo/generated.cmake)
set(MGS_BYO_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/mgsbyo-generated")
mgsbyo_generate("${MGS_UPSTREAM_DIR}" "${MGS_BYO_GENERATED_DIR}")

add_library(mgsbyo_device STATIC
    ${MGS_UPSTREAM_DIR}/ps1Analyzer/src/elf_parser.cpp
    ${MGS_UPSTREAM_DIR}/ps1Analyzer/src/function_finder.cpp
    ${MGS_UPSTREAM_DIR}/ps1Analyzer/src/psyq_signatures.cpp
    ${MGS_UPSTREAM_DIR}/ps1Analyzer/src/config_generator.cpp
    ${MGS_UPSTREAM_DIR}/ps1Analyzer/src/disc_reader.cpp
    ${MGS_UPSTREAM_DIR}/ps1Analyzer/src/overlay_scanner.cpp
    ${MGS_UPSTREAM_DIR}/ps1Analyzer/src/analyze.cpp
    ${MGS_UPSTREAM_DIR}/ps1Recomp/src/mips_decoder.cpp
    ${MGS_UPSTREAM_DIR}/ps1Recomp/src/instruction_emitter.cpp
    ${MGS_UPSTREAM_DIR}/ps1Recomp/src/gte_emitter.cpp
    ${MGS_UPSTREAM_DIR}/ps1Recomp/src/overlay_handler.cpp
    ${MGS_UPSTREAM_DIR}/ps1Recomp/src/hle_emitter.cpp
    ${MGS_UPSTREAM_DIR}/ps1Recomp/src/dispatch_emitter.cpp
    ${MGS_UPSTREAM_DIR}/ps1Recomp/src/recompiler.cpp
    ${MGS_UPSTREAM_DIR}/mgsByo/src/disc.cpp
    ${MGS_UPSTREAM_DIR}/mgsByo/src/overlay_catalog.cpp
    ${MGS_UPSTREAM_DIR}/mgsByo/src/prepare_native.cpp
    ${MGS_UPSTREAM_DIR}/mgsByo/src/decomp_bridges.cpp
    ${MGS_UPSTREAM_DIR}/mgsByo/src/pipeline.cpp
    ${MGS_UPSTREAM_DIR}/mgsByo/src/translation_cache.cpp
)
target_include_directories(mgsbyo_device
    PUBLIC
        ${MGS_UPSTREAM_DIR}/mgsByo/include
        ${MGS_BYO_GENERATED_DIR}
        ${PS1_RUNTIME_DIR}/include
    PRIVATE
        ${MGS_UPSTREAM_DIR}/ps1Analyzer/include
        ${MGS_UPSTREAM_DIR}/ps1Analyzer/src
        ${MGS_UPSTREAM_DIR}/ps1Recomp/include
        ${MGS_UPSTREAM_DIR}/ps1Recomp/src
        ${MGS_UPSTREAM_DIR}/third_party/ELFIO
        ${MGS_UPSTREAM_DIR}/third_party/fmt/include
        ${MGS_UPSTREAM_DIR}/third_party/toml11/include
)
# Runs once per disc: size over speed (the translation it writes is what runs).
target_compile_options(mgsbyo_device PRIVATE -Os -g0 -DNDEBUG)
target_link_libraries(mgsbyo_device PUBLIC tcc)

set(MGS_SOURCES
    engine/mgs_main.cpp
    engine/mgs_byo_prepare.cpp
    engine/mgs_embedded_translation.cpp
    engine/mgs_wear_input.c
    ${FMT_SOURCES}
    ${PS1_RUNTIME_SOURCES}
    ${RECOMP_MAIN_SRC}
    ${RECOMP_SHARD_SRC}
)

if(ANDROID)
    add_library(mgsnative SHARED
        ${MGS_SOURCES}
    )

    find_library(log-lib log)
    find_library(android-lib android)
    find_library(gles3-lib GLESv3)

    target_link_libraries(mgsnative
        SDL3-shared
        mgsbyo_device
        ${log-lib}
        ${android-lib}
        ${gles3-lib}
    )

    # Personal builds only (./build-with-rom.sh): the translation of the player's
    # own disc, compiled here instead of on the device. The folder holds the C
    # that mgsPrepare writes plus identity.txt; it is never part of a checkout.
    set(MGS_EMBEDDED_TRANSLATION "" CACHE PATH "Folder with the player's translation in C (personal builds only)")
    if(MGS_EMBEDDED_TRANSLATION)
        file(GLOB MGS_EMBEDDED_SRC CONFIGURE_DEPENDS "${MGS_EMBEDDED_TRANSLATION}/recompiled_out*.c")
        if(NOT MGS_EMBEDDED_SRC OR NOT EXISTS "${MGS_EMBEDDED_TRANSLATION}/identity.txt")
            message(FATAL_ERROR "MGS_EMBEDDED_TRANSLATION: no translation in ${MGS_EMBEDDED_TRANSLATION}")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MGS_EMBEDDED_TRANSLATION}/identity.txt")
        file(STRINGS "${MGS_EMBEDDED_TRANSLATION}/identity.txt" MGS_EMBEDDED_IDENTITY LIMIT_COUNT 1)
        # The app would refuse code from another translator at run time and
        # prepare the game again: stop here instead.
        file(STRINGS "${MGS_BYO_GENERATED_DIR}/mgsbyo/translator_id.h" MGS_BYO_ID_LINE REGEX "MGS_BYO_TRANSLATOR_ID")
        string(REGEX MATCH "\"([0-9a-f]+)\"" MGS_BYO_ID_LINE "${MGS_BYO_ID_LINE}")
        if(NOT MGS_EMBEDDED_IDENTITY MATCHES " translator=${CMAKE_MATCH_1}$")
            message(FATAL_ERROR "The translation was made by another version of the translator; run ./build-with-rom.sh again")
        endif()
        add_library(mgsgame SHARED engine/mgs_embedded_module.c ${MGS_EMBEDDED_SRC})
        target_include_directories(mgsgame PRIVATE "${PS1_RUNTIME_DIR}/include" "${MGS_EMBEDDED_TRANSLATION}")
        target_compile_definitions(mgsgame PRIVATE "MGS_EMBEDDED_IDENTITY=\"${MGS_EMBEDDED_IDENTITY}\"")
        # Same dialect as libtcc gets on the device; wrapping arithmetic and
        # type punning through the context are part of the generated code.
        target_compile_options(mgsgame PRIVATE -O2 -g0 ${MGS_ARCH_FLAGS} -fvisibility=hidden
            -fwrapv -fno-strict-aliasing -w)
        message(STATUS "Personal build: embedding the player's translation (${MGS_EMBEDDED_IDENTITY})")
    endif()
else()
    add_executable(mgsnative
        ${MGS_SOURCES}
    )
    target_link_libraries(mgsnative
        SDL3-shared
        mgsbyo_device
    )
endif()

# .chd -> raw .bin for the disc transfer screen (Java class com.mgsnative.wear.Chd).
# libchdr is a git submodule (externals/libchdr), built static into libchdconv.so only.
if(ANDROID)
    set(CHDR_WANT_TESTS OFF CACHE BOOL "" FORCE)
    set(CHDR_WANT_RAW_DATA_SECTOR ON CACHE BOOL "" FORCE)
    set(INSTALL_STATIC_LIBS OFF CACHE BOOL "" FORCE)
    # Keep libchdr and its deps (zstd, lzma, miniz) static without leaking the
    # setting into other subprojects.
    set(MGS_SAVED_BUILD_SHARED_LIBS_DEFINED FALSE)
    if(DEFINED BUILD_SHARED_LIBS)
        set(MGS_SAVED_BUILD_SHARED_LIBS_DEFINED TRUE)
        set(MGS_SAVED_BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS})
    endif()
    set(BUILD_SHARED_LIBS OFF)
    add_subdirectory(externals/libchdr EXCLUDE_FROM_ALL)
    if(MGS_SAVED_BUILD_SHARED_LIBS_DEFINED)
        set(BUILD_SHARED_LIBS ${MGS_SAVED_BUILD_SHARED_LIBS})
    else()
        unset(BUILD_SHARED_LIBS)
    endif()

    add_library(chdconv SHARED android/wear/src/main/cpp/chd_jni.c)
    target_compile_definitions(chdconv PRIVATE CHD_JAVA_CLASS="com/mgsnative/wear/Chd")
    target_link_libraries(chdconv PRIVATE chdr-static)
endif()
