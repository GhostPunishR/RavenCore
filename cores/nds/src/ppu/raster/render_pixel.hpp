#pragma once

#include <array>
#include <cstdint>
#include <span>

// Un point de l'image 3D : couleur, alpha, profondeur, et les attributs que
// lisent les effets de fin d'image (GBATEK, « DS 3D Toon, Edge, Fog,
// Alpha-Blending, Anti-Aliasing ») : identifiant du polygone, bord d'un
// polygone opaque (contours), brouillard.
namespace ravenemu::nds {

struct RenderPixel {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(color, alpha, depth, polygon_id, edge, fog);
    }
    std::array<std::uint8_t, 3> color{};  // 6 bits
    std::uint8_t alpha{};                 // 5 bits
    std::uint32_t depth{};                // 24 bits
    std::uint8_t polygon_id{};
    bool edge{};  // bord d'un polygone opaque : contour possible
    bool fog{};
};

// Couverture pleine d'un point par son polygone (anticrénelage, 0 à 31).
inline constexpr std::uint8_t full_coverage = 31;

inline constexpr unsigned render_width = 256;
inline constexpr unsigned render_height = 192;
using RenderImage = std::span<RenderPixel, render_width * render_height>;

// Profondeur de 15 bits (CLEAR_DEPTH, bitmap du plan arrière) vers 24 (GBATEK).
constexpr std::uint32_t expand_depth(std::uint32_t value) noexcept { return value * 0x200U + ((value + 1U) / 0x8000U) * 0x1ffU; }

} // namespace ravenemu::nds
