#pragma once

#include "memory/rdram_cells.hpp"
#include "ppu/raster/command_decoder.hpp"
#include "ppu/raster/rasterizer.hpp"
#include "ppu/raster/render_state.hpp"
#include "ppu/raster/texture_memory.hpp"

#include <cstdint>

// Exécute les commandes du RDP, une par une : réglages, chargements de
// textures et tracés.
namespace ravenemu::n64 {

class CommandProcessor {
public:
    explicit CommandProcessor(RdramCells& ram) noexcept : ram_(ram), rasterizer_(ram, textures_, state_) {}

    // D'une figure, ne trace que ces lignes.
    void execute(CommandWords command, Rows rows = Rows::all) noexcept;
    [[nodiscard]] const RenderState& state() const noexcept { return state_; }

    void copy_state(const CommandProcessor& other) noexcept {
        state_ = other.state_;
        textures_ = other.textures_;
        rasterizer_.copy_state(other.rasterizer_);
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(state_, textures_, rasterizer_); }

private:
    void load(std::uint64_t word) noexcept;

    RdramCells& ram_;
    RenderState state_;
    TextureMemory textures_;
    Rasterizer rasterizer_;
};

} // namespace ravenemu::n64
