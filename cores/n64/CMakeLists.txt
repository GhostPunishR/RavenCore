# Cœur Nintendo 64, en construction : pas encore d'API publique ni
# d'installation. Son processeur, un MIPS, lui est propre.
add_library(n64_raven_core STATIC
    src/apu/audio_interface.cpp
    src/apu/audio_output.cpp
    src/cartridge/boot_chip.cpp
    src/cartridge/flash.cpp
    src/cartridge/real_time_clock.cpp
    src/cartridge/rom.cpp
    src/cartridge/save_data.cpp
    src/cartridge/save_memory.cpp
    src/cartridge/save_type.cpp
    src/cheats/gameshark.cpp
    src/cpu/coprocessors.cpp
    src/cpu/cpu.cpp
    src/cpu/float_unit.cpp
    src/cpu/integer_unit.cpp
    src/cpu/interpreter.cpp
    src/cpu/memory_unit.cpp
    src/cpu/quick_run.cpp
    src/cpu/system_control.cpp
    src/cpu/tlb.cpp
    src/disk/buffer_manager.cpp
    src/disk/disk.cpp
    src/disk/disk_drive.cpp
    src/disk/disk_geometry.cpp
    src/disk/drive_clock.cpp
    src/disk/drive_firmware.cpp
    src/dma/peripheral_interface.cpp
    src/machine/direct_boot.cpp
    src/machine/machine.cpp
    src/machine/machine_state.cpp
    src/memory/bus.cpp
    src/ppu/display_processor.cpp
    src/ppu/drawing_partition.cpp
    src/ppu/drawing_threads.cpp
    src/ppu/raster/blender.cpp
    src/ppu/raster/color_combiner.cpp
    src/ppu/raster/color_image.cpp
    src/ppu/raster/command_decoder.cpp
    src/ppu/raster/command_processor.cpp
    src/ppu/raster/copy_painter.cpp
    src/ppu/raster/depth_unit.cpp
    src/ppu/raster/drawing_forecast.cpp
    src/ppu/raster/edge_walker.cpp
    src/ppu/raster/rasterizer.cpp
    src/ppu/raster/texel_reader.cpp
    src/ppu/raster/texture_coordinates.cpp
    src/ppu/raster/texture_memory.cpp
    src/ppu/raster/texture_unit.cpp
    src/ppu/video_interface.cpp
    src/rsp/scalar_unit.cpp
    src/rsp/signal_processor.cpp
    src/rsp/vector_arithmetic.cpp
    src/rsp/vector_divide.cpp
    src/rsp/vector_multiply.cpp
    src/rsp/vector_select.cpp
    src/rsp/vector_unit.cpp
    src/serial/controller_pak.cpp
    src/serial/controller_port.cpp
    src/serial/peripheral_chip.cpp
    src/serial/serial_interface.cpp
    src/serial/transfer_pak.cpp
    src/serial/voice_unit.cpp
    src/voice/heard_speech.cpp
    src/voice/kana.cpp
    src/voice/phone.cpp
    src/voice/sound_codes.cpp
    src/voice/speech_analyzer.cpp
    src/voice/speech_recorder.cpp
    src/voice/spelling.cpp
    src/voice/word_matcher.cpp
)
target_include_directories(n64_raven_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
# Le Transfer Pak lit de vraies cartouches Game Boy : celles du cœur GB/GBC.
target_link_libraries(n64_raven_core PUBLIC ravenemu_common gbc_raven_core)
set_target_properties(n64_raven_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    # Le calcul flottant retrouve l'erreur d'arrondi de l'hôte : une opération
    # fusionnée par le compilateur la fausserait.
    target_compile_options(n64_raven_core PRIVATE -ffp-contract=off)
endif()

if(BUILD_TESTING)
    # Un exécutable par composant, sur des programmes écrits dans les tests :
    # processeur, TLB, flottants, mémoire et interfaces, console assemblée, RSP,
    # RDP, sauvegardes, accessoires des manettes, son, états instantanés.
    foreach(component cpu quick_run tlb float memory machine signal vector vector_memory display drawing raster texture save accessory audio state cheat clock transfer_pak voice voice_unit disk disk_drive)
        add_executable(n64_raven_${component}_tests tests/n64_${component}_test.cpp)
        target_include_directories(n64_raven_${component}_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
        target_link_libraries(n64_raven_${component}_tests PRIVATE n64_raven_core)
        add_test(NAME n64_raven_${component} COMMAND n64_raven_${component}_tests)
    endforeach()
endif()
