#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/anti_aliasing.hpp"
#include "ppu/raster/polygon_outline.hpp"
#include "ppu/raster/polygon_painter.hpp"
#include "ppu/raster/render_pixel.hpp"
#include "ppu/raster/render_registers.hpp"
#include "ppu/raster/span_points.hpp"
#include "ppu/raster/texture_row.hpp"
#include "ppu/vram.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Rendu 3D (GBATEK, « DS 3D Overview », « DS 3D Rear-Plane », « DS 3D Polygon
// Attributes », « DS 3D Toon, Edge, Fog, Alpha-Blending, Anti-Aliasing », «
// DS 3D Final 2D Output ») : une image de 256 × 192 points, refaite à la
// ligne 214 de chaque image depuis la RAM de rendu, et lue en BG0 par le
// moteur A.
// - plan arrière : CLEAR_COLOR (couleur, alpha, identifiant) et CLEAR_DEPTH
//   (15 bits étendus à 24 : X × 200h + ((X + 1) / 8000h) × 1FFh), ou, avec
//   DISP3DCNT bit 14, des bitmaps de 256 × 256 points dans les emplacements
//   de texture 2 (couleur, alpha sur 1 bit) et 3 (profondeur), décalés par
//   CLRIMAGE_OFFSET et répétés ; l'identifiant reste celui de CLEAR_COLOR ;
// - polygones opaques (alpha 31) et en fil de fer (alpha 0 : seuls les bords,
//   à l'alpha 31) dans l'ordre de la RAM, puis translucides (1 à 30), triés
//   par Y sauf avec SWAP_BUFFERS bit 0 ;
// - test de profondeur : plus proche, ou égal à ±200h près (POLYGON_ATTR bit
//   14) ; un translucide n'écrit sa profondeur qu'avec le bit 11 ;
// - test alpha (DISP3DCNT bit 2, ALPHA_TEST_REF) ;
// - mélange des translucides (DISP3DCNT bit 3) : (P × (A + 1) + F × (31 - A))
//   / 32, alpha max(P, F) ; sans mélange si le point du dessous a l'alpha 0 ;
// - un point translucide ne se dessine pas sur un point où le dernier point
//   translucide dessiné a le même identifiant (POLYGON_ATTR bits 24-29 ;
//   GBATEK, « Anti-Aliasing » : le même identifiant empêche normalement de
//   mêler deux fois) ; un point opaque efface cet identifiant ;
// - textures (DISP3DCNT bit 0, texture_sampler.hpp) et couleurs des sommets
//   interpolées (rasterizer.hpp), mêlées selon le mode du polygone
//   (texture_blend.hpp) : l'alpha devient propre à chaque point. Un point
//   d'alpha 0 n'est pas dessiné ; un point translucide se mêle au tampon. Les
//   polygones à texture A3I5 ou A5I3 sont tracés avec les translucides.
// - polygones d'ombre (mode 3, GBATEK « DS 3D Shadow Polygons ») : ceux
//   d'identifiant 0 (le masque) marquent le tampon de pochoir là où ils
//   passent le test de profondeur, sans rien dessiner ; les autres (le rendu)
//   se dessinent là où ce tampon est vide, puis le vident, et seulement sur
//   un point d'un autre identifiant.
// Choix de RavenCore, faute de détail dans GBATEK :
// - le tri des translucides se fait par ligne du haut, puis par ligne du bas,
//   l'ordre de la RAM départageant les égalités ;
// - CLRIMAGE_OFFSET : X en bits 0-7, Y en bits 8-15 (0 à 255) ;
// - le rendu d'une ombre vide le pochoir de chaque point qu'il couvre, avant
//   le test de profondeur ; l'ombre prend la couleur du mode modulation ;
// - les points opaques et ceux des ombres écrivent leur identifiant, les
//   autres points translucides non (GBATEK : seuls les translucides qui
//   écrivent la profondeur dérangent les contours) ; ces derniers le gardent
//   à part, pour la règle du même identifiant, que les ombres ne suivent pas
//   (elles ont la leur) ; elle vaut aussi sans mélange.
// Taille des polygones (GBATEK, « Polygon Size », rasterizer.hpp) : pleine
// taille pour les fils de fer, les opaques avec contours ou anticrénelage
// (DISP3DCNT bits 5 et 4), les translucides avec mélange (bit 3) ; petite
// taille sinon.
// Fin d'image : contours (edge_marking.hpp), anticrénelage (DISP3DCNT bit 4,
// anti_aliasing.hpp : couverture des points opaques et couche du dessous,
// gardées pendant le tracé), puis brouillard (fog.hpp) ; le brouillard de
// chaque point vient du plan arrière (CLEAR_COLOR bit 15, ou bit 15 du bitmap
// de profondeur), puis de POLYGON_ATTR bit 15, remplacé par un point opaque,
// et en ET logique pour un point translucide.
// Le rendu se fait d'un bloc (render), par bandes de lignes (begin, puis
// advance), ou par bandes tracées en même temps par plusieurs fils (begin, puis
// trace et finish), aux mêmes points : chaque point reçoit les mêmes fragments,
// dans le même ordre des polygones.
namespace ravenemu::nds {

class Renderer {
public:
    // État instantané (state/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(pixels_);
    }
    static constexpr unsigned width = render_width;
    static constexpr unsigned height = render_height;
    static constexpr std::uint16_t transparent = 0x8000;  // point vide pour la composition 2D

    using Pixel = RenderPixel;

    void render(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers, const Vram& vram) {
        begin(ram, display_control, registers, vram);
        advance(height);
    }
    // Rendu par bandes : ce qu'il lit reste valable et inchangé jusqu'à la
    // dernière ligne (render_thread.hpp).
    void begin(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers, const Vram& vram);
    // Trace les lignes jusqu'à `end` exclue (au plus `height`), et rend le
    // nombre de lignes finies, contours et brouillard compris : une de moins
    // que les lignes tracées tant que la suivante ne l'est pas.
    unsigned advance(unsigned end);

    // Tampons de travail d'un fil qui trace, réutilisés d'une image à l'autre.
    class Tracer {
        friend class Renderer;
        std::uint64_t image_{};                         // celle de `rows_`
        std::vector<std::optional<OutlineRows>> rows_;  // lignes couvertes par chaque polygone, cherchées à sa première bande
        SpanPoints points_;
        TextureRow texels_;
    };
    // Trace les lignes [row_begin, row_end[, sans contours ni brouillard. Des
    // bandes distinctes se tracent dans n'importe quel ordre, et en même temps
    // avec chacune son Tracer.
    void trace(Tracer& tracer, unsigned row_begin, unsigned row_end);
    // Finit ce qui peut l'être quand les lignes jusqu'à `traced` exclue sont
    // tracées, et rend le nombre de lignes finies, comme `advance` ; un seul
    // fil à la fois.
    unsigned finish(unsigned traced);
    // Ligne en BGR555 ; `transparent` là où l'alpha est nul.
    void line(unsigned row, std::span<std::uint16_t, width> out) const noexcept;
    // Ligne en BGR555 et alpha de ses points (0 à 31).
    void line(unsigned row, std::span<std::uint16_t, width> out, std::span<std::uint8_t, width> alpha) const noexcept;
    [[nodiscard]] const Pixel& pixel(unsigned x, unsigned y) const noexcept { return pixels_[y * width + x]; }

private:
    using Frame = RenderFrame;

    // Un polygone dans l'ordre du tracé, et ses lignes à l'écran.
    struct Entry {
        const geometry::Polygon* polygon;
        int top;
        int bottom;
    };

    void clear(const Frame& frame, unsigned row_begin, unsigned row_end) noexcept;
    void draw(const Entry& entry, Tracer& tracer, std::optional<OutlineRows>& rows, unsigned row_begin, unsigned row_end);

    std::array<Pixel, width * height> pixels_{};
    std::array<std::uint8_t, width * height> stencil_{};  // tampon de pochoir des ombres
    // Identifiant du dernier point translucide de chaque point, ou
    // RenderTarget::no_translucent_id ; hors état instantané, comme le pochoir : l'état
    // attend la fin du rendu (render_thread.hpp).
    std::array<std::uint8_t, width * height> translucent_ids_{};
    // Anticrénelage, hors état instantané : alloué une fois, au premier rendu
    // qui l'active, pour ne pas alourdir le rendu des jeux qui s'en passent.
    std::vector<CoveredPixel> covered_;
    Tracer tracer_;  // du rendu sans fils ; hors état instantané
    // Image en cours, hors état instantané : RAM de rendu, ce que lit le
    // rendu, ordre du tracé (opaques dans l'ordre de la RAM, puis
    // translucides triés), lignes tracées et finies.
    const geometry::PolygonRam* ram_{};
    std::optional<Frame> frame_;
    std::vector<Entry> order_;
    std::vector<std::pair<std::pair<int, int>, Entry>> translucents_;
    std::uint64_t image_{};  // rendus commencés
    unsigned drawn_{};
    unsigned finished_{};
};

} // namespace ravenemu::nds
