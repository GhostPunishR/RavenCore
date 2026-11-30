#pragma once

#include "gameboy/adapter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Carte mémoire pour RetroAchievements.
namespace ravenemu::libretro {

// RetroAchievements reads emulated memory through pointers that must stay valid
// for the whole session, but a reset or a state load replaces RavenCore's
// machine. The frontend therefore reads a copy of the RetroAchievements address
// space, laid out at the same offsets and refreshed after every frame, when
// achievements are evaluated. Writes to the copy reach nothing.
struct AchievementRegion {
    std::uint32_t address;  // offset in the RetroAchievements address space
    std::uint32_t size;
    std::size_t start;      // console address, as the frontend maps it
    std::uint64_t flags;
    bool every_frame;
};
#if defined(RAVENEMU_LIBRETRO_GBA)
constexpr std::size_t achievement_space = 0x58000;
constexpr std::array<AchievementRegion, 3> achievement_regions{{
    {0x00000, 0x08000, 0x0300'0000, RETRO_MEMDESC_SYSTEM_RAM, true},  // IWRAM
    {0x08000, 0x40000, 0x0200'0000, RETRO_MEMDESC_SYSTEM_RAM, true},  // EWRAM
    {0x48000, 0x10000, 0x0e00'0000, RETRO_MEMDESC_SAVE_RAM, true},    // save chip, 64 KiB at most
}};
#else
// Console addresses, plus the extra banks RetroAchievements places above
// 0xFFFF. Echo RAM maps onto WRAM. Both ROM windows are copied as the
// cartridge maps them, every frame: MBC1 in its second mode and MMM01 also
// switch the first one. A plain bank is one copy of 16 KiB.
constexpr std::size_t achievement_space = 0x34000;
constexpr std::array<AchievementRegion, 10> achievement_regions{{
    {0x00000, 0x04000, 0x00000, 0, true},                          // ROM, first window
    {0x04000, 0x04000, 0x04000, 0, true},                          // ROM, switchable bank
    {0x08000, 0x02000, 0x08000, RETRO_MEMDESC_VIDEO_RAM, true},    // VRAM
    {0x0a000, 0x02000, 0x0a000, RETRO_MEMDESC_SAVE_RAM, true},     // cartridge RAM, bank 0
    {0x0c000, 0x02000, 0x0c000, RETRO_MEMDESC_SYSTEM_RAM, true},   // WRAM, banks 0 and 1
    {0x0fe00, 0x000a0, 0x0fe00, RETRO_MEMDESC_VIDEO_RAM, true},    // OAM
    {0x0ff00, 0x00080, 0x0ff00, 0, true},                          // I/O registers, as the CPU reads them
    {0x0ff80, 0x00080, 0x0ff80, RETRO_MEMDESC_SYSTEM_RAM, true},   // HRAM, then IE
    {0x10000, 0x06000, 0x10000, RETRO_MEMDESC_SYSTEM_RAM, true},   // GBC WRAM, banks 2 to 7
    {0x16000, 0x1e000, 0x16000, RETRO_MEMDESC_SAVE_RAM, true},     // cartridge RAM, banks 1 to 15
}};
#endif
inline std::vector<std::uint8_t> achievement_ram;
// Bytes the loaded game exposes in each region: no cartridge RAM, a DMG
// without the GBC banks, a smaller save chip...
inline std::array<std::size_t, achievement_regions.size()> achievement_sizes{};

void refresh_achievement_memory(bool everything);
void declare_achievement_memory();

} // namespace ravenemu::libretro
