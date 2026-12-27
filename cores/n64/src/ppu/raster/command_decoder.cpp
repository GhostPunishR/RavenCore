#include "ppu/raster/command_decoder.hpp"

#include <array>

namespace ravenemu::n64 {

namespace {

enum Command : unsigned {
    first_triangle = 0x08,
    last_triangle = 0x0F,
    texture_rectangle = 0x24,
    flipped_texture_rectangle = 0x25,
    set_key_green_blue = 0x2A,
    set_key_red = 0x2B,
    set_convert = 0x2C,
    set_scissor_box = 0x2D,
    set_primitive_depth = 0x2E,
    set_other_modes = 0x2F,
    load_palette = 0x30,
    set_tile_size = 0x32,
    load_block = 0x33,
    load_tile = 0x34,
    set_tile_descriptor = 0x35,
    fill_rectangle = 0x36,
    set_fill_color = 0x37,
    set_fog_color = 0x38,
    set_blend_color = 0x39,
    set_primitive_color = 0x3A,
    set_environment_color = 0x3B,
    set_combine = 0x3C,
    set_texture_image = 0x3D,
    set_depth_image = 0x3E,
    set_color_image = 0x3F,
};

// Bits du numéro d'un triangle : ce qui suit ses bords.
constexpr unsigned with_depth = 1;
constexpr unsigned with_texture = 2;
constexpr unsigned with_shade = 4;

[[nodiscard]] constexpr std::int32_t signed_bits(std::uint64_t word, unsigned lowest, unsigned count) noexcept {
    const std::uint32_t value = command_bits(word, lowest, count);
    const std::uint32_t sign = 1U << (count - 1U);
    return static_cast<std::int32_t>((value ^ sign) - sign);
}

[[nodiscard]] constexpr std::int32_t high_word(std::uint64_t word) noexcept { return static_cast<std::int32_t>(static_cast<std::uint32_t>(word >> 32U)); }
[[nodiscard]] constexpr std::int32_t low_word(std::uint64_t word) noexcept { return static_cast<std::int32_t>(static_cast<std::uint32_t>(word)); }

[[nodiscard]] constexpr ImageDescriptor decode_image(std::uint64_t word) noexcept {
    return {static_cast<TexelFormat>(command_bits(word, 53, 3)), static_cast<TexelSize>(command_bits(word, 51, 2)), command_bits(word, 32, 10) + 1U,
            command_bits(word, 0, 24)};
}

// Quatre grandeurs en huit mots : parties entières d'abord, puis fractions.
// Départ et variation vers la droite, puis le long du bord et vers le bas.
void read_gradients(std::span<const std::uint64_t> words, std::span<Gradient> gradients) noexcept {
    for (unsigned index = 0; index < gradients.size(); ++index) {
        const unsigned shift = 48U - 16U * index;
        const auto join = [&](unsigned word) {
            const std::uint32_t integer = command_bits(words[word], shift, 16);
            return static_cast<std::int32_t>((integer << 16U) | command_bits(words[word + 2U], shift, 16));
        };
        gradients[index] = {join(0), join(1), join(4), join(5)};
    }
}

void set_color(RenderState& state, unsigned code, std::uint32_t word) noexcept {
    switch (code) {
    case set_fill_color: state.fill_color = word; break;
    case set_fog_color: state.fog_color = RenderColor::from(word); break;
    case set_blend_color: state.blend_color = RenderColor::from(word); break;
    case set_primitive_color: state.primitive_color = RenderColor::from(word); break;
    default: state.environment_color = RenderColor::from(word); break;
    }
}

void set_tile(RenderState& state, std::uint64_t word) noexcept {
    Tile& tile = state.tiles[command_bits(word, 24, 3)];
    tile.format = static_cast<TexelFormat>(command_bits(word, 53, 3));
    tile.size = static_cast<TexelSize>(command_bits(word, 51, 2));
    tile.pitch = static_cast<std::uint16_t>(command_bits(word, 41, 9) * 8U);
    tile.address = static_cast<std::uint16_t>(command_bits(word, 32, 9) * 8U);
    tile.palette = static_cast<std::uint8_t>(command_bits(word, 20, 4));
    const auto set_axis = [word](TileAxis& axis, unsigned lowest) {
        axis.shift = static_cast<std::uint8_t>(command_bits(word, lowest, 4));
        axis.mask = static_cast<std::uint8_t>(command_bits(word, lowest + 4U, 4));
        axis.mirror = command_bit(word, lowest + 8U);
        axis.clamp = command_bit(word, lowest + 9U);
    };
    set_axis(tile.s, 0);
    set_axis(tile.t, 10);
}

void set_scissor(RenderState& state, std::uint64_t word) noexcept {
    const auto coordinate = [word](unsigned lowest) { return static_cast<std::int32_t>(command_bits(word, lowest, 12)); };
    state.scissor = {coordinate(44), coordinate(32), coordinate(12), coordinate(0), command_bit(word, 25), command_bit(word, 24)};
}

void set_mode(RenderState& state, unsigned code, std::uint64_t word) noexcept {
    const auto field = [word](unsigned lowest, unsigned count) { return command_bits(word, lowest, count); };
    const auto byte = [&field](unsigned lowest) { return static_cast<std::uint8_t>(field(lowest, 8)); };
    switch (code) {
    case set_other_modes: state.modes = RenderModes::decode(word); break;
    case set_combine: state.combine = decode_combine(word); break;
    case set_scissor_box: set_scissor(state, word); break;
    case set_primitive_depth:
        state.primitive_depth = static_cast<std::uint16_t>(field(16, 16));
        state.primitive_depth_step = static_cast<std::uint16_t>(field(0, 16));
        break;
    case set_key_red:
        state.key.width[0] = static_cast<std::uint16_t>(field(16, 12));
        state.key.center[0] = byte(8);
        state.key.scale[0] = byte(0);
        break;
    case set_key_green_blue:
        state.key.width[1] = static_cast<std::uint16_t>(field(44, 12));
        state.key.width[2] = static_cast<std::uint16_t>(field(32, 12));
        state.key.center[1] = byte(24);
        state.key.scale[1] = byte(16);
        state.key.center[2] = byte(8);
        state.key.scale[2] = byte(0);
        break;
    case set_convert:
        for (unsigned index = 0; index < 6; ++index) {
            const std::int32_t factor = signed_bits(word, 45U - 9U * index, 9);
            state.convert[index] = static_cast<std::int16_t>(index < 4 ? factor * 2 + 1 : factor);
        }
        break;
    case set_tile_size:
        state.tiles[field(24, 3)].s.low = static_cast<std::uint16_t>(field(44, 12));
        state.tiles[field(24, 3)].t.low = static_cast<std::uint16_t>(field(32, 12));
        state.tiles[field(24, 3)].s.high = static_cast<std::uint16_t>(field(12, 12));
        state.tiles[field(24, 3)].t.high = static_cast<std::uint16_t>(field(0, 12));
        break;
    case set_tile_descriptor: set_tile(state, word); break;
    case set_texture_image: state.texture_image = decode_image(word); break;
    case set_color_image:
        state.color_image = decode_image(word);
        // Le circuit veut une image alignée ; ici, un point n'est ainsi jamais
        // à cheval sur la fin de la mémoire.
        state.color_image.address &= ~7U;
        break;
    case set_depth_image: state.depth_image = field(0, 24); break;
    default: break;
    }
}

[[nodiscard]] unsigned command_code(std::uint64_t word) noexcept { return command_bits(word, 56, 6); }
[[nodiscard]] constexpr bool is_triangle(unsigned code) noexcept { return code >= first_triangle && code <= last_triangle; }

[[nodiscard]] Primitive triangle_edges(CommandWords command) noexcept {
    const std::uint64_t word = command[0];
    Primitive triangle;
    triangle.major_on_left = command_bit(word, 55);
    triangle.highest_level = static_cast<std::uint8_t>(command_bits(word, 51, 3));
    triangle.tile = static_cast<std::uint8_t>(command_bits(word, 48, 3));
    triangle.bottom = signed_bits(word, 32, 14);
    triangle.middle = signed_bits(word, 16, 14);
    triangle.top = signed_bits(word, 0, 14);
    triangle.lower = {high_word(command[1]), low_word(command[1])};
    triangle.major = {high_word(command[2]), low_word(command[2])};
    triangle.upper = {high_word(command[3]), low_word(command[3])};
    return triangle;
}

[[nodiscard]] Primitive rectangle_edges(std::uint64_t word, CycleType cycle_type) noexcept {
    Primitive rectangle;
    const auto edge = [word](unsigned lowest) { return static_cast<std::int32_t>(command_bits(word, lowest, 12)); };
    rectangle.lower.x = rectangle.upper.x = edge(44) << 14;
    rectangle.major.x = edge(12) << 14;
    rectangle.bottom = rectangle.middle = edge(32);
    rectangle.top = edge(0);
    // En copie et en remplissage, la dernière ligne est tracée en entier.
    if (cycle_type >= CycleType::copy) rectangle.bottom = rectangle.middle = rectangle.bottom | 3;
    if (command_code(word) != fill_rectangle) rectangle.tile = static_cast<std::uint8_t>(command_tile(word));
    return rectangle;
}

} // namespace

CommandKind command_kind(std::uint64_t word) noexcept {
    const unsigned code = command_code(word);
    if (is_triangle(code)) return CommandKind::triangle;
    switch (code) {
    case texture_rectangle:
    case flipped_texture_rectangle:
    case fill_rectangle: return CommandKind::rectangle;
    case load_palette:
    case load_block:
    case load_tile: return CommandKind::load;
    default: return CommandKind::setting;
    }
}

std::size_t command_length(std::uint64_t word) noexcept {
    const unsigned code = command_code(word);
    if (is_triangle(code)) {
        return 4U + ((code & with_shade) != 0 ? 8U : 0U) + ((code & with_texture) != 0 ? 8U : 0U) + ((code & with_depth) != 0 ? 2U : 0U);
    }
    return code == texture_rectangle || code == flipped_texture_rectangle ? 2U : 1U;
}

void apply_setting(RenderState& state, std::uint64_t word) noexcept {
    const unsigned code = command_code(word);
    switch (code) {
    case set_fill_color:
    case set_fog_color:
    case set_blend_color:
    case set_primitive_color:
    case set_environment_color: set_color(state, code, static_cast<std::uint32_t>(word)); break;
    default: break;
    }
    if (code == set_primitive_color) {
        state.minimum_level = static_cast<std::uint8_t>(command_bits(word, 40, 5));
        state.primitive_level = static_cast<std::uint8_t>(command_bits(word, 32, 8));
    }
    set_mode(state, code, word);
}

Primitive decode_edges(CommandWords command, CycleType cycle_type) noexcept {
    return is_triangle(command_code(command[0])) ? triangle_edges(command) : rectangle_edges(command[0], cycle_type);
}

void decode_gradients(CommandWords command, Primitive& primitive) noexcept {
    const unsigned code = command_code(command[0]);
    if (is_triangle(code)) {
        std::size_t at = 4;
        if ((code & with_shade) != 0) {
            read_gradients(command.subspan(at, 8), primitive.shade);
            at += 8;
        }
        if ((code & with_texture) != 0) {
            read_gradients(command.subspan(at, 8), primitive.texture);
            at += 8;
        }
        if ((code & with_depth) != 0) {
            primitive.depth = {high_word(command[at]), low_word(command[at]), high_word(command[at + 1U]), low_word(command[at + 1U])};
        }
    } else if (code != fill_rectangle) {
        const bool flipped = code == flipped_texture_rectangle;
        Gradient& s = primitive.texture[0];
        Gradient& t = primitive.texture[1];
        s.start = signed_bits(command[1], 48, 16) * 0x10000;
        t.start = signed_bits(command[1], 32, 16) * 0x10000;
        const std::int32_t s_step = signed_bits(command[1], 16, 16) * 0x800;
        const std::int32_t t_step = signed_bits(command[1], 0, 16) * 0x800;
        // Retourné, s avance d'une ligne à l'autre et t d'un point à l'autre.
        s.across = flipped ? 0 : s_step;
        s.along = s.down = flipped ? s_step : 0;
        t.across = flipped ? t_step : 0;
        t.along = t.down = flipped ? 0 : t_step;
    }
}

LoadKind load_kind(std::uint64_t word) noexcept {
    const unsigned code = command_code(word);
    return code == load_tile ? LoadKind::tile : code == load_block ? LoadKind::block : LoadKind::palette;
}

TextureLoad decode_load(std::uint64_t word) noexcept {
    const auto coordinate = [word](unsigned lowest) { return static_cast<std::uint16_t>(command_bits(word, lowest, 12)); };
    return {coordinate(44), coordinate(32), coordinate(12), coordinate(0)};
}

} // namespace ravenemu::n64
