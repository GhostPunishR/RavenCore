#pragma once

#include "memory/rdram.hpp"
#include "ppu/raster/primitive.hpp"
#include "ppu/raster/rasterizer.hpp"
#include "ppu/raster/render_state.hpp"
#include "ppu/raster/texture_memory.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

// Exécute les commandes du RDP, une par une : réglages, chargements de
// textures et tracés.
namespace ravenemu::n64 {

class CommandProcessor {
public:
    // La plus longue : un triangle avec couleur, texture et profondeur.
    static constexpr std::size_t longest = 22;

    explicit CommandProcessor(Rdram& ram) noexcept : ram_(ram), rasterizer_(ram, textures_, state_) {}

    // Longueur, en mots de 64 bits, de la commande qui commence par `word`.
    [[nodiscard]] static std::size_t length(std::uint64_t word) noexcept;
    // Attend la fin des tracés et prévient le processeur.
    [[nodiscard]] static constexpr bool is_full_sync(std::uint64_t word) noexcept { return ((word >> 56U) & 0x3FU) == 0x29U; }

    // Rend une estimation de sa durée, en cycles du RCP.
    std::uint32_t execute(std::span<const std::uint64_t> command) noexcept;

    template <class Archive>
    void serialize(Archive& archive) { archive(state_, textures_, rasterizer_); }

private:
    void set_color(unsigned code, std::uint32_t word) noexcept;
    void set_mode(unsigned code, std::uint64_t word) noexcept;
    void set_tile(std::uint64_t word) noexcept;
    void set_scissor(std::uint64_t word) noexcept;
    std::uint32_t load(unsigned code, std::uint64_t word) noexcept;
    std::uint32_t draw_triangle(std::span<const std::uint64_t> command) noexcept;
    std::uint32_t draw_rectangle(std::span<const std::uint64_t> command, bool textured, bool flipped) noexcept;
    [[nodiscard]] std::uint32_t drawing_time(std::uint32_t points) const noexcept;

    Rdram& ram_;
    RenderState state_;
    TextureMemory textures_;
    Rasterizer rasterizer_;
};

} // namespace ravenemu::n64
