# Cœur Nintendo 64, en construction : pas encore d'API publique, d'installation
# ni de cœur Libretro. Son processeur, un MIPS, lui est propre.
add_library(n64_raven_core STATIC
    src/apu/audio_interface.cpp
    src/cartridge/boot_chip.cpp
    src/cartridge/rom.cpp
    src/cpu/coprocessors.cpp
    src/cpu/cpu.cpp
    src/cpu/float_unit.cpp
    src/cpu/integer_unit.cpp
    src/cpu/interpreter.cpp
    src/cpu/memory_unit.cpp
    src/cpu/system_control.cpp
    src/cpu/tlb.cpp
    src/dma/peripheral_interface.cpp
    src/machine/direct_boot.cpp
    src/machine/machine.cpp
    src/memory/bus.cpp
    src/ppu/video_interface.cpp
    src/rsp/signal_processor.cpp
    src/serial/peripheral_chip.cpp
    src/serial/serial_interface.cpp
)
target_include_directories(n64_raven_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
target_link_libraries(n64_raven_core PUBLIC ravenemu_common)
set_target_properties(n64_raven_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    # Le calcul flottant retrouve l'erreur d'arrondi de l'hôte : une opération
    # fusionnée par le compilateur la fausserait.
    target_compile_options(n64_raven_core PRIVATE -ffp-contract=off)
endif()

if(BUILD_TESTING)
    # Un exécutable par composant, sur des programmes écrits dans les tests :
    # processeur, TLB, flottants, mémoire et interfaces, console assemblée.
    foreach(component cpu tlb float memory machine)
        add_executable(n64_raven_${component}_tests tests/n64_${component}_test.cpp)
        target_include_directories(n64_raven_${component}_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
        target_link_libraries(n64_raven_${component}_tests PRIVATE n64_raven_core)
        add_test(NAME n64_raven_${component} COMMAND n64_raven_${component}_tests)
    endforeach()
endif()
