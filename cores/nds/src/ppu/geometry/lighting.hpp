#pragma once

#include "ppu/geometry/matrix.hpp"

#include <array>
#include <cstdint>

// Éclairage du moteur de géométrie (GBATEK, « DS 3D Polygon Light
// Parameters ») : DIF_AMB, SPE_EMI, LIGHT_VECTOR, LIGHT_COLOR, SHININESS et
// NORMAL, qui calcule la couleur du sommet :
//   couleur = émission
//   pour chaque lumière i active (POLYGON_ATTR bits 0-3) :
//     diffus = max(0, -(L[i] · N))
//     brillance = max(0, -H[i] · N)², ou la table de brillance si SPE_EMI
//                 bit 15 est levé
//     couleur += spéculaire × couleur[i] × brillance
//              + diffus × couleur[i] × diffus + ambiant × couleur[i]
// L[i] = vecteur × matrice des directions, H[i] = (L[i] + (0, 0, -1)) / 2 ;
// N = normale × matrice des directions (3 × 3). Les vecteurs ont 9 bits de
// fraction, portés à 12.
// Précision, faute de détail dans GBATEK (choix de RavenCore) : les
// composantes de 0 à 31 valent 0 à 1,0, produits et niveaux gardent 12 bits
// de fraction, la somme est bornée à 31 puis arrondie au plus proche. La
// table de brillance est indexée par le niveau sur 7 bits ; coupée, elle
// rend ce niveau sur 7 bits (une table « linéaire », comme le dit GBATEK).
namespace ravenemu::nds::geometry {

class Lighting {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(diffuse_, ambient_, specular_, emission_, table_, shininess_, lights_, halves_, light_colors_);
    }
    void set_material0(std::uint32_t parameter) noexcept;  // DIF_AMB
    void set_material1(std::uint32_t parameter) noexcept;  // SPE_EMI
    void set_light_vector(std::uint32_t parameter, const Matrix& directions) noexcept;
    void set_light_color(std::uint32_t parameter) noexcept;
    // SHININESS : le mot `index` (0 à 31) de la table, quatre entrées de 8 bits.
    void set_shininess(unsigned index, std::uint32_t word) noexcept;
    // NORMAL : la couleur du sommet (5 bits par composante, comme COLOR).
    [[nodiscard]] std::uint32_t normal(std::uint32_t parameter, const Matrix& directions, unsigned enabled_lights) const noexcept;

    [[nodiscard]] const std::array<std::int32_t, 3>& light_vector(unsigned index) const noexcept { return lights_[index]; }
    [[nodiscard]] const std::array<std::int32_t, 3>& half_vector(unsigned index) const noexcept { return halves_[index]; }

private:
    using Color = std::array<std::int32_t, 3>;

    Color diffuse_{};
    Color ambient_{};
    Color specular_{};
    Color emission_{};
    bool table_{};
    std::array<std::uint8_t, 128> shininess_{};
    std::array<std::array<std::int32_t, 3>, 4> lights_{};
    std::array<std::array<std::int32_t, 3>, 4> halves_{};
    std::array<Color, 4> light_colors_{};
};

// Vecteur de 3 × 10 bits (9 bits de fraction) porté à 12 bits de fraction.
std::array<std::int32_t, 3> unpack_vector(std::uint32_t parameter) noexcept;
// Vecteur × matrice des directions (3 × 3 en haut à gauche).
std::array<std::int32_t, 3> rotate(const std::array<std::int32_t, 3>& vector, const Matrix& directions) noexcept;

} // namespace ravenemu::nds::geometry
