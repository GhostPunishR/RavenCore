#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/registers.hpp"

#include <cstdint>
#include <span>
#include <vector>

// Les deux écrans : lecture du tampon d'image que le programme leur a donné. Les
// écrans sont montés tournés : le tampon va de bas en haut, colonne après colonne.
namespace ravenemu::n3ds {

enum class Screen : std::uint8_t { top = 0, bottom = 1 };

inline constexpr std::uint32_t screen_height = 240;
[[nodiscard]] constexpr std::uint32_t screen_width(Screen screen) noexcept { return screen == Screen::top ? 400 : 320; }

// Registres d'un écran, à partir de leur début dans le processeur graphique.
namespace display_register {
inline constexpr std::uint32_t left_0 = 0x68;
inline constexpr std::uint32_t left_1 = 0x6c;
inline constexpr std::uint32_t format = 0x70;
inline constexpr std::uint32_t select = 0x78;
inline constexpr std::uint32_t stride = 0x90;
inline constexpr std::uint32_t right_0 = 0x94;
inline constexpr std::uint32_t right_1 = 0x98;
[[nodiscard]] constexpr std::uint32_t begin(Screen screen) noexcept { return screen == Screen::top ? 0x400 : 0x500; }
// Couleur unie imposée à l'écran, dans les registres LCD ; bit 24 : active.
[[nodiscard]] constexpr std::uint32_t forced_color(Screen screen) noexcept { return screen == Screen::top ? 0x204 : 0xa04; }
inline constexpr std::uint32_t forced = 1U << 24U;
} // namespace display_register

// Image de l'écran, ligne après ligne, en 0x00RRVVBB. Le relief n'est pas rendu :
// l'écran du haut montre l'image de l'œil gauche.
void read_screen(PhysicalMemory& memory, const VideoRegisters& registers, Screen screen, std::span<std::uint32_t> output);

} // namespace ravenemu::n3ds
