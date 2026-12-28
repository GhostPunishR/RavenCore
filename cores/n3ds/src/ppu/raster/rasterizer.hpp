#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/geometry/clipper.hpp"
#include "ppu/geometry/primitive_assembler.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/raster/color_combiner.hpp"
#include "ppu/raster/fog.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/fragment_lighting.hpp"
#include "ppu/raster/frame_buffer.hpp"
#include "ppu/raster/procedural_texture.hpp"
#include "ppu/raster/texture_cache.hpp"
#include "ppu/raster/texture_unit.hpp"
#include "ppu/raster/triangle.hpp"
#include "ppu/work_budget.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>

// Des triangles aux pixels : découpe, mise à l'écran, puis pour chaque pixel les
// textures, les combineurs, les tests et le mélange.
namespace ravenemu::n3ds {

class Rasterizer final : public TriangleTarget {
public:
    using Log = std::function<void(std::string_view)>;

    Rasterizer(PhysicalMemory& memory, const GpuRegisters& registers, WorkBudget& budget)
        : registers_(registers), budget_(budget), cache_(memory), frame_(memory) {}

    // Effets d'un registre qui vient d'être écrit.
    void write(std::uint32_t number, std::uint32_t value);
    // Le contenu de la mémoire a pu changer.
    void forget_textures() noexcept { cache_.invalidate(); }
    void triangle(const Vertex& a, const Vertex& b, const Vertex& c) override;

    Log log;  // ce que le tracé ne sait pas faire

private:
    enum class Culling : std::uint8_t { none, front, back };
    struct Rectangle {
        std::int64_t left{}, bottom{}, right{}, top{};  // fins exclues
    };
    static constexpr std::size_t texture_count = 3;

    void configure();
    void configure_view();
    [[nodiscard]] bool project(const Vertex& vertex, ScreenVertex& output) const noexcept;
    void draw_polygon(std::span<const Vertex> polygon);
    void draw(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c);
    void draw_columns(std::int64_t row, std::int64_t first, std::int64_t last);
    void draw_batch(std::int64_t row, std::int64_t first, std::uint32_t count);

    // Étapes d'un lot
    void interpolate(std::int64_t row, std::int64_t first) noexcept;
    void sample_textures(FragmentMask mask);
    // Pas parcourus d'un pixel au suivant dans une texture de cette taille.
    void measure_footprint(std::size_t coordinates, float width, float height, PerFragment<float>& footprint) const noexcept;
    [[nodiscard]] FragmentMask test_alpha() const noexcept;

    // Un combineur ou l'éclairage lit cette texture.
    [[nodiscard]] bool reads_texture(std::size_t unit) const noexcept {
        return combiner_.uses(static_cast<std::uint8_t>(ColorCombiner::texture_0 + unit)) || (lights_ && lighting_.uses_texture(unit));
    }

    const GpuRegisters& registers_;
    WorkBudget& budget_;
    TextureCache cache_;
    FrameBuffer frame_;
    ColorCombiner combiner_;
    Fog fog_;
    std::array<TextureUnit, texture_count> textures_{};
    ProceduralTexture procedural_;
    FragmentLighting lighting_;
    Clipper clipper_;

    // Réglages relevés dans les registres
    bool stale_{true};
    bool drawable_{};
    bool flat_{};
    bool lights_{};  // un combineur lit l'éclairage
    Culling culling_{};
    float scale_x_{}, scale_y_{}, offset_x_{}, offset_y_{};
    float depth_scale_{}, depth_offset_{};
    bool depth_per_w_{};
    std::optional<ClipPlane> clip_plane_;
    Rectangle visible_{};
    std::optional<Rectangle> hole_;  // zone que le découpage interdit
    bool alpha_tests_{};
    Comparison alpha_comparison_{};
    std::uint8_t alpha_reference_{};
    std::array<std::uint8_t, semantic::count> used_{};  // composantes à interpoler
    std::size_t used_count_{};

    // Triangle en cours
    std::array<Plane<float>, semantic::count> planes_{};
    Plane<float> inverse_w_{};
    Plane<double> depth_{};
    const Triangle* triangle_{};
    FragmentBatch batch_;
    FrameBuffer::Tests tests_;
    ColorCombiner::Inputs inputs_{};
    ColorBatch output_;
};

} // namespace ravenemu::n3ds
