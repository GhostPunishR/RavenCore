#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// RAM des sommets et des polygones (GBATEK, « DS 3D Overview », « RAM_COUNT ») :
// deux jeux, l'un rempli par le moteur de géométrie, l'autre lu par le
// rendu ; SWAP_BUFFERS les échange au V-Blank. Au plus 2048 polygones et 6144
// sommets par jeu.
namespace ravenemu::nds::geometry {

// Un sommet : coordonnées de découpage (x, y, z, w, 12 bits de fraction),
// position à l'écran selon le viewport (points, (0, 0) en bas à gauche),
// couleur sur 6 bits par composante et coordonnées de texture (4 bits de
// fraction).
struct Vertex {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(clip, screen_x, screen_y, color, s, t);
    }
    std::array<std::int32_t, 4> clip{};
    std::int32_t screen_x{};
    std::int32_t screen_y{};
    std::array<std::uint8_t, 3> color{};
    std::int16_t s{};
    std::int16_t t{};
};

// Un polygone : attributs (POLYGON_ATTR du BEGIN_VTXS), texture
// (TEXIMAGE_PARAM, PLTT_BASE), sommets dans l'ordre du tracé (3 à 10 après
// découpage), et leur sens à l'écran : celui des aiguilles d'une montre, ou
// l'inverse.
struct Polygon {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(attributes, texture, palette, vertices, count, clockwise);
    }
    std::uint32_t attributes{};
    std::uint32_t texture{};
    std::uint32_t palette{};
    std::array<std::uint16_t, 10> vertices{};
    unsigned count{};
    bool clockwise{};
};

struct PolygonRam {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive.dynamic(vertices, max_vertices);
        archive.dynamic(polygons, max_polygons);
        archive(swap_parameters);
        // Les sommets d'un polygone désignent la RAM des sommets ; vérifiés à
        // la lecture seulement (un objet écrit est toujours valide).
        if constexpr (Archive::loading) {
            for (const auto& polygon : polygons) {
                archive.require(polygon.count <= polygon.vertices.size());
                for (unsigned index = 0; index < polygon.count; ++index) archive.require(polygon.vertices[index] < vertices.size());
            }
        }
    }
    static constexpr std::size_t max_polygons = 2048;
    static constexpr std::size_t max_vertices = 6144;

    std::vector<Vertex> vertices;
    std::vector<Polygon> polygons;
    // Bits 0-1 du SWAP_BUFFERS qui a ouvert ce jeu : tri des polygones
    // translucides, profondeur en Z ou en W.
    std::uint32_t swap_parameters{};
    // Numéro de l'échange qui a livré ce jeu au rendu, hors état instantané.
    std::uint64_t revision{};

    void clear() noexcept {
        vertices.clear();
        polygons.clear();
    }
    // RAM_COUNT : polygones en bits 0-11, sommets en bits 16-28.
    [[nodiscard]] std::uint32_t count() const noexcept {
        return static_cast<std::uint32_t>(polygons.size()) | (static_cast<std::uint32_t>(vertices.size()) << 16U);
    }
};

} // namespace ravenemu::nds::geometry
