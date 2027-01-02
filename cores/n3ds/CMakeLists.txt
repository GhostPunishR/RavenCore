# Cœur Nintendo 3DS, en construction : pas encore d'API publique ni
# d'installation. « n3ds » se lit « Nintendo 3DS », comme « nds » Nintendo DS.
add_library(n3ds_raven_core STATIC
    src/applets/canvas.cpp
    src/applets/error_message.cpp
    src/applets/keyboard_layout.cpp
    src/applets/message_box.cpp
    src/applets/mii_data.cpp
    src/applets/mii_selector.cpp
    src/applets/software_keyboard.cpp
    src/apu/capture_unit.cpp
    src/apu/direct_channel.cpp
    src/apu/direct_mixer.cpp
    src/apu/sample_queue.cpp
    src/apu/sound_processor.cpp
    src/apu/voice.cpp
    src/cartridge/code_compression.cpp
    src/cartridge/exefs.cpp
    src/cartridge/file_view.cpp
    src/cartridge/ncch.cpp
    src/cartridge/ncsd.cpp
    src/cartridge/program.cpp
    src/cartridge/romfs.cpp
    src/cartridge/threedsx.cpp
    src/cheats/action_replay.cpp
    src/cpu/float_unit.cpp
    src/cpu/processor.cpp
    src/cpu/recompiler/block_compiler.cpp
    src/cpu/recompiler/code_memory.cpp
    src/cpu/recompiler/compile_alu.cpp
    src/cpu/recompiler/compile_float.cpp
    src/cpu/recompiler/compile_media.cpp
    src/cpu/recompiler/compile_memory.cpp
    src/cpu/recompiler/float_cache.cpp
    src/cpu/recompiler/instruction.cpp
    src/cpu/recompiler/recompiler.cpp
    src/font/stroke_font.cpp
    src/font/system_font.cpp
    src/infrared/circle_pad_pro.cpp
    src/infrared/received_packets.cpp
    src/kernel/kernel.cpp
    src/kernel/process_memory.cpp
    src/kernel/system_calls.cpp
    src/kernel/system_pages.cpp
    src/kernel/thread.cpp
    src/machine/console.cpp
    src/machine/console_state.cpp
    src/memory/address_space.cpp
    src/memory/page_allocator.cpp
    src/modules/module_image.cpp
    src/modules/module_loader.cpp
    src/modules/relocation.cpp
    src/ppu/display.cpp
    src/ppu/geometry/clipper.cpp
    src/ppu/geometry/geometry_pipeline.cpp
    src/ppu/geometry/shader_batch.cpp
    src/ppu/geometry/shader_flow.cpp
    src/ppu/geometry/shader_instruction.cpp
    src/ppu/geometry/shader_port.cpp
    src/ppu/geometry/shader_unit.cpp
    src/ppu/geometry/vertex_loader.cpp
    src/ppu/graphics_processor.cpp
    src/ppu/image_transfer.cpp
    src/ppu/memory_fill.cpp
    src/ppu/yuv_converter.cpp
    src/ppu/raster/color_combiner.cpp
    src/ppu/raster/drawing_settings.cpp
    src/ppu/raster/drawing_threads.cpp
    src/ppu/raster/fog.cpp
    src/ppu/raster/fragment_lighting.cpp
    src/ppu/raster/frame_buffer.cpp
    src/ppu/raster/painter.cpp
    src/ppu/raster/procedural_texture.cpp
    src/ppu/raster/rasterizer.cpp
    src/ppu/raster/shadow_map.cpp
    src/ppu/raster/texture_cache.cpp
    src/ppu/raster/texture_decoder.cpp
    src/ppu/raster/texture_unit.cpp
    src/ppu/raster/triangle.cpp
    src/services/accessory_service.cpp
    src/services/account_service.cpp
    src/services/applet_service.cpp
    src/services/background_download_service.cpp
    src/services/backlight_service.cpp
    src/services/camera_service.cpp
    src/services/config_service.cpp
    src/services/connection_service.cpp
    src/services/direct_sound_service.cpp
    src/services/error_service.cpp
    src/services/file_service.cpp
    src/services/file_session.cpp
    src/services/folder_session.cpp
    src/services/friends_service.cpp
    src/services/graphics_service.cpp
    src/services/http_service.cpp
    src/services/infrared_service.cpp
    src/services/input_service.cpp
    src/services/jump_commands.cpp
    src/services/local_wireless_service.cpp
    src/services/microphone_service.cpp
    src/services/module_service.cpp
    src/services/network_daemon_service.cpp
    src/services/news_service.cpp
    src/services/nfc_service.cpp
    src/services/path_argument.cpp
    src/services/power_service.cpp
    src/services/request.cpp
    src/services/save_commands.cpp
    src/services/secure_connection_service.cpp
    src/services/security_service.cpp
    src/services/service_manager.cpp
    src/services/socket_service.cpp
    src/services/sound_service.cpp
    src/services/street_pass_service.cpp
    src/services/title_service.cpp
    src/services/video_conversion_service.cpp
    src/storage/file_tree.cpp
    src/storage/storage.cpp
    src/storage/street_pass_boxes.cpp
)
target_include_directories(n3ds_raven_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
target_link_libraries(n3ds_raven_core PUBLIC ravenemu_common ravenemu_arm)
set_target_properties(n3ds_raven_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    # Les caractères de la police sont écrits tels quels dans les sources.
    target_compile_options(n3ds_raven_core PUBLIC /utf-8)
else()
    # Le calcul flottant retrouve l'erreur d'arrondi de l'hôte : une opération
    # fusionnée par le compilateur la fausserait.
    target_compile_options(n3ds_raven_core PRIVATE -ffp-contract=off)
    # Personne ne lit errno après une racine carrée : sans lui, elle se vectorise.
    target_compile_options(n3ds_raven_core PRIVATE -fno-math-errno)
endif()

if(BUILD_TESTING)
    # Un exécutable par composant, sur des données et des programmes écrits dans
    # les tests.
    foreach(component float memory cartridge kernel services display transfer shader shader_batch geometry raster texture lighting procedural storage files sound network microphone font applets video direct_sound offline camera assembler recompiler drawing state cheats modules shadows street_pass jump circle_pad)
        add_executable(n3ds_raven_${component}_tests tests/n3ds_${component}_test.cpp)
        target_include_directories(n3ds_raven_${component}_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/tests/support)
        target_link_libraries(n3ds_raven_${component}_tests PRIVATE n3ds_raven_core)
        add_test(NAME n3ds_raven_${component} COMMAND n3ds_raven_${component}_tests)
    endforeach()
endif()
