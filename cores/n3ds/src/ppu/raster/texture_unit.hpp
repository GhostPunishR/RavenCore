#pragma once

#include "ppu/gpu_registers.hpp"
#include "ppu/memory_uses.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/texture_cache.hpp"

#include <array>
#include <cstdint>

// Une des trois unités de texture : coordonnées, répétition, choix du niveau de détail
// et filtrage (GBATEK, « Texturing registers »).
namespace ravenemu::n3ds {

class TextureUnit {
public:
    enum class Type : std::uint8_t { flat, cube, shadow, projection, shadow_cube, off };

    // Relève les réglages de l'unité `number`.
    void configure(const GpuRegisters& registers, std::uint32_t number) noexcept;

    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    [[nodiscard]] Type type() const noexcept { return type_; }
    // Rang des coordonnées du lot que l'unité lit.
    [[nodiscard]] std::size_t coordinates() const noexcept { return coordinates_; }
    // Le niveau de détail compte : il faut fournir l'étendue d'un pixel dans la texture.
    [[nodiscard]] bool needs_footprint() const noexcept { return !reads_shadows() && (last_level_ != 0 || magnified_ != minified_); }

    // L'unité lit une carte d'ombre : elle rend la lumière reçue, sur les quatre composantes.
    [[nodiscard]] bool reads_shadows() const noexcept { return type_ == Type::shadow || type_ == Type::shadow_cube; }

    // Lit les pixels du masque. `footprint` : plus grande variation des coordonnées
    // d'un pixel au suivant, en fraction de la texture.
    void sample(TextureCache& cache, const FragmentBatch& batch, const PerFragment<float>& footprint, FragmentMask mask,
                ColorBatch& output) const;

    // Zones de mémoire que l'unité peut lire.
    void list_uses(MemoryUses& uses) const;

    [[nodiscard]] float width() const noexcept { return static_cast<float>(width_); }
    [[nodiscard]] float height() const noexcept { return static_cast<float>(height_); }

private:
    enum class Wrap : std::uint8_t { edge, border, repeat, mirror };
    struct Image {
        std::uint32_t address{};
        std::uint32_t width{}, height{};
    };

    [[nodiscard]] Image level(std::uint32_t base, std::uint32_t number) const noexcept;
    [[nodiscard]] static std::int32_t wrapped(std::int32_t position, std::uint32_t size, Wrap wrap) noexcept;
    [[nodiscard]] Color texel(TextureCache& cache, const Image& image, std::int32_t s, std::int32_t t) const;
    // `texel(s, t)` rend un point de l'image ; mêle les quatre voisins si `linear`.
    template <class Texel>
    [[nodiscard]] static Color filtered(const Image& image, float u, float v, bool linear, Texel&& texel);
    [[nodiscard]] Color read(TextureCache& cache, std::uint32_t base, std::uint32_t number, float u, float v, bool linear) const;
    void sample_shadows(TextureCache& cache, const FragmentBatch& batch, FragmentMask mask, ColorBatch& output) const;
    // Face du cube visée par une direction, et place dans cette face.
    [[nodiscard]] std::uint32_t cube_face(float& u, float& v, float w) const noexcept;

    bool enabled_{};
    Type type_{Type::flat};
    std::size_t coordinates_{};
    TextureFormat format_{};
    std::array<std::uint32_t, 6> addresses_{};
    std::uint32_t width_{}, height_{};
    Wrap wrap_s_{}, wrap_t_{};
    Color border_{};
    bool magnified_{}, minified_{}, between_levels_{};  // filtrages linéaires
    float bias_{};
    std::uint32_t first_level_{}, last_level_{};
    bool shadow_divides_{};  // coordonnées de l'ombre divisées par la profondeur
    float shadow_bias_{};
};

} // namespace ravenemu::n3ds
