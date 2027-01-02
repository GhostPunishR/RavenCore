#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/memory_uses.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/shadow_map.hpp"
#include "ppu/tiling.hpp"

#include <array>
#include <cstdint>
#include <span>

// Fin du tracé : tests de stencil et de profondeur, mélange avec l'image et écriture
// dans les tampons (GBATEK, « Framebuffer registers »).
namespace ravenemu::n3ds {

class FrameBuffer {
public:
    explicit FrameBuffer(PhysicalMemory& memory) : memory_(memory) {}

    // Relève les réglages ; faux si les tampons sortent de la mémoire.
    [[nodiscard]] bool configure(const GpuRegisters& registers) noexcept;

    // Zones de mémoire que les tests lisent et que le tracé écrit.
    void list_uses(MemoryUses& uses) const;

    [[nodiscard]] std::uint32_t width() const noexcept { return layout_.width; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    // Ligne en mémoire de celle qui est `y` lignes au-dessus du bas de l'image, et l'inverse.
    [[nodiscard]] std::uint32_t row(std::int64_t y) const noexcept {
        const auto number = static_cast<std::uint32_t>(y);
        return upside_down_ ? height_ - 1U - number : number;
    }
    // Rang en mémoire d'un pixel de cette ligne.
    [[nodiscard]] std::uint32_t place(std::uint32_t x, std::uint32_t row) const noexcept { return layout_.index(x, row); }
    [[nodiscard]] bool writes_color() const noexcept { return color_mask_ != 0; }

    // Résultats des tests pour chaque pixel du lot.
    struct Tests {
        FragmentMask stencil{};
        FragmentMask depth{};
        PerFragment<std::int32_t> depths{};     // profondeur du lot, au format du tampon
        PerFragment<std::uint8_t> stencils{};   // stencil lu
        [[nodiscard]] FragmentMask passed() const noexcept { return stencil & depth; }
    };
    void test(const FragmentBatch& batch, Tests& tests) const noexcept;
    // Un pixel qui échoue peut encore changer le stencil.
    [[nodiscard]] bool failures_count() const noexcept { return stencil_writes_; }

    // Écrit les pixels de `alive` : le stencil de tous, la profondeur et la couleur de
    // ceux qui ont passé les tests.
    void write(const FragmentBatch& batch, const Tests& tests, FragmentMask alive, const ColorBatch& colors) const noexcept;

private:
    void configure_shadows(const GpuRegisters& registers) noexcept;

    enum class DepthFormat : std::uint8_t { bits16, unknown, bits24, bits24_stencil8 };
    enum class ColorFormat : std::uint8_t { rgba8, rgb8, rgb5a1, rgb565, rgba4 };
    enum class Equation : std::uint8_t { add, subtract, reverse_subtract, minimum, maximum };

    template <class Function>
    decltype(auto) with_color_format(Function&& function) const;
    template <class Function>
    decltype(auto) with_depth_format(Function&& function) const;

    void write_stencil(const FragmentBatch& batch, const Tests& tests, FragmentMask alive) const noexcept;
    void write_depth(const FragmentBatch& batch, const Tests& tests, FragmentMask passed) const noexcept;
    void write_color(const FragmentBatch& batch, FragmentMask passed, const ColorBatch& colors) const noexcept;
    void blend(const ColorBatch& source, const ColorBatch& target, ColorBatch& output) const noexcept;
    void combine_bits(const ColorBatch& source, const ColorBatch& target, ColorBatch& output) const noexcept;

    PhysicalMemory& memory_;
    TiledLayout layout_;
    std::uint32_t height_{};
    bool upside_down_{};
    bool shares_blocks_{};  // deux fils peuvent peindre dans un même bloc

    std::span<std::uint8_t> color_, depth_;
    std::uint32_t color_address_{}, depth_address_{};
    ColorFormat color_format_{};
    DepthFormat depth_format_{};

    std::uint32_t color_mask_{};  // bit n : composante n écrite
    bool blends_{}, plain_{};     // `plain_` : la couleur remplace l'ancienne sans la lire
    std::uint8_t logic_{};
    Equation rgb_equation_{}, alpha_equation_{};
    std::array<std::uint8_t, 4> factors_{};  // source et image pour les couleurs, puis pour l'alpha
    ColorBatch blend_color_;

    bool shadows_{};  // l'image est une carte d'ombre
    ShadowDrawing shadow_;

    bool depth_tests_{}, depth_writes_{};
    Comparison depth_comparison_{};
    bool stencil_tests_{}, stencil_writes_{};
    Comparison stencil_comparison_{};
    std::uint8_t stencil_write_mask_{}, stencil_reference_{}, stencil_mask_{};
    std::array<std::uint8_t, 3> stencil_operations_{};  // stencil raté, profondeur ratée, réussite
};

} // namespace ravenemu::n3ds
