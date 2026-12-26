#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Découpage d'un polygone contre le volume de vue (GBATEK, « DS 3D Polygon
// Definitions by Vertices », Clipping) : -w ≤ x, y, z ≤ w. Un sommet hors
// d'une face est remplacé par les intersections des arêtes avec elle.
// Faces dans l'ordre : lointaine (z = w), proche (z = -w), droite, gauche,
// haut, bas ; GBATEK ne donne ni l'ordre ni l'arrondi. Les attributs
// (position, couleur, texture) sont interpolés linéairement dans l'espace de
// découpage, en entiers de 64 bits, arrondis vers zéro.
namespace ravenemu::nds::geometry {

struct ClipVertex {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(position, color, texture);
    }
    std::array<std::int64_t, 4> position{};  // x, y, z, w
    std::array<std::int64_t, 3> color{};
    std::array<std::int64_t, 2> texture{};
};

struct ClipResult {
    std::span<const ClipVertex> vertices;  // vide : hors du volume
    bool clipped{};                        // un sommet au moins a été remplacé
    bool crosses_far{};                    // un sommet au-delà du plan lointain
};

// Garde ses deux tampons de travail d'un polygone à l'autre : aucun appel
// n'alloue de mémoire.
class Clipper {
public:
    // Au plus 4 sommets en entrée. Les sommets rendus sont ceux de `polygon`
    // si rien n'est coupé, sinon ceux des tampons : valides jusqu'à l'appel
    // suivant.
    [[nodiscard]] ClipResult clip(std::span<const ClipVertex> polygon) noexcept;

    // Une face garde les sommets du bon côté et ajoute un sommet par arête
    // qui la traverse. Pour n sommets, k traversées (k pair, k ≤ n) laissent
    // au plus n - k/2 sommets dedans : n + n/2 en tout. Un quadrilatère croisé
    // peut ainsi grandir de 4 à 6, 9, 13, 19, 28 puis 42 sommets.
    static constexpr std::size_t capacity = 42;

private:
    std::array<ClipVertex, capacity> first_;
    std::array<ClipVertex, capacity> second_;
};

} // namespace ravenemu::nds::geometry
