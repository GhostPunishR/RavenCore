# Independent shared Libretro adapters over the RavenCore engines: RavenGBC
# for the Game Boy Color and the Game Boy (one engine, the hardware chosen per
# game), RavenGBA for the Game Boy Advance, both on the adapter of
# src/gameboy, RavenNDS for the Nintendo DS, RavenN64 for the Nintendo 64 and
# Raven3DS for the Nintendo 3DS, each on its own (src/nds, src/n64, src/n3ds).

# Only the Libretro interface is exported. The statically linked engines keep
# their C++ symbols internal, so they cannot clash with another core loaded
# by the same frontend: a version script for GNU-style linkers, the same
# pattern for Apple's ld64. Windows already exports only `dllexport` symbols.
set(RAVENEMU_LIBRETRO_EXPORTS "${CMAKE_CURRENT_SOURCE_DIR}/link.T")

# One shared core: its information file, the Libretro header, the engine,
# and only the Libretro interface exported. Every core has the frontend's
# callbacks, its messages and the state container of src/common.
function(ravenemu_libretro_core system engine)
    set(target "ravenemu_${system}_libretro")
    add_library(${target} SHARED ${ARGN} src/common/core_options.cpp src/common/frontend.cpp src/common/state_container.cpp
        src/common/system_file.cpp)
    # The project version is the single source for every version string.
    target_compile_definitions(${target} PRIVATE RAVENEMU_VERSION="${PROJECT_VERSION}")
    configure_file(info/${target}.info.in "${CMAKE_CURRENT_BINARY_DIR}/info/${target}.info" @ONLY)
    target_include_directories(${target} PRIVATE include src)
    target_link_libraries(${target} PRIVATE ${engine})
    # The adapter's own C++ symbols stay inside the library, on every system;
    # RETRO_API keeps the Libretro functions visible.
    set_target_properties(${target} PROPERTIES PREFIX "" OUTPUT_NAME "${target}"
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    if(APPLE)
        # The engines are not compiled with hidden visibility: without this,
        # their C++ symbols would leave the .dylib.
        target_link_options(${target} PRIVATE "LINKER:-exported_symbol,_retro_*")
    elseif(UNIX)
        target_link_options(${target} PRIVATE "LINKER:--version-script=${RAVENEMU_LIBRETRO_EXPORTS}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${RAVENEMU_LIBRETRO_EXPORTS}")
    endif()
    target_compile_options(${target} PRIVATE ${RAVENEMU_WARNING_OPTIONS})
endfunction()

# RavenGBC and RavenGBA: one adapter (src/gameboy), built once per core.
set(RAVENEMU_GAMEBOY_ADAPTER
    src/gameboy/achievements.cpp src/gameboy/audio.cpp src/gameboy/cheats.cpp src/gameboy/game.cpp
    src/gameboy/input.cpp src/gameboy/libretro.cpp src/gameboy/options.cpp src/gameboy/sensors.cpp
    src/gameboy/video.cpp)
foreach(system IN ITEMS gbc gba)
    ravenemu_libretro_core(${system} ${system}_raven_core ${RAVENEMU_GAMEBOY_ADAPTER})
    string(TOUPPER "${system}" system_upper)
    target_compile_definitions(ravenemu_${system}_libretro PRIVATE RAVENEMU_LIBRETRO_${system_upper}=1)
endforeach()
# Not yet in the published archives (package.sh): the owner decides when.
ravenemu_libretro_core(nds nds_raven_core src/common/screen_layout.cpp src/nds/nds_libretro.cpp src/nds/options.cpp
    src/nds/screens.cpp)
ravenemu_libretro_core(n64 n64_raven_core src/n64/achievements.cpp src/n64/disk.cpp src/n64/game_paks.cpp src/n64/input.cpp src/n64/n64_libretro.cpp
    src/n64/options.cpp src/n64/voice.cpp)
ravenemu_libretro_core(n3ds n3ds_raven_core src/common/screen_layout.cpp src/n3ds/game_file.cpp src/n3ds/input.cpp src/n3ds/n3ds_libretro.cpp
    src/n3ds/options.cpp src/n3ds/save_memory.cpp src/n3ds/screens.cpp)

# The smoke test plays one scenario per console: a Game Boy game on RavenGBC as
# it comes, RavenGBC set to Game Boy Color hardware, a GBA game on RavenGBA.
if(BUILD_TESTING)
    foreach(scenario IN ITEMS gb gbc gba)
        if(scenario STREQUAL "gba")
            set(core ravenemu_gba_libretro)
        else()
            set(core ravenemu_gbc_libretro)
        endif()
        string(TOUPPER "${scenario}" scenario_upper)
        add_executable(libretro_smoke_${scenario} tests/smoke.cpp)
        target_include_directories(libretro_smoke_${scenario} PRIVATE
            include ${PROJECT_SOURCE_DIR}/cores/common/tests/support)
        target_compile_definitions(libretro_smoke_${scenario} PRIVATE
            SMOKE_${scenario_upper}=1 SMOKE_SCENARIO="${scenario}" RAVENEMU_VERSION="${PROJECT_VERSION}")
        # The smoke test only links the shared core, whose private C++20
        # requirement does not propagate; MSVC would otherwise build it as C++14.
        target_compile_features(libretro_smoke_${scenario} PRIVATE cxx_std_20)
        target_link_libraries(libretro_smoke_${scenario} PRIVATE ${core})
        add_test(NAME libretro_smoke_${scenario} COMMAND libretro_smoke_${scenario})
    endforeach()
    # RavenNDS screen layouts, without the engine: image and touch area.
    add_executable(libretro_nds_screens_tests tests/nds_screens_test.cpp src/nds/screens.cpp)
    target_include_directories(libretro_nds_screens_tests PRIVATE include src ${PROJECT_SOURCE_DIR}/cores/common/tests/support)
    target_compile_features(libretro_nds_screens_tests PRIVATE cxx_std_20)
    target_compile_options(libretro_nds_screens_tests PRIVATE ${RAVENEMU_WARNING_OPTIONS})
    add_test(NAME libretro_nds_screens COMMAND libretro_nds_screens_tests)
    # Raven3DS screen layouts, the same way.
    add_executable(libretro_n3ds_screens_tests tests/n3ds_screens_test.cpp src/n3ds/screens.cpp)
    target_include_directories(libretro_n3ds_screens_tests PRIVATE include src ${PROJECT_SOURCE_DIR}/cores/common/tests/support)
    target_compile_features(libretro_n3ds_screens_tests PRIVATE cxx_std_20)
    target_compile_options(libretro_n3ds_screens_tests PRIVATE ${RAVENEMU_WARNING_OPTIONS})
    add_test(NAME libretro_n3ds_screens COMMAND libretro_n3ds_screens_tests)
    # RavenNDS, on a ROM written for the test: image, sound, buttons, touch
    # screen, options, cartridge save and states, through the Libretro
    # interface alone.
    add_executable(libretro_smoke_nds tests/nds_smoke.cpp)
    target_include_directories(libretro_smoke_nds PRIVATE include ${PROJECT_SOURCE_DIR}/cores/common/tests/support)
    target_compile_definitions(libretro_smoke_nds PRIVATE RAVENEMU_VERSION="${PROJECT_VERSION}")
    target_compile_features(libretro_smoke_nds PRIVATE cxx_std_20)
    target_link_libraries(libretro_smoke_nds PRIVATE ravenemu_nds_libretro)
    add_test(NAME libretro_smoke_nds COMMAND libretro_smoke_nds)
    # RavenN64, on cartridges written for the tests, the same way: alone, then
    # with Game Boy cartridges in its Transfer Paks, with a microphone, then
    # with a disk.
    foreach(scenario IN ITEMS "" _transfer _voice _disk)
        set(test libretro_smoke_n64${scenario})
        add_executable(${test} tests/n64${scenario}_smoke.cpp)
        target_include_directories(${test} PRIVATE include
            ${PROJECT_SOURCE_DIR}/cores/common/tests/support ${PROJECT_SOURCE_DIR}/cores/n64/tests)
        target_compile_definitions(${test} PRIVATE RAVENEMU_VERSION="${PROJECT_VERSION}")
        target_compile_features(${test} PRIVATE cxx_std_20)
        target_link_libraries(${test} PRIVATE ravenemu_n64_libretro)
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
    # Raven3DS, on a program written for the test, the same way.
    add_executable(libretro_smoke_n3ds tests/n3ds_smoke.cpp)
    target_include_directories(libretro_smoke_n3ds PRIVATE include ${PROJECT_SOURCE_DIR}/cores/common/tests/support)
    target_compile_definitions(libretro_smoke_n3ds PRIVATE RAVENEMU_VERSION="${PROJECT_VERSION}")
    target_compile_features(libretro_smoke_n3ds PRIVATE cxx_std_20)
    target_link_libraries(libretro_smoke_n3ds PRIVATE ravenemu_n3ds_libretro)
    add_test(NAME libretro_smoke_n3ds COMMAND libretro_smoke_n3ds)
endif()
