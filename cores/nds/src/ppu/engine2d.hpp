#pragma once

#include "ppu/object_renderer.hpp"
#include "ppu/vram.hpp"
#include "memory/memory.hpp"

#include <array>
#include <cstdint>
#include <span>

// Un moteur 2D du DS, A (écran principal) ou B (GBATEK, « DS Video »). Ses
// registres sont à 0x04000000 (A) ou 0x04001000 (B). Rendu par ligne, en
// BGR555 :
// - modes d'affichage 0 (blanc), 1 (normal), 2 (VRAM, moteur A) ;
// - fonds en mode texte, 16 ou 256 couleurs, avec retournements et
//   défilement, priorités et couleur de fond ;
// - objets (object_renderer.hpp), placés selon leur priorité.
// - fonds affines, étendus (carte de 16 bits, bitmap 256 couleurs ou
//   couleurs directes) et grand bitmap (mode 6), avec ou sans répétition.
// - fenêtres WIN0, WIN1 et d'objets, effets de couleur : transparence,
//   éclaircissement, assombrissement (compositor.cpp).
// - palettes étendues (DISPCNT bit 30) des tuiles de 256 couleurs à carte de
//   16 bits, en mode texte ou étendu ; mosaïque des fonds et des objets.
// - calque 3D en BG0 du moteur A (DISPCNT bit 3, GBATEK « DS 3D Final 2D
//   Output ») : la ligne du rendu, décalée par BG0HOFS sur 512 points (256
//   de l'image, 256 transparents) ; BG0VOFS est sans effet. En transparence
//   (BLDCNT mode 1, BG0 première cible, seconde cible dessous), un point 3D
//   prend EVA = alpha / 2 et EVB = 16 - alpha / 2 au lieu de BLDALPHA (GBATEK
//   « Special Effects »).
// - image composée du moteur A gardée pour la capture d'écran
//   (display_capture.hpp), quel que soit le mode d'affichage.
namespace ravenemu::nds {

// Les deux calques visibles du dessus de chaque point d'une ligne : couleur, et
// bit du calque dans BLDCNT.
struct TopLayers {
    std::array<std::uint16_t, 256> color;
    std::array<std::uint16_t, 256> layer;
    std::array<std::uint16_t, 256> below;
    std::array<std::uint16_t, 256> below_layer;
};

class Engine2d {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(registers_, reference_x_, reference_y_, mosaic_x_, mosaic_y_);
    }
    static constexpr unsigned width = 256;

    // Ce dont une ligne dépend dans son moteur, après `start_line`.
    struct LineSource {
        std::array<std::uint32_t, 0x70 / 4> registers{};
        std::array<std::int32_t, 2> reference_x{};
        std::array<std::int32_t, 2> reference_y{};
        std::array<std::int32_t, 2> mosaic_x{};
        std::array<std::int32_t, 2> mosaic_y{};

        bool operator==(const LineSource&) const = default;
    };

    explicit Engine2d(bool main) noexcept : main_(main) {}
    // Un moteur prêt à dessiner la ligne que décrit `source`.
    Engine2d(bool main, const LineSource& source) noexcept
        : main_(main), registers_(source.registers), reference_x_(source.reference_x), reference_y_(source.reference_y),
          mosaic_x_(source.mosaic_x), mosaic_y_(source.mosaic_y) {}

    // Mots d'E/S, `offset` de 0x00 à 0x6C depuis la base du moteur.
    [[nodiscard]] std::uint32_t read(std::uint32_t offset) const noexcept;
    void write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) noexcept;

    // Dessine la ligne, puis avance les points de référence des fonds affines.
    // `layer3d` : la ligne du rendu 3D (bit 15 : point vide), pour BG0 ;
    // `alpha3d` : l'alpha de ses points (0 à 31).
    void render_line(unsigned line, const Vram& vram, const Memory& memory, std::span<std::uint16_t, width> out,
                     const std::uint16_t* layer3d = nullptr, const std::uint8_t* alpha3d = nullptr) {
        start_line(line);
        compose_line(line, vram, memory, out, layer3d, alpha3d);
        advance_references();
    }
    // Les trois temps de `render_line`, pour qui se passe du deuxième quand la
    // ligne est déjà dessinée : points de référence, dessin, avance.
    void start_line(unsigned line) noexcept;
    void compose_line(unsigned line, const Vram& vram, const Memory& memory, std::span<std::uint16_t, width> out,
                      const std::uint16_t* layer3d = nullptr, const std::uint8_t* alpha3d = nullptr);
    void advance_references() noexcept;
    [[nodiscard]] LineSource line_source() const noexcept {
        return {registers_, reference_x_, reference_y_, mosaic_x_, mosaic_y_};
    }
    // L'image composée de la dernière ligne (fonds, 3D, objets, effets), avant
    // le choix du mode d'affichage ; tenue à jour par le moteur A seulement.
    [[nodiscard]] const std::array<std::uint16_t, width>& graphics_line() const noexcept { return graphics_; }

    [[nodiscard]] std::uint32_t display_control() const noexcept { return registers_[0]; }
    // BG0 est le calque 3D : DISPCNT bit 3, ou mode 6 ; moteur A seul.
    [[nodiscard]] bool shows_three_d() const noexcept {
        return main_ && ((display_control() & 8U) != 0 || (display_control() & 7U) == 6);
    }
    // MASTER_BRIGHT (0x6C) : facteur (bits 0-4), mode (bits 14-15).
    [[nodiscard]] std::uint32_t master_brightness() const noexcept { return registers_[0x6c / 4] & 0xc01fU; }

private:
    [[nodiscard]] std::uint16_t bg_control(unsigned bg) const noexcept {
        return static_cast<std::uint16_t>(registers_[(0x08 + bg * 2) / 4] >> ((bg & 1U) * 16U));
    }
    [[nodiscard]] std::uint32_t bg_offset(unsigned bg, bool vertical) const noexcept {
        const auto offset = 0x10 + bg * 4 + (vertical ? 2U : 0U);
        return (registers_[offset / 4] >> ((offset & 2U) * 8U)) & 0x1ffU;
    }
    // Type de chaque fond selon le mode (DISPCNT bits 0-2, GBATEK « BG Mode »).
    enum class Layer { none, text, affine, extended, large, three_d };
    [[nodiscard]] Layer layer_kind(unsigned bg) const noexcept;
    void compose_layers(unsigned line, const Vram& vram, const Memory& memory, std::span<std::uint16_t, width> out,
                        const std::uint16_t* layer3d, const std::uint8_t* alpha3d) const;
    // Palette standard des fonds, l'indice 0 (ou chaque multiple de 16, en 16
    // couleurs) étant le point vide.
    using Palette = std::array<std::uint16_t, 256>;
    [[nodiscard]] Palette background_palette(const Memory& memory, bool colors256) const noexcept;
    void draw_text_layer(unsigned bg, unsigned line, const Vram& vram, const Memory& memory,
                         std::span<std::uint16_t, width> colors) const;
    // Fonds affines, étendus et grand bitmap (affine_background.cpp).
    void draw_affine_layer(unsigned bg, Layer kind, const Vram& vram, const Memory& memory,
                           std::span<std::uint16_t, width> colors) const;
    // PA, PB, PC, PD (8.8 signés) de BG2 ou BG3.
    [[nodiscard]] std::int32_t affine_parameter(unsigned bg, unsigned index) const noexcept;
    // Points de référence internes : rechargés à la ligne 0 et à chaque
    // écriture de BGxX ou BGxY, puis avancés de PB et PD à chaque ligne.
    void reload_reference(unsigned bg) noexcept;

    // Fonds d'une ligne avant composition (bit 15 : point vide) ; seuls les
    // fonds présents sont remplis.
    struct Layers {
        std::array<std::array<std::uint16_t, width>, 4> colors;
        std::array<bool, 4> present{};
        bool three_d{};                         // BG0 est le calque 3D
        std::array<std::uint8_t, width> alpha;  // alpha des points 3D
    };
    void apply_effects(TopLayers& top, const Layers& layers, const ObjectLine* objects,
                       const std::array<std::uint16_t, width>& allowed) const noexcept;
    static void place_three_d(std::uint32_t scroll, const std::uint16_t* layer3d, const std::uint8_t* alpha3d, Layers& layers) noexcept;
    void compose_pixels(unsigned line, const Layers& layers, const ObjectLine* objects, std::uint16_t backdrop,
                        std::span<std::uint16_t, width> out) const;
    void window_masks(unsigned line, const ObjectLine* objects, std::span<std::uint16_t, width> out) const noexcept;
    [[nodiscard]] std::uint16_t half(unsigned offset) const noexcept {
        return static_cast<std::uint16_t>(registers_[offset / 4] >> ((offset & 2U) * 8U));
    }
    // Couleur `entry` (palette × 256 + indice) de l'emplacement `slot` des
    // palettes étendues des fonds.
    [[nodiscard]] std::uint16_t extended_color(const Vram& vram, unsigned slot, std::uint32_t entry) const noexcept;
    // MOSAIC (0x4C) : taille verticale des blocs des fonds, en lignes.
    [[nodiscard]] unsigned bg_mosaic_height() const noexcept { return ((half(0x4c) >> 4U) & 15U) + 1U; }

    bool main_;
    std::array<std::uint32_t, 0x70 / 4> registers_{};
    std::array<std::int32_t, 2> reference_x_{};
    std::array<std::int32_t, 2> reference_y_{};
    // Points de référence de la première ligne du bloc de mosaïque en cours.
    std::array<std::int32_t, 2> mosaic_x_{};
    std::array<std::int32_t, 2> mosaic_y_{};
    std::array<std::uint16_t, width> graphics_{};
};

// BGR555 vers ARGB8888, après la luminosité maîtresse (GBATEK : sur des
// intensités de 6 bits, « up » vers le blanc, « down » vers le noir). La table
// donne les 32 intensités d'une composante, sur 8 bits : calculée une fois par
// ligne, elle sert à tous ses points.
using BrightnessTable = std::array<std::uint8_t, 32>;
BrightnessTable brightness_table(std::uint32_t master_brightness) noexcept;
inline std::uint32_t to_argb(std::uint16_t color, const BrightnessTable& table) noexcept {
    return 0xff00'0000U | (std::uint32_t{table[color & 31U]} << 16U) | (std::uint32_t{table[(color >> 5U) & 31U]} << 8U) |
           table[(color >> 10U) & 31U];  // R, G, B
}
// Une ligne entière.
void to_argb(std::span<const std::uint16_t, Engine2d::width> colors, std::uint32_t master_brightness,
             std::span<std::uint32_t, Engine2d::width> out) noexcept;
std::uint32_t to_argb(std::uint16_t color, std::uint32_t master_brightness) noexcept;

} // namespace ravenemu::nds
