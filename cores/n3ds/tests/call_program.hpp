#pragma once

#include "cartridge/program.hpp"
#include "kernel/kernel.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

// Programme d'essai : chaque fil exécute une liste d'appels système écrite par le
// test, et garde les registres rendus par chacun.
namespace ravenemu::n3ds::testing {

struct Call {
    std::uint32_t number;
    std::array<std::uint32_t, 8> registers{};  // r0 à r7 à l'appel
};

namespace call {
inline constexpr std::uint32_t code = 0x0010'0000;
inline constexpr std::uint32_t entry = code + 4;     // des fils créés par le test ; r0 = leur liste
inline constexpr std::uint32_t lists = 0x0011'0000;
inline constexpr std::uint32_t list_size = 0x800;    // 32 appels
inline constexpr std::uint32_t call_size = 64;
inline constexpr std::uint32_t results = 36;         // place de r0 à r5 dans un appel
inline constexpr std::uint32_t list_count = 7;
inline constexpr std::uint32_t scratch = lists + list_count * list_size;  // 2 Kio pour les données du test
inline constexpr std::uint32_t letters = scratch + 0x700;                 // « ABC… »

[[nodiscard]] constexpr std::uint32_t list(std::uint32_t index) noexcept { return lists + index * list_size; }
// Écrit une lettre au journal.
[[nodiscard]] constexpr Call print(char letter) noexcept {
    return {0x3d, {letters + static_cast<std::uint32_t>(letter), 1}};
}
[[nodiscard]] constexpr Call sleep(std::uint32_t nanoseconds) noexcept { return {0x0a, {nanoseconds, 0}}; }
inline constexpr Call exit_thread{0x09};
} // namespace call

using CallList = std::vector<Call>;

// Le fil principal suit la première liste. Chacune finit par la fin de son fil.
inline Program make_call_program(std::initializer_list<CallList> lists) {
    constexpr std::array caller{
        0xe3a0'0811U,  // mov r0, #0x110000     entrée du fil principal
        0xe1a0'b000U,  // mov r11, r0           entrée des autres
        0xe59b'c000U,  // ldr r12, [r11]
        0xe28f'901cU,  // adr r9, appels
        0xe089'918cU,  // add r9, r9, r12, lsl #3
        0xe28b'a004U,  // add r10, r11, #4
        0xe89a'00ffU,  // ldm r10, {r0-r7}
        0xe12f'ff39U,  // blx r9
        0xe28b'a024U,  // add r10, r11, #36
        0xe88a'003fU,  // stm r10, {r0-r5}
        0xe28b'b040U,  // add r11, r11, #64
        0xeaff'fff5U,  // b ldr
    };
    std::vector<std::uint32_t> code(caller.begin(), caller.end());
    for (std::uint32_t number = 0; number < 0x80; ++number) {
        code.push_back(0xef00'0000U | number);  // svc #numéro
        code.push_back(0xe12f'ff1eU);           // bx lr
    }
    std::vector<std::uint32_t> data(4 * page_size / 4U);
    std::size_t position = 0;
    for (const auto& calls : lists) {
        auto word = position++ * call::list_size / 4U;
        auto whole = calls;
        whole.push_back(call::exit_thread);
        for (const auto& [number, registers] : whole) {
            data[word] = number;
            std::copy(registers.begin(), registers.end(), data.begin() + static_cast<std::ptrdiff_t>(word) + 1);
            word += call::call_size / 4U;
        }
    }
    const auto bytes = [](const std::vector<std::uint32_t>& words) {
        std::vector<std::uint8_t> output(words.size() * 4U);
        std::memcpy(output.data(), words.data(), output.size());
        return output;
    };
    Program program;
    program.title = "essai";
    program.code = {call::code, page_size, bytes(code)};
    program.data = {call::lists, 4 * page_size, bytes(data)};
    for (std::uint32_t character = 0; character < 0x80; ++character)
        program.data.bytes[call::letters - call::lists + character] = static_cast<std::uint8_t>(character);
    program.read_only.address = call::code + page_size;
    program.stack_size = page_size;
    program.application_memory = 64U << 20U;
    program.priority = 0x30;
    return program;
}

// Registre rendu par un appel, une fois le programme exécuté.
inline std::uint32_t returned(Kernel& kernel, std::uint32_t list, std::uint32_t index, std::uint32_t reg) {
    return kernel.memory.space().read<std::uint32_t>(call::list(list) + index * call::call_size + call::results + reg * 4U);
}

} // namespace ravenemu::n3ds::testing
