#pragma once

#include "ppu/raster/primitive.hpp"
#include "ppu/raster/render_state.hpp"
#include "ppu/raster/texture_memory.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

// Ce que disent les commandes du RDP : leur longueur, les réglages qu'elles
// changent, les figures et les chargements qu'elles demandent. Le résultat sert
// à les exécuter, et à prévoir ce qu'elles coûtent sans les exécuter.
namespace ravenemu::n64 {

using CommandWords = std::span<const std::uint64_t>;

// La plus longue : un triangle avec couleur, texture et profondeur.
inline constexpr std::size_t longest_command = 22;

enum class CommandKind : std::uint8_t { setting, triangle, rectangle, load };

[[nodiscard]] CommandKind command_kind(std::uint64_t word) noexcept;
// Longueur, en mots de 64 bits, de la commande qui commence par `word`.
[[nodiscard]] std::size_t command_length(std::uint64_t word) noexcept;
// Attend la fin des tracés et prévient le processeur.
[[nodiscard]] constexpr bool is_full_sync(std::uint64_t word) noexcept { return ((word >> 56U) & 0x3FU) == 0x29U; }

// Commandes SET_* ; une commande inconnue ne change rien.
void apply_setting(RenderState& state, std::uint64_t word) noexcept;

// Les bords d'un triangle ou d'un rectangle, puis les grandeurs qu'il interpole.
[[nodiscard]] Primitive decode_edges(CommandWords command, CycleType cycle_type) noexcept;
void decode_gradients(CommandWords command, Primitive& primitive) noexcept;

[[nodiscard]] LoadKind load_kind(std::uint64_t word) noexcept;
[[nodiscard]] TextureLoad decode_load(std::uint64_t word) noexcept;
// Numéro du descripteur d'un chargement ou d'un rectangle.
[[nodiscard]] constexpr unsigned command_tile(std::uint64_t word) noexcept { return command_bits(word, 24, 3); }

} // namespace ravenemu::n64
