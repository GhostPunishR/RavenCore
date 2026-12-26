#pragma once

#include "ppu/vram.hpp"

#include <cstdint>
#include <span>

// Capture d'écran du moteur A (GBATEK, « DISPCAPCNT », « DS Video Display
// System Block Diagram »), écrite dans une banque de VRAM A à D donnée au
// LCDC :
// - source A : l'image composée du moteur A (fonds, 3D, objets, effets,
//   avant la luminosité maîtresse) ou la 3D seule ;
// - source B : la VRAM affichée (banque de DISPCNT bits 18-19, décalage de
//   lecture ignoré en mode d'affichage VRAM) ou la FIFO de la RAM principale ;
// - A, B, ou leur mélange : (A × alphaA × EVA + B × alphaB × EVB) / 16, alpha
//   (alphaA et EVA > 0) ou (alphaB et EVB > 0) ;
// - tailles 128 × 128, 256 × 64, 256 × 128, 256 × 192, en haut à gauche ;
//   décalages de lecture et d'écriture repliés sur 128 Kio ;
// - le bit 31 lance la capture à la ligne 0 suivante ; il retombe à la ligne
//   192, quelle que soit la taille.
// Choix de RavenCore, faute de détail dans GBATEK : l'image composée et la
// FIFO ont toujours l'alpha 1, la 3D l'alpha 1 sur ses points non vides ;
// le mélange est borné à 31 et EVA, EVB à 16 ; une capture de 128 points de
// large écrit des lignes de 128 points ; remettre le bit 31 à 0 arrête la
// capture en cours.
namespace ravenemu::nds {

class DisplayCapture {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(control_, active_);
    }
    static constexpr unsigned width = 256;
    static constexpr std::uint32_t enable = 0x8000'0000U;

    [[nodiscard]] std::uint32_t control() const noexcept { return control_; }
    void write(std::uint32_t value, std::uint32_t mask) noexcept { control_ = (control_ & ~mask) | (value & mask & 0xef3f'1f1fU); }

    // Ligne 0 : la capture demandée commence.
    void start_frame() noexcept { active_ = (control_ & enable) != 0; }
    // Ligne 192 : la capture finie libère le bit 31.
    void end_frame() noexcept {
        if (active_) control_ &= ~enable;
        active_ = false;
    }
    // Une capture est en cours sur cette image.
    [[nodiscard]] bool active() const noexcept { return active_; }
    // La ligne lit-elle la FIFO de la RAM principale ?
    [[nodiscard]] bool reads_fifo(unsigned line) const noexcept;

    // `graphics` : l'image composée du moteur A ; `layer3d` : la ligne 3D
    // (bit 15 : point vide) ; `fifo` : la ligne de la FIFO, si elle est lue.
    void capture_line(unsigned line, std::span<const std::uint16_t, width> graphics, std::span<const std::uint16_t, width> layer3d,
                      std::span<const std::uint16_t, width> fifo, Vram& vram, std::uint32_t display_control) const noexcept;

private:
    [[nodiscard]] bool capturing(unsigned line) const noexcept;

    std::uint32_t control_{};
    bool active_{};
};

} // namespace ravenemu::nds
