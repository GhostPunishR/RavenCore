# Cœur Nintendo DS, en construction : pas encore d'API publique ni
# d'installation ; son cœur Libretro, RavenNDS (libretro/src/nds/nds_libretro.cpp),
# inclut ses en-têtes internes. Ses deux processeurs viennent du CPU ARM commun.
add_library(nds_raven_core STATIC
    src/cartridge/game_card.cpp
    src/cheats/action_replay.cpp
    src/cartridge/header.cpp
    src/cartridge/save_memory.cpp
    src/ppu/affine_background.cpp
    src/ppu/compositor.cpp
    src/ppu/geometry/clipper.cpp
    src/ppu/geometry/geometry_engine.cpp
    src/ppu/geometry/lighting.cpp
    src/ppu/geometry/matrix_unit.cpp
    src/ppu/geometry/polygon_assembler.cpp
    src/ppu/engine2d.cpp
    src/ppu/line_thread.cpp
    src/ppu/object_renderer.cpp
    src/ppu/display_capture.cpp
    src/ppu/raster/anti_aliasing.cpp
    src/ppu/raster/edge_marking.cpp
    src/ppu/raster/fog.cpp
    src/ppu/raster/polygon_outline.cpp
    src/ppu/raster/polygon_painter.cpp
    src/ppu/raster/rasterizer.cpp
    src/ppu/raster/renderer.cpp
    src/ppu/raster/render_thread.cpp
    src/ppu/raster/span_points.cpp
    src/ppu/raster/texture_row.cpp
    src/ppu/raster/texture_sampler.cpp
    src/machine/direct_boot.cpp
    src/machine/machine.cpp
    src/machine/machine_state.cpp
    src/memory/bus7.cpp
    src/memory/bus9.cpp
    src/memory/io7.cpp
    src/memory/io9.cpp
    src/rtc/real_time_clock.cpp
    src/apu/capture_unit.cpp
    src/apu/sound.cpp
    src/apu/sound_channel.cpp
    src/spi/firmware_image.cpp
    src/spi/spi_bus.cpp
    src/wifi/wifi.cpp
)
target_include_directories(nds_raven_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
target_link_libraries(nds_raven_core PUBLIC ravenemu_arm ravenemu_common)
set_target_properties(nds_raven_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(BUILD_TESTING)
    # Composants pris un à un : IPC, maths, timers, balayage, CP15, mémoire, en-tête.
    add_executable(nds_raven_hardware_tests tests/nds_hardware_test.cpp)
    target_include_directories(nds_raven_hardware_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_hardware_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_hardware COMMAND nds_raven_hardware_tests)

    # Puce de sauvegarde de la cartouche : commandes, protection, détection du type.
    add_executable(nds_raven_save_memory_tests tests/nds_save_memory_test.cpp)
    target_include_directories(nds_raven_save_memory_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_save_memory_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_save_memory COMMAND nds_raven_save_memory_tests)

    # Puce infrarouge des cartouches en « I » : commandes, sauvegarde derrière elle, états.
    add_executable(nds_raven_cartridge_infrared_port_tests tests/nds_cartridge_infrared_port_test.cpp)
    target_include_directories(nds_raven_cartridge_infrared_port_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_cartridge_infrared_port_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_cartridge_infrared_port COMMAND nds_raven_cartridge_infrared_port_tests)

    # Machine complète : une ROM écrite pour le test, démarrée directement.
    add_executable(nds_raven_machine_tests tests/nds_machine_test.cpp)
    target_include_directories(nds_raven_machine_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_machine_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_machine COMMAND nds_raven_machine_tests)

    # Codes Action Replay DS : lecture, chaque type de code, mémoire de l'ARM7.
    add_executable(nds_raven_cheats_tests tests/nds_cheats_test.cpp)
    target_include_directories(nds_raven_cheats_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_cheats_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_cheats COMMAND nds_raven_cheats_tests)

    # Instant des IRQ : avant l'instruction suivante, en cours de tranche.
    add_executable(nds_raven_interrupt_tests tests/nds_interrupt_test.cpp)
    target_include_directories(nds_raven_interrupt_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_interrupt_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_interrupt COMMAND nds_raven_interrupt_tests)

    # Veille : HALTCNT, Sleep et CustomHalt, réveil, horloge, état.
    add_executable(nds_raven_sleep_tests tests/nds_sleep_test.cpp)
    target_include_directories(nds_raven_sleep_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_sleep_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_sleep COMMAND nds_raven_sleep_tests)

    # Rendu 3D sur un fil : images et états identiques avec ou sans le fil.
    add_executable(nds_raven_render_thread_tests tests/nds_render_thread_test.cpp)
    target_include_directories(nds_raven_render_thread_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_render_thread_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_render_thread COMMAND nds_raven_render_thread_tests)

    # Lignes et rendus 3D réutilisés : images et états identiques à ceux d'une
    # machine qui redessine tout.
    add_executable(nds_raven_drawn_lines_tests tests/nds_drawn_lines_test.cpp)
    target_include_directories(nds_raven_drawn_lines_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_drawn_lines_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_drawn_lines COMMAND nds_raven_drawn_lines_tests)

    # Bus de l'ARM9 : mots en bloc, et code qui suit la carte mémoire.
    add_executable(nds_raven_direct_access_tests tests/nds_direct_access_test.cpp)
    target_include_directories(nds_raven_direct_access_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_direct_access_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_direct_access COMMAND nds_raven_direct_access_tests)

    # Horloge temps réel, pilotée bit par bit.
    add_executable(nds_raven_rtc_tests tests/nds_rtc_test.cpp)
    target_include_directories(nds_raven_rtc_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_rtc_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_rtc COMMAND nds_raven_rtc_tests)

    # Son : canaux, formats et mixeur, sur une mémoire de test.
    add_executable(nds_raven_sound_tests tests/nds_sound_test.cpp)
    target_include_directories(nds_raven_sound_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_sound_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_sound COMMAND nds_raven_sound_tests)

    # Moteur de géométrie de la 3D : matrices, piles, FIFO, GXSTAT.
    add_executable(nds_raven_geometry_tests tests/nds_geometry_test.cpp)
    target_include_directories(nds_raven_geometry_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_geometry_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_geometry COMMAND nds_raven_geometry_tests)

    # Des sommets aux polygones : découpage, faces, viewport, RAM des polygones.
    add_executable(nds_raven_polygons_tests tests/nds_polygon_test.cpp)
    target_include_directories(nds_raven_polygons_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_polygons_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_polygons COMMAND nds_raven_polygons_tests)

    # Éclairage : NORMAL, matériaux, lumières, brillance.
    add_executable(nds_raven_lighting_tests tests/nds_lighting_test.cpp)
    target_include_directories(nds_raven_lighting_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_lighting_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_lighting COMMAND nds_raven_lighting_tests)

    # Rendu 3D : remplissage, profondeur, translucides, plan arrière.
    add_executable(nds_raven_render_tests tests/nds_render_test.cpp)
    target_include_directories(nds_raven_render_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_render_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_render COMMAND nds_raven_render_tests)
    # Segments et fils de fer : pentes des bords.
    add_executable(nds_raven_edge_slope_tests tests/nds_edge_slope_test.cpp)
    target_include_directories(nds_raven_edge_slope_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_edge_slope_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_edge_slope COMMAND nds_raven_edge_slope_tests)
    # Remplissage : points de chaque ligne d'un polygone.
    add_executable(nds_raven_polygon_fill_tests tests/nds_polygon_fill_test.cpp)
    target_include_directories(nds_raven_polygon_fill_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_polygon_fill_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_polygon_fill COMMAND nds_raven_polygon_fill_tests)
    add_executable(nds_raven_texture_tests tests/nds_texture_test.cpp)
    target_include_directories(nds_raven_texture_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_texture_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_texture COMMAND nds_raven_texture_tests)
    add_executable(nds_raven_shadow_tests tests/nds_shadow_test.cpp)
    target_include_directories(nds_raven_shadow_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_shadow_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_shadow COMMAND nds_raven_shadow_tests)
    add_executable(nds_raven_edge_marking_tests tests/nds_edge_marking_test.cpp)
    target_include_directories(nds_raven_edge_marking_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_edge_marking_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_edge_marking COMMAND nds_raven_edge_marking_tests)
    add_executable(nds_raven_anti_aliasing_tests tests/nds_anti_aliasing_test.cpp)
    target_include_directories(nds_raven_anti_aliasing_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_anti_aliasing_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_anti_aliasing COMMAND nds_raven_anti_aliasing_tests)
    add_executable(nds_raven_fog_tests tests/nds_fog_test.cpp)
    target_include_directories(nds_raven_fog_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_fog_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_fog COMMAND nds_raven_fog_tests)
    add_executable(nds_raven_display_capture_tests tests/nds_display_capture_test.cpp)
    target_include_directories(nds_raven_display_capture_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_display_capture_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_display_capture COMMAND nds_raven_display_capture_tests)
    add_executable(nds_raven_state_tests tests/nds_state_test.cpp)
    target_include_directories(nds_raven_state_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_state_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_state COMMAND nds_raven_state_tests)
    add_executable(nds_raven_wifi_tests tests/nds_wifi_test.cpp)
    target_include_directories(nds_raven_wifi_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_wifi_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_wifi COMMAND nds_raven_wifi_tests)
    # États corrompus : refusés, ou acceptés puis exécutés sans incident.
    add_executable(nds_raven_state_mutation_tests tests/nds_state_mutation_test.cpp)
    target_include_directories(nds_raven_state_mutation_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
    target_link_libraries(nds_raven_state_mutation_tests PRIVATE nds_raven_core)
    add_test(NAME nds_raven_state_mutation COMMAND nds_raven_state_mutation_tests)
endif()

# Homebrew de démonstration, écrit pour RavenCore : il faut Clang et ld.lld
# (cibles ARM), d'où une option, activée par la CI Linux.
option(RAVENEMU_NDS_HOMEBREW "Construire et tester le homebrew de démonstration du cœur NDS (Clang et ld.lld)" OFF)
if(RAVENEMU_NDS_HOMEBREW)
    # nds_make_rom, construit avec le projet, assemble les ROM pendant la
    # construction, et les tests les jouent : les binaires de la cible doivent
    # tourner sur l'hôte. Le job Linux natif de la CI active l'option.
    if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR)
        message(FATAL_ERROR "RAVENEMU_NDS_HOMEBREW : en compilation croisée, nds_make_rom ne peut pas "
                            "s'exécuter sur l'hôte. Désactivez l'option, ou donnez CMAKE_CROSSCOMPILING_EMULATOR.")
    endif()
    add_subdirectory(homebrew)
endif()
