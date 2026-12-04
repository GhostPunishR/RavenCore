#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/renderer.hpp"
#include "ppu/vram.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>

// Polygones d'ombre, d'après GBATEK (« DS 3D Shadow Polygons ») : un sol
// opaque blanc (identifiant 5) et un volume d'ombre noir d'alpha 15, posés à
// la main dans la RAM de rendu, dans l'ordre (tri manuel).
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;

constexpr std::uint32_t floor_attributes = 0xc0U | (31U << 16U) | (5U << 24U);
constexpr std::uint32_t shadow(unsigned id) { return 0x30U | (15U << 16U) | (id << 24U); }
constexpr std::int32_t near = -2048;  // plus près que le sol (z = 0)
constexpr std::int32_t far = 2048;    // plus loin

struct Scene {
    geometry::PolygonRam ram;
    RenderRegisters registers;
    Renderer renderer;
    Vram vram;

    Scene() {
        registers.write(0x354 - 0x320, 0x7fff, 0xffffU);
        ram.swap_parameters = 1;  // l'ordre de la RAM, comme le demande GBATEK pour les ombres
    }
    void square(std::uint32_t attributes, std::array<std::uint8_t, 3> color, std::int32_t z) {
        geometry::Polygon polygon;
        polygon.attributes = attributes;
        for (const auto& [x, y] : {std::pair{0, 0}, std::pair{64, 0}, std::pair{64, 64}, std::pair{0, 64}}) {
            geometry::Vertex vertex;
            vertex.screen_x = x;
            vertex.screen_y = y;
            vertex.clip = {0, 0, z, 4096};
            vertex.color = color;
            polygon.vertices[polygon.count++] = static_cast<std::uint16_t>(ram.vertices.size());
            ram.vertices.push_back(vertex);
        }
        ram.polygons.push_back(polygon);
    }
    void floor() { square(floor_attributes, {63, 63, 63}, 0); }
    void mask(std::int32_t z) { square(shadow(0), {0, 0, 0}, z); }
    void shade(std::int32_t z, unsigned id = 1) { square(shadow(id), {0, 0, 0}, z); }
    // Rouge du point (10, ligne 180) après le rendu, mélange activé.
    unsigned red() {
        renderer.render(ram, 8, registers, vram);
        return renderer.pixel(10, 180).color[0];
    }
};

void volume_test() {
    Scene inside;  // le sol entre l'arrière (plus loin) et l'avant (plus près) du volume
    inside.mask(far);
    inside.shade(near);
    inside.floor();
    check(inside.red() == 31, "sol dans le volume : ombré, avant tracé après le sol opaque");
    Scene before;  // volume entier devant le sol : le masque passe, le pochoir bloque l'ombre
    before.floor();
    before.mask(-1024);
    before.shade(near);
    check(before.red() == 63, "volume devant le sol : pas d'ombre");
    check(before.renderer.pixel(10, 180).depth == 0x80'0000U && before.renderer.pixel(10, 180).polygon_id == 5,
          "le masque n'écrit ni couleur, ni profondeur, ni identifiant");
    Scene behind;  // volume entier derrière le sol : l'avant échoue au test de profondeur
    behind.floor();
    behind.mask(far);
    behind.shade(far);
    check(behind.red() == 63, "volume derrière le sol : pas d'ombre");
}

void identifier_test() {
    Scene self;  // même identifiant que le sol : l'objet ne s'ombre pas lui-même
    self.floor();
    self.mask(far);
    self.shade(near, 5);
    check(self.red() == 63, "ombre de l'identifiant du point : pas dessinée");
    Scene once;  // deux ombres de même identifiant : une fois
    once.floor();
    once.shade(near, 1);
    once.shade(near, 1);
    check(once.red() == 31, "ombres superposées de même identifiant : une seule");
    Scene twice;
    twice.floor();
    twice.shade(near, 1);
    twice.shade(near, 2);
    check(twice.red() == 15, "identifiants différents : deux ombres");
}

void stencil_test() {
    Scene reset;  // le rendu vide le pochoir : une seconde ombre sans masque passe
    reset.floor();
    reset.mask(-1024);
    reset.shade(near, 1);
    reset.shade(near, 2);
    check(reset.red() == 31, "le rendu d'ombre vide le pochoir qu'il a lu");
    Scene frame;  // le pochoir repart vide à chaque image
    frame.floor();
    frame.mask(-1024);
    frame.red();
    frame.ram.polygons.pop_back();
    frame.shade(near);
    check(frame.red() == 31, "pochoir vidé au début de l'image");
}

} // namespace

int main() {
    volume_test();
    identifier_test();
    stencil_test();
    return 0;
}
