#include "n64/achievements.hpp"

#include "common/frontend.hpp"

#include <array>
#include <cstring>
#include <span>

namespace ravenemu::libretro {

void N64AchievementMemory::declare(n64::Rdram& ram) {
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
void N64AchievementMemory::refresh(n64::Rdram& ram) noexcept {
    ram.visit_changes([this](std::size_t address, std::span<const std::uint8_t> bytes) {
        std::array<std::uint32_t, n64::DrawingClaims::block_size / sizeof(std::uint32_t)> words;
        std::memcpy(words.data(), bytes.data(), sizeof words);
        for (auto& word : words) word = (word >> 24U) | ((word >> 8U) & 0xFF00U) | ((word << 8U) & 0xFF0000U) | (word << 24U);
        std::memcpy(copy_.data() + address / sizeof(std::uint32_t), words.data(), sizeof words);
    });
}

} // namespace ravenemu::libretro
