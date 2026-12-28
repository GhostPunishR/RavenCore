#pragma once

#include "ppu/geometry/clipper.hpp"
#include "ppu/geometry/vertex.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/memory_uses.hpp"
#include "ppu/raster/color_combiner.hpp"
#include "ppu/raster/fog.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/fragment_lighting.hpp"
#include "ppu/raster/frame_buffer.hpp"
#include "ppu/raster/procedural_texture.hpp"
#include "ppu/raster/texture_unit.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

// Tout ce que les registres disent d'un tracé, relevé avant ses premiers triangles.
namespace ravenemu::n3ds {

struct DrawingSettings {
    using Log = std::function<void(std::string_view)>;
    enum class Culling : std::uint8_t { none, front, back };
    struct Rectangle {
        std::int64_t left{}, bottom{}, right{}, top{};  // fins exclues
    };
    static constexpr std::size_t texture_count = 3;

    explicit DrawingSettings(PhysicalMemory& memory) : frame(memory) {}

    void configure(const GpuRegisters& registers, const Log& log);

    // Zones de mémoire que le tracé lit et écrit.
    void list_uses(MemoryUses& uses) const;
    // Un combineur ou l'éclairage lit cette texture.
    [[nodiscard]] bool reads_texture(std::size_t unit) const noexcept {
        return combiner.uses(static_cast<std::uint8_t>(ColorCombiner::texture_0 + unit)) || (lights && lighting.uses_texture(unit));
    }

    bool drawable{};  // faux : rien à dessiner avec ces réglages

    // Mise à l'écran
    bool flat{};  // une seule couleur par triangle
    Culling culling{};
    float scale_x{}, scale_y{}, offset_x{}, offset_y{};
    float depth_scale{}, depth_offset{};
    bool depth_per_w{};
    std::optional<ClipPlane> clip_plane;
    Rectangle visible;
    std::optional<Rectangle> hole;  // zone que le découpage interdit

    // Couleur de chaque pixel
    std::array<std::uint8_t, semantic::count> used{};  // composantes à interpoler
    std::size_t used_count{};
    std::array<TextureUnit, texture_count> textures{};
    ProceduralTexture procedural;
    bool lights{};  // un combineur lit l'éclairage
    FragmentLighting lighting;
    ColorCombiner combiner;
    Fog fog;
    bool alpha_tests{};
    Comparison alpha_comparison{};
    std::uint8_t alpha_reference{};
    FrameBuffer frame;

private:
    void find_used_components(const GpuRegisters& registers);
    void configure_view(const GpuRegisters& registers);
};

} // namespace ravenemu::n3ds
