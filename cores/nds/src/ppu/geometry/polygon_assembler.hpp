#pragma once

#include "ppu/geometry/clipper.hpp"
#include "ppu/geometry/matrix.hpp"
#include "ppu/geometry/polygon_ram.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <tuple>
#include <vector>

// Des sommets aux polygones (GBATEK, « DS 3D Polygon Attributes », « DS 3D
// Polygon Definitions by Vertices », « DS 3D Texture Attributes », « DS 3D
// Texture Coordinates », « DS 3D Display Control ») :
// - COLOR (5 bits étendus à 6 : X × 2 + (X + 31) / 32), TEXCOORD, VTX_16,
//   VTX_10, VTX_XY, VTX_XZ, VTX_YZ, VTX_DIFF (÷ 8 vers 12 bits de fraction) ;
//   POS_TEST remplace aussi les coordonnées du dernier sommet ;
// - texture : modes 0 (S, T), 1 (S, T, 1/16, 1/16 × matrice de texture, au
//   TEXCOORD), 2 (normale × matrice, au NORMAL) et 3 (sommet × matrice, au
//   VTX), résultat sur 16 bits ;
// - BEGIN_VTXS choisit triangles, quadrilatères, bandes de triangles ou de
//   quadrilatères, et applique POLYGON_ATTR ; END_VTXS n'a pas d'effet. Un
//   VTX hors d'une liste est ignoré ;
// - chaque polygone complet est découpé (clipper.hpp). Coupant le plan
//   lointain, il est caché si POLYGON_ATTR bit 12 est à 0. Son sens vient du
//   signe du déterminant de ses trois premiers sommets (x, y, w), avant le
//   découpage et l'arrondi à l'écran, ou de son aire à l'écran s'ils sont
//   alignés. La face avant est dans le sens inverse des aiguilles d'une montre ;
//   une bande de triangles sur deux est retournée. Une face cachée par les bits
//   6 et 7 n'est pas gardée ;
// - écran (viewport) : x = (xx + ww) × largeur / (2 × ww) + x1, de même en y,
//   (0, 0) en bas à gauche, largeur = x2 - x1 + 1 ;
// - polygone d'un point (tous ses sommets au même endroit de l'écran) : caché
//   si tous ses w dépassent DISP_1DOT_DEPTH, sauf avec POLYGON_ATTR bit 13 ;
// - un polygone de bande que rien n'a coupé partage avec le précédent ses
//   sommets communs dans la RAM ; coupé, il les y écrit tous ;
// - RAM pleine (2048 polygones, 6144 sommets) : le polygone est perdu et le
//   débordement signalé (DISP3DCNT bit 13) ;
// - BOX_TEST (GBATEK, « DS 3D Tests ») : vrai si le découpage garde un morceau
//   d'une des six faces de la boîte, qui suivent les règles du plan lointain
//   et du polygone d'un point ci-dessus. Faux, donc, pour une boîte qui
//   contient tout le volume de vue.
// Le sens des trois premiers sommets vient de captures d'une console
// (docs/nds_test_roms.md) : il décide aussi des bords gauche et droit du tracé.
// Choix de RavenCore, faute de détail dans GBATEK : le sens de sommets alignés, le
// stockage des polygones cachés par leur face hors de la RAM, et l'abandon
// d'un polygone de plus de 10 sommets une fois découpé (quadrilatère croisé,
// forme interdite). Le sens des faces d'une boîte ne compte pas : GBATEK n'en
// parle pas.
namespace ravenemu::nds::geometry {

class PolygonAssembler {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(color_, texcoord_, texture_coordinates_, position_, pending_attributes_, attributes_, texture_, palette_, viewport_,
                one_dot_depth_, in_list_, primitive_);
        archive.dynamic(pending_, 4);
        archive(strip_polygons_, previous_stored_whole_, previous_shared_, building_, rendering_, overflow_);
        archive.require(primitive_ < 4);
        archive.require(!previous_stored_whole_ ||
                        (previous_shared_[0] < building_.vertices.size() && previous_shared_[1] < building_.vertices.size()));
    }
    void set_color(std::uint32_t parameter) noexcept;
    void set_texcoord(std::uint32_t parameter, const Matrix& texture) noexcept;
    // NORMAL en mode 2 : (Nx, Ny, Nz, 1,0) × matrice, la dernière ligne
    // remplacée par S et T.
    void set_normal_texcoord(std::uint32_t parameter, const Matrix& texture) noexcept;
    // Lumières actives : POLYGON_ATTR bits 0-3 du dernier BEGIN_VTXS.
    [[nodiscard]] unsigned enabled_lights() const noexcept { return attributes_ & 15U; }
    void set_polygon_attributes(std::uint32_t parameter) noexcept { pending_attributes_ = parameter; }
    void set_texture(std::uint32_t parameter) noexcept { texture_ = parameter; }
    void set_palette(std::uint32_t parameter) noexcept { palette_ = parameter & 0x1fffU; }
    void set_viewport(std::uint32_t parameter) noexcept { viewport_ = parameter; }
    void set_one_dot_depth(std::uint32_t value) noexcept { one_dot_depth_ = value & 0x7fffU; }
    void begin(std::uint32_t parameter) noexcept;
    // VTX_16 (2 paramètres) et les autres VTX (1 paramètre).
    void vertex(unsigned command, std::uint32_t first, std::uint32_t second, const Matrix& clip, const Matrix& texture);
    // POS_TEST remplace les coordonnées du dernier sommet.
    void set_position(std::int32_t x, std::int32_t y, std::int32_t z) noexcept { position_ = {x, y, z}; }
    // BOX_TEST, ses trois paramètres : X, Y, Z, largeur, hauteur, profondeur.
    [[nodiscard]] bool box_visible(std::span<const std::uint32_t> parameters, const Matrix& clip) noexcept;

    // SWAP_BUFFERS au V-Blank : le jeu rempli passe au rendu, l'autre est vidé.
    void swap(std::uint32_t parameters);
    [[nodiscard]] const PolygonRam& building() const noexcept { return building_; }
    [[nodiscard]] const PolygonRam& rendering() const noexcept { return rendering_; }
    [[nodiscard]] bool overflow() const noexcept { return overflow_; }
    void acknowledge_overflow() noexcept { overflow_ = false; }

private:
    void add_vertex(const Matrix& clip, const Matrix& texture);
    void complete(std::span<const ClipVertex> polygon, bool flip, std::size_t shared);
    using ScreenVertices = std::array<Vertex, std::tuple_size_v<decltype(Polygon::vertices)>>;
    // Le polygone découpé, à l'écran, dans `screen` ; vide s'il n'en reste rien.
    [[nodiscard]] std::span<const Vertex> project(const ClipResult& result, ScreenVertices& screen) const noexcept;
    [[nodiscard]] Vertex to_vertex(const ClipVertex& vertex) const noexcept;
    [[nodiscard]] bool hidden_one_dot(std::span<const Vertex> vertices) const noexcept;

    std::array<std::uint8_t, 3> color_{63, 63, 63};
    std::array<std::int16_t, 2> texcoord_{};  // S, T tels que TEXCOORD les a donnés
    std::array<std::int16_t, 2> texture_coordinates_{};  // après transformation
    std::array<std::int32_t, 3> position_{};
    std::uint32_t pending_attributes_{};
    std::uint32_t attributes_{};
    std::uint32_t texture_{};
    std::uint32_t palette_{};
    std::uint32_t viewport_{0xbfff'0000U};  // 0, 0, 255, 191
    std::uint32_t one_dot_depth_{0x7fff};
    // Liste en cours.
    bool in_list_{};
    unsigned primitive_{};
    std::vector<ClipVertex> pending_;  // sommets du polygone en cours
    unsigned strip_polygons_{};        // polygones déjà formés dans la bande
    bool previous_stored_whole_{};     // le précédent est en RAM, sans découpage
    std::array<std::uint16_t, 2> previous_shared_{};  // ses sommets communs avec le suivant
    PolygonRam building_;
    PolygonRam rendering_;
    std::uint64_t swaps_{};  // échanges depuis le démarrage, hors état instantané
    bool overflow_{};
    Clipper clipper_;  // tampons du découpage, hors état instantané
};

} // namespace ravenemu::nds::geometry
