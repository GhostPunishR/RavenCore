#include "ppu/raster/command_processor.hpp"

namespace ravenemu::n64 {

void CommandProcessor::execute(CommandWords command, Rows rows) noexcept {
    switch (command_kind(command[0])) {
    case CommandKind::triangle:
    case CommandKind::rectangle: {
        Primitive primitive = decode_edges(command, state_.modes.cycle_type);
        decode_gradients(command, primitive);
        rasterizer_.draw(primitive, rows);
        break;
    }
    case CommandKind::load: load(command[0]); break;
    case CommandKind::setting:
        apply_setting(state_, command[0]);
        rasterizer_.state_changed();
        break;
    }
}

void CommandProcessor::load(std::uint64_t word) noexcept {
    const TextureLoad area = decode_load(word);
    Tile& tile = state_.tiles[command_tile(word)];
    // Un chargement fixe aussi les bornes du descripteur.
    tile.s.low = area.s_low;
    tile.t.low = area.t_low;
    tile.s.high = area.s_high;
    tile.t.high = area.t_high;
    switch (load_kind(word)) {
    case LoadKind::tile: textures_.load_tile(ram_, state_.texture_image, tile, area); break;
    case LoadKind::block: textures_.load_block(ram_, state_.texture_image, tile, area); break;
    case LoadKind::palette: textures_.load_palette(ram_, state_.texture_image, tile, area); break;
    }
}

} // namespace ravenemu::n64
