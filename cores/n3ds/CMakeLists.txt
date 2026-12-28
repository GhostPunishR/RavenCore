# Cœur Nintendo 3DS, en construction : pas encore d'API publique ni
# d'installation. « n3ds » se lit « Nintendo 3DS », comme « nds » Nintendo DS.
add_library(n3ds_raven_core STATIC
    src/cartridge/code_compression.cpp
    src/cartridge/exefs.cpp
    src/cartridge/file_view.cpp
    src/cartridge/ncch.cpp
    src/cartridge/ncsd.cpp
    src/cartridge/program.cpp
    src/cartridge/romfs.cpp
    src/cartridge/threedsx.cpp
    src/cpu/float_unit.cpp
    src/kernel/kernel.cpp
    src/kernel/process_memory.cpp
    src/kernel/system_calls.cpp
    src/kernel/system_pages.cpp
    src/kernel/thread.cpp
    src/machine/console.cpp
    src/memory/address_space.cpp
    src/memory/page_allocator.cpp
    src/ppu/display.cpp
    src/ppu/image_transfer.cpp
    src/ppu/memory_fill.cpp
    src/services/applet_service.cpp
    src/services/config_service.cpp
    src/services/error_service.cpp
    src/services/file_service.cpp
    src/services/file_session.cpp
    src/services/graphics_service.cpp
    src/services/input_service.cpp
    src/services/network_daemon_service.cpp
    src/services/power_service.cpp
    src/services/request.cpp
    src/services/service_manager.cpp
)
target_include_directories(n3ds_raven_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
target_link_libraries(n3ds_raven_core PUBLIC ravenemu_common ravenemu_arm)
set_target_properties(n3ds_raven_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    # Le calcul flottant retrouve l'erreur d'arrondi de l'hôte : une opération
    # fusionnée par le compilateur la fausserait.
    target_compile_options(n3ds_raven_core PRIVATE -ffp-contract=off)
endif()

if(BUILD_TESTING)
    # Un exécutable par composant, sur des données et des programmes écrits dans
    # les tests.
    foreach(component float memory cartridge kernel services display transfer)
        add_executable(n3ds_raven_${component}_tests tests/n3ds_${component}_test.cpp)
        target_include_directories(n3ds_raven_${component}_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
        target_link_libraries(n3ds_raven_${component}_tests PRIVATE n3ds_raven_core)
        add_test(NAME n3ds_raven_${component} COMMAND n3ds_raven_${component}_tests)
    endforeach()
endif()
