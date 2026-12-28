#pragma once

#include <array>
#include <cstdint>

// Registres internes du processeur graphique, par leurs numéros dans les listes de
// commandes (GBATEK, « 3DS GPU Internal Register List Summary »).
namespace ravenemu::n3ds {

namespace gpu_register {
inline constexpr std::uint32_t count = 0x400;

inline constexpr std::uint32_t finish = 0x010;

// Tracé
inline constexpr std::uint32_t culling = 0x040;
inline constexpr std::uint32_t viewport_width = 0x041;
inline constexpr std::uint32_t viewport_height = 0x043;
inline constexpr std::uint32_t clip_enable = 0x047;
inline constexpr std::uint32_t clip_plane = 0x048;  // quatre registres
inline constexpr std::uint32_t depth_scale = 0x04d;
inline constexpr std::uint32_t depth_offset = 0x04e;
inline constexpr std::uint32_t output_count = 0x04f;
inline constexpr std::uint32_t output_map = 0x050;  // sept registres
inline constexpr std::uint32_t flat_color = 0x058;
inline constexpr std::uint32_t scissor_mode = 0x065;
inline constexpr std::uint32_t scissor_begin = 0x066;
inline constexpr std::uint32_t scissor_end = 0x067;
inline constexpr std::uint32_t viewport_position = 0x068;
inline constexpr std::uint32_t depth_per_pixel = 0x06d;

// Textures
inline constexpr std::uint32_t texture_config = 0x080;
[[nodiscard]] constexpr std::uint32_t texture_unit(std::uint32_t unit) noexcept { return unit == 0 ? 0x081 : 0x089 + unit * 8U; }
[[nodiscard]] constexpr std::uint32_t texture_type(std::uint32_t unit) noexcept { return unit == 0 ? 0x08e : 0x08e + unit * 8U; }
inline constexpr std::uint32_t texture_shadow = 0x08b;
inline constexpr std::uint32_t lighting_enable = 0x08f;
inline constexpr std::uint32_t procedural = 0x0a8;  // sept registres
inline constexpr std::uint32_t procedural_index = 0x0af;
inline constexpr std::uint32_t procedural_data = 0x0b0;

// Combineurs
[[nodiscard]] constexpr std::uint32_t combiner(std::uint32_t stage) noexcept { return 0x0c0 + (stage < 4 ? stage : stage + 2U) * 8U; }
inline constexpr std::uint32_t combiner_buffer = 0x0e0;
inline constexpr std::uint32_t fog_color = 0x0e1;
inline constexpr std::uint32_t fog_slope = 0x0e2;
inline constexpr std::uint32_t fog_offset = 0x0e3;
inline constexpr std::uint32_t fog_index = 0x0e6;
inline constexpr std::uint32_t fog_data = 0x0e8;
inline constexpr std::uint32_t combiner_buffer_color = 0x0fd;

// Tampons de couleur et de profondeur
inline constexpr std::uint32_t color_operation = 0x100;
inline constexpr std::uint32_t blend_function = 0x101;
inline constexpr std::uint32_t logic_operation = 0x102;
inline constexpr std::uint32_t blend_color = 0x103;
inline constexpr std::uint32_t alpha_test = 0x104;
inline constexpr std::uint32_t stencil_test = 0x105;
inline constexpr std::uint32_t stencil_operation = 0x106;
inline constexpr std::uint32_t depth_color_mask = 0x107;
inline constexpr std::uint32_t buffer_forget = 0x110;
inline constexpr std::uint32_t buffer_write_back = 0x111;
inline constexpr std::uint32_t color_read = 0x112;
inline constexpr std::uint32_t color_write = 0x113;
inline constexpr std::uint32_t depth_read = 0x114;
inline constexpr std::uint32_t depth_write = 0x115;
inline constexpr std::uint32_t depth_format = 0x116;
inline constexpr std::uint32_t color_format = 0x117;
inline constexpr std::uint32_t large_blocks = 0x11b;
inline constexpr std::uint32_t shadow_penumbra = 0x130;
inline constexpr std::uint32_t depth_address = 0x11c;
inline constexpr std::uint32_t color_address = 0x11d;
inline constexpr std::uint32_t buffer_size = 0x11e;

// Éclairage
[[nodiscard]] constexpr std::uint32_t light(std::uint32_t number) noexcept { return 0x140 + number * 16U; }
inline constexpr std::uint32_t lighting_ambient = 0x1c0;
inline constexpr std::uint32_t light_count = 0x1c2;
inline constexpr std::uint32_t lighting_config = 0x1c3;
inline constexpr std::uint32_t lighting_off = 0x1c4;
inline constexpr std::uint32_t lighting_index = 0x1c5;
inline constexpr std::uint32_t lighting_disable = 0x1c6;
inline constexpr std::uint32_t lighting_data = 0x1c8;
inline constexpr std::uint32_t lighting_signed = 0x1d0;
inline constexpr std::uint32_t lighting_input = 0x1d1;
inline constexpr std::uint32_t lighting_scale = 0x1d2;
inline constexpr std::uint32_t light_order = 0x1d9;

// Sommets
inline constexpr std::uint32_t vertex_base = 0x200;
inline constexpr std::uint32_t vertex_format = 0x201;  // deux registres
inline constexpr std::uint32_t vertex_array = 0x203;   // douze fois trois registres
inline constexpr std::uint32_t index_list = 0x227;
inline constexpr std::uint32_t vertex_count = 0x228;
inline constexpr std::uint32_t geometry_config = 0x229;
inline constexpr std::uint32_t first_vertex = 0x22a;
inline constexpr std::uint32_t draw_arrays = 0x22e;
inline constexpr std::uint32_t draw_elements = 0x22f;
inline constexpr std::uint32_t fixed_attribute_index = 0x232;
inline constexpr std::uint32_t fixed_attribute_data = 0x233;
inline constexpr std::uint32_t list_size = 0x238;     // deux registres
inline constexpr std::uint32_t list_address = 0x23a;  // deux registres
inline constexpr std::uint32_t list_jump = 0x23c;     // deux registres
inline constexpr std::uint32_t attribute_count = 0x242;
inline constexpr std::uint32_t separate_geometry = 0x244;
inline constexpr std::uint32_t geometry_mode = 0x252;
inline constexpr std::uint32_t geometry_variable = 0x254;
inline constexpr std::uint32_t primitive_config = 0x25e;
inline constexpr std::uint32_t primitive_restart = 0x25f;

// Programmes : les mêmes registres pour les primitives puis pour les sommets
inline constexpr std::uint32_t geometry_program = 0x280;
inline constexpr std::uint32_t vertex_program = 0x2b0;
inline constexpr std::uint32_t program_size = 0x030;
} // namespace gpu_register

using GpuRegisters = std::array<std::uint32_t, gpu_register::count>;

} // namespace ravenemu::n3ds
