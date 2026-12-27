#pragma once

#include "ppu/raster/primitive.hpp"
#include "ppu/raster/render_state.hpp"

#include <array>
#include <cstdint>

// Suit les bords d'une figure et dit, ligne par ligne, quels points elle
// touche et de combien. Chaque point est vu comme quatre fois quatre petits
// carrés, dont le RDP ne garde qu'un sur deux, en damier : la couverture va de
// zéro à huit.
namespace ravenemu::n64 {

// Une ligne de l'image : pour chacune de ses quatre sous-lignes, les quarts de
// point couverts, bornes comprises.
struct EdgeRow {
    std::int32_t y = 0;
    std::int32_t major_x = 0;   // point extrême du grand bord dans la ligne, en s15.16
    std::int32_t row = 0;       // lignes depuis celle du sommet
    std::int32_t first = 0;     // premier et dernier point touchés
    std::int32_t last = -1;
    std::int32_t full_first = 0; // points couverts en entier, s'il y en a
    std::int32_t full_last = -1;
    std::array<std::int32_t, 4> left{};
    std::array<std::int32_t, 4> right{}; // plus petit que `left` : rien
};

// Les petits carrés d'un point que la ligne couvre : huit bits, deux par
// sous-ligne, le coin haut gauche en premier.
[[nodiscard]] std::uint8_t covered_samples(const EdgeRow& row, std::int32_t x) noexcept;

// Les lignes à tracer : toutes, ou une sur deux quand deux fils se les partagent.
// Dans une image entrelacée, une sur deux de celles de la trame en cours.
enum class Rows : std::uint8_t { all, even, odd, none };

class EdgeWalker {
public:
    // `whole_points` : les modes de copie et de remplissage ne connaissent que
    // des points entiers, bord droit compris.
    EdgeWalker(const Primitive& primitive, const Scissor& scissor, bool whole_points, Rows rows = Rows::all) noexcept;

    // Passe à la ligne suivante qui touche quelque chose ; faux à la fin.
    [[nodiscard]] bool next(EdgeRow& row) noexcept;

private:
    [[nodiscard]] bool visible_line(std::int32_t y) const noexcept;
    void walk_quarter(std::int32_t y, unsigned quarter, EdgeRow& row) noexcept;
    [[nodiscard]] bool finish(EdgeRow& row) const noexcept;

    const Primitive& primitive_;
    const Scissor& scissor_;
    bool whole_points_;
    Rows rows_;
    std::int32_t line_;
    std::int32_t last_line_;
    std::int32_t row_ = 0;
    // Bords en quarts de point, seize bits après la virgule.
    std::int64_t major_;
    std::int64_t minor_;
};

} // namespace ravenemu::n64
