#pragma once

#include <array>
#include <cstdint>
#include <vector>

// Découpage d'un polygone contre le volume de vue (GBATEK, « DS 3D Polygon
// Definitions by Vertices », Clipping) : -w ≤ x, y, z ≤ w. Un sommet hors
// d'une face est remplacé par les intersections des arêtes avec elle.
// Faces dans l'ordre : lointaine (z = w), proche (z = -w), droite, gauche,
// haut, bas ; GBATEK ne donne ni l'ordre ni l'arrondi. Les attributs
// (position, couleur, texture) sont interpolés linéairement dans l'espace de
// découpage, en entiers de 64 bits, arrondis vers zéro.
namespace ravenemu::nds::geometry {

struct ClipVertex {
    // État instantané (state/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(position, color, texture);
    }
    std::array<std::int64_t, 4> position{};  // x, y, z, w
    std::array<std::int64_t, 3> color{};
    std::array<std::int64_t, 2> texture{};
};

struct ClipResult {
    std::vector<ClipVertex> vertices;  // vide : hors du volume
    bool clipped{};                    // un sommet au moins a été remplacé
    bool crosses_far{};                // un sommet au-delà du plan lointain
};

ClipResult clip_polygon(const std::vector<ClipVertex>& polygon);

} // namespace ravenemu::nds::geometry
