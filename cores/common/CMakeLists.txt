add_library(ravenemu_common STATIC
    src/action_replay.cpp
    src/cheats.cpp
    src/core.cpp
    src/remote_link.cpp
    src/sha256.cpp
)
target_include_directories(ravenemu_common PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
# Le câble distant attend son partenaire sur un autre fil.
find_package(Threads REQUIRED)
target_link_libraries(ravenemu_common PUBLIC ravenemu_options Threads::Threads)
set_target_properties(ravenemu_common PROPERTIES POSITION_INDEPENDENT_CODE ON)

# CPU ARM commun (ARMv4T, ARMv5TE, ARMv6K), en en-têtes : `#include "arm/cpu.hpp"`.
# Le cœur NDS l'emploie pour ses deux processeurs, le cœur 3DS pour le sien.
add_library(ravenemu_arm INTERFACE)
target_include_directories(ravenemu_arm INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>)
target_link_libraries(ravenemu_arm INTERFACE ravenemu_options)

if(BUILD_TESTING)
    add_executable(ravenemu_common_tests tests/sha256_test.cpp)
    target_include_directories(ravenemu_common_tests PRIVATE tests/support)
    target_link_libraries(ravenemu_common_tests PRIVATE ravenemu_common)
    add_test(NAME ravenemu_common COMMAND ravenemu_common_tests)

    add_executable(ravenemu_binary_io_tests tests/binary_io_test.cpp)
    target_include_directories(ravenemu_binary_io_tests PRIVATE tests/support)
    target_link_libraries(ravenemu_binary_io_tests PRIVATE ravenemu_common)
    add_test(NAME ravenemu_binary_io COMMAND ravenemu_binary_io_tests)

    add_executable(ravenemu_state_archive_tests tests/state_archive_test.cpp)
    target_include_directories(ravenemu_state_archive_tests PRIVATE tests/support)
    target_link_libraries(ravenemu_state_archive_tests PRIVATE ravenemu_common)
    add_test(NAME ravenemu_state_archive COMMAND ravenemu_state_archive_tests)

    add_executable(ravenemu_cheat_tests tests/cheats_test.cpp)
    target_include_directories(ravenemu_cheat_tests PRIVATE tests/support)
    target_link_libraries(ravenemu_cheat_tests PRIVATE ravenemu_common)
    add_test(NAME ravenemu_cheats COMMAND ravenemu_cheat_tests)

    add_executable(ravenemu_action_replay_tests tests/action_replay_test.cpp)
    target_include_directories(ravenemu_action_replay_tests PRIVATE tests/support)
    target_link_libraries(ravenemu_action_replay_tests PRIVATE ravenemu_common)
    add_test(NAME ravenemu_action_replay COMMAND ravenemu_action_replay_tests)

    # Programmes ARM et Thumb assemblés par llvm-mc, exécutés sur une mémoire factice.
    add_executable(ravenemu_arm_cpu_tests tests/arm_cpu_test.cpp)
    target_include_directories(ravenemu_arm_cpu_tests PRIVATE tests/support)
    target_link_libraries(ravenemu_arm_cpu_tests PRIVATE ravenemu_arm)
    add_test(NAME ravenemu_arm_cpu COMMAND ravenemu_arm_cpu_tests)

    add_executable(ravenemu_arm_v6_tests tests/arm_v6_test.cpp)
    target_include_directories(ravenemu_arm_v6_tests PRIVATE tests/support)
    target_link_libraries(ravenemu_arm_v6_tests PRIVATE ravenemu_arm ravenemu_common)
    add_test(NAME ravenemu_arm_v6 COMMAND ravenemu_arm_v6_tests)
endif()
