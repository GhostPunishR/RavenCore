#include "n64/achievements.hpp"

#include "common/frontend.hpp"

#include <array>
#include <cstring>

namespace ravenemu::libretro {

void N64AchievementMemory::declare(std::span<const std::uint8_t> ram) {
    copy_.assign(ram.size() / sizeof(std::uint32_t), 0);
    refresh(ram);
    retro_memory_descriptor memory{};
    memory.flags = RETRO_MEMDESC_SYSTEM_RAM;
    memory.ptr = copy_.data();
    memory.start = 0x8000'0000;
    memory.len = ram.size(); // 4 ou 8 Mio, des puissances de deux
    const retro_memory_map map{&memory, 1};
    env_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, const_cast<retro_memory_map*>(&map));
}

// Retourner chaque mot suffit, quel que soit l'ordre des octets de l'hôte. Par
// blocs de taille fixe, le compilateur en fait des instructions vectorielles.
void N64AchievementMemory::refresh(std::span<const std::uint8_t> ram) noexcept {
    constexpr std::size_t block = 16;
    using Words = std::array<std::uint32_t, block>;
    for (std::size_t start = 0; start + block <= copy_.size(); start += block) {
        Words words;
        std::memcpy(words.data(), ram.data() + start * sizeof(std::uint32_t), sizeof words);
        for (auto& word : words) word = (word >> 24U) | ((word >> 8U) & 0xFF00U) | ((word << 8U) & 0xFF0000U) | (word << 24U);
        std::memcpy(copy_.data() + start, words.data(), sizeof words);
    }
}

} // namespace ravenemu::libretro
