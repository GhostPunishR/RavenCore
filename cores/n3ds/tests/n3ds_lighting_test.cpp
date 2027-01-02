#include "check.hpp"
#include "gpu_lists.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <string_view>
#include <utility>

/** Éclairage par pixel : lumières, tables, relief, ombre et reflets. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

using Vector = std::array<float, 3>;
constexpr std::uint32_t light_0 = 0x140;
constexpr std::uint32_t every_table = 8U << 4U;  // configuration qui offre toutes les tables

constexpr std::uint32_t color(std::uint32_t red, std::uint32_t green, std::uint32_t blue) { return red << 20U | green << 10U | blue; }
// Flottant de 16 bits : cinq bits d'exposant, dix de fraction.
std::uint32_t to_float16(float value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    return (bits & 0x7fff'ffffU) == 0 ? 0U : bits >> 31U << 15U | ((bits >> 23U & 0xffU) - 112U) << 10U | (bits >> 13U & 0x3ffU);
}
std::uint32_t to_float20(float value) { return to_float24(value) >> 4U; }

struct Scene {
    std::array<float, 4> quaternion{0, 0, 0, 1};
    Vector view{0, 0, 1};
    CommandList list;
    Drawing drawing;

    Scene() {
        list.write(reg::lighting_enable, 1).write(reg::lighting_disable, 0).write(reg::light_count, 0).write(reg::light_order, 0);
        list.write(reg::lighting_config, every_table).write(reg::lighting_off, 0xffff'ffff).write(reg::lighting_signed, 0);
        options(1);  // direction
        direction({0, 0, 1});
    }
    void options(std::uint32_t value) { list.write(light_0 + 9U, value); }
    void direction(Vector value) {
        list.write(light_0 + 4U, to_float16(value[0]) | to_float16(value[1]) << 16U).write(light_0 + 5U, to_float16(value[2]));
    }
    // Table qui rend son entrée, de 0 à 1.
    void ramp(std::uint32_t number) {
        std::array<std::uint32_t, 256> values{};
        for (std::uint32_t index = 0; index < values.size(); ++index) values[index] = index * 16U | 8U << 12U;
        list.write(reg::lighting_index, number << 8U).burst(reg::lighting_data, values, false);
    }
    // Éclaire l'image entière et rend sa couleur : 1, la lumière diffuse ; 2, les reflets.
    Color lit(std::uint32_t source) {
        const auto real = [](float value) { return std::bit_cast<std::uint32_t>(value); };
        const std::array constant{real(0), real(view[2]), real(view[1]), real(view[0])};
        list.write(reg::vertex_program + 0x10U, 1U << 31U).burst(reg::vertex_program + 0x11U, constant, false);
        const std::array program{shader::operation(shader::move, 0, 0), shader::operation(shader::move, 1, 1),
                                 shader::operation(shader::move, 2, shader::constant), shader::end};
        const std::array descriptors{shader::descriptor()};
        Drawing::vertex_program(list, program, descriptors);
        list.write(reg::vertex_program + 0x0dU, 7).write(reg::output_count, 3);
        list.write(reg::output_map + 1U, 0x0706'0504).write(reg::output_map + 2U, 0x1f14'1312);
        Drawing::combiner(list, 0, source | source << 16U, 0, 0);
        drawing.fill(quaternion, -0.5F, std::exchange(list, {}));
        return drawing.pixel(30, 30);
    }
};

void expect(Color found, std::array<float, 4> wanted, std::string_view name) {
    const auto near = [](std::uint8_t value, float target) { return std::fabs(static_cast<float>(value) - target * 255.0F) <= 1.6F; };
    check(near(found.red, wanted[0]) && near(found.green, wanted[1]) && near(found.blue, wanted[2]) && near(found.alpha, wanted[3]), name);
}

void diffuse_test() {
    Scene scene;
    scene.direction({0, 0.6F, 0.8F});
    scene.list.write(reg::lighting_ambient, color(0, 0, 51)).write(light_0 + 2U, color(255, 128, 0)).write(light_0 + 3U, color(0, 51, 51));
    expect(scene.lit(1), {0.8F, 0.602F, 0.4F, 1}, "ambiante et diffuse");
    // Quart de tour autour de x : la normale va vers -y.
    const auto turned = [](Vector direction, std::uint32_t options) {
        Scene other;
        other.quaternion = {std::sqrt(0.5F), 0, 0, std::sqrt(0.5F)};
        other.direction(direction);
        other.options(options);
        other.list.write(light_0 + 2U, color(255, 255, 255));
        return static_cast<float>(other.lit(1).red) / 255.0F;
    };
    check(turned({0, -2, 0}, 1) > 0.99F && turned({0, 2, 0}, 1) == 0 && turned({0, 2, 0}, 3) > 0.99F, "normale tournée, deux faces");

    // Deux lumières s'ajoutent, dans l'ordre donné par le programme.
    Scene pair;
    pair.list.write(reg::light_count, 1).write(reg::light_order, 0x20).write(light_0 + 3U, color(100, 0, 0)).write(light_0 + 0x23U, color(0, 80, 0));
    expect(pair.lit(1), {100 / 255.0F, 80 / 255.0F, 0, 1}, "deux lumières");
    // Une lumière sans position ignore celle du pixel, même infinie.
    Scene far_away;
    far_away.view = {0, 0, std::numeric_limits<float>::infinity()};
    far_away.list.write(light_0 + 2U, color(255, 255, 255));
    expect(far_away.lit(1), {1, 1, 1, 1}, "lumière sans position");
    Scene off;
    off.list.write(reg::lighting_disable, 1).write(light_0 + 3U, color(100, 0, 0));
    check(off.lit(1) == Color{0, 0, 0, 0}, "éclairage coupé");
}

void distance_test() {
    // Le pixel est en (0, 0, -1) et la lumière en (0, 3, 3) : cinq de distance.
    Scene scene;
    scene.options(0);
    scene.direction({0, 3, 3});
    scene.ramp(16);
    scene.list.write(light_0 + 2U, color(255, 255, 255)).write(reg::lighting_off, 0x00ff'ffff);
    scene.list.write(light_0 + 10U, to_float20(0.25F)).write(light_0 + 11U, to_float20(0.1F));
    expect(scene.lit(1), {0.6F, 0.6F, 0.6F, 1}, "position et distance");
}

void spot_test() {
    Scene scene;
    scene.direction({0, 0.6F, 0.8F});
    scene.ramp(8);
    scene.list.write(light_0 + 3U, color(255, 255, 255)).write(reg::lighting_off, 0xffff'feff).write(reg::lighting_input, 4U << 8U);
    scene.list.write(light_0 + 6U, 0x0800U << 16U).write(light_0 + 7U, 0);  // un vers y
    expect(scene.lit(1), {0.6F, 0.6F, 0.6F, 1}, "projecteur");
}

// Reflets d'une lumière en (0 ; 0,6 ; 0,8), l'œil en face.
Color shine(const std::function<void(Scene&)>& settings) {
    Scene scene;
    scene.direction({0, 0.6F, 0.8F});
    settings(scene);
    return scene.lit(2);
}

void specular_test() {
    const auto half = 1.8F / std::sqrt(3.6F);  // cosinus entre la normale et le demi-vecteur
    expect(shine([](Scene& scene) {
               scene.ramp(0);
               scene.list.write(light_0, color(255, 0, 128)).write(reg::lighting_off, 0xfffe'ffff);
           }),
           {half, 0, half * 0.502F, 1}, "premier terme");
    expect(shine([](Scene& scene) {
               scene.ramp(1);
               scene.list.write(light_0 + 1U, color(255, 255, 255)).write(reg::lighting_off, 0xfffd'ffff);
               scene.list.write(reg::lighting_input, 3U << 4U).write(reg::lighting_scale, 7U << 4U);
           }),
           {0.4F, 0.4F, 0.4F, 1}, "second terme, autre angle et demi-échelle");
    // La configuration 0 n'a pas la table du second terme : elle vaut un.
    expect(shine([](Scene& scene) {
               scene.ramp(1);
               scene.list.write(reg::lighting_config, 0).write(light_0 + 1U, color(102, 102, 102)).write(reg::lighting_off, 0xfffd'ffff);
           }),
           {0.4F, 0.4F, 0.4F, 1}, "table absente de la configuration");
    expect(shine([](Scene& scene) {
               scene.options(1U | 4U);
               scene.list.write(light_0, color(255, 255, 255));
           }),
           {0.8F / 3.6F, 0.8F / 3.6F, 0.8F / 3.6F, 1}, "facteur géométrique");
    // Rouge et vert ont leur table, le bleu prend celle du rouge.
    expect(shine([](Scene& scene) {
               scene.ramp(6);
               scene.ramp(5);
               scene.list.write(light_0 + 1U, color(255, 255, 255)).write(reg::lighting_off, 0xff9f'ffff);
               scene.list.write(reg::lighting_input, 3U << 24U | 2U << 20U);
           }),
           {0.8F, 1, 0.8F, 1}, "réflexion par couleur");
    // Lumière derrière la surface : le reflet reste, sauf si le programme le coupe.
    const auto behind = [](std::uint32_t config) {
        return shine([config](Scene& scene) {
            scene.direction({0, 0.6F, -0.8F});
            scene.list.write(light_0, color(255, 255, 255)).write(reg::lighting_config, every_table | config);
        });
    };
    check(behind(0).red == 255 && behind(1U << 27U).red == 0, "reflets coupés derrière la surface");
}

void table_domain_test() {
    // Entrée signée : -0,8 se lit dans la seconde moitié de la table.
    const auto read = [](std::uint32_t with_sign) {
        return shine([with_sign](Scene& scene) {
            std::array<std::uint32_t, 256> values{};
            for (std::uint32_t index = 0; index < values.size(); ++index) values[index] = index < 128 ? 0x400 : 0xc00;
            values[256 - 103] = 0x800;  // de -0,8047 à -0,7969
            scene.direction({0, 0.6F, -0.8F});
            scene.list.write(reg::lighting_index, 0).burst(reg::lighting_data, values, false).write(reg::lighting_signed, with_sign);
            scene.list.write(reg::lighting_input, 3).write(light_0, color(255, 255, 255)).write(reg::lighting_off, 0xfffe'ffff);
        });
    };
    expect(read(2), {0.5F, 0.5F, 0.5F, 1}, "angle signé");
    expect(read(0), {0.75F, 0.75F, 0.75F, 1}, "valeur absolue de l'angle");
}

void tangent_test() {
    // Le demi-vecteur, vu du dessus, fait 60 degrés avec la tangente.
    expect(shine([](Scene& scene) {
               scene.direction({0.4F, 0.6928203F, 0.6F});
               scene.ramp(0);
               scene.list.write(light_0, color(255, 255, 255)).write(reg::lighting_off, 0xfffe'ffff).write(reg::lighting_input, 5);
           }),
           {0.5F, 0.5F, 0.5F, 1}, "angle avec la tangente");
}

void fresnel_test() {
    const auto alphas = [](std::uint32_t selector) {
        std::array<int, 2> found{};
        for (const std::uint32_t source : {1U, 2U}) {
            Scene scene;
            scene.view = {0.6F, 0, 0.8F};
            scene.ramp(3);
            scene.list.write(reg::lighting_config, every_table | selector << 2U).write(reg::lighting_off, 0xfff7'ffff);
            scene.list.write(reg::lighting_input, 2U << 12U);
            found[source - 1U] = scene.lit(source).alpha;
        }
        return found;
    };
    const auto near = [](int value) { return std::abs(value - 204) <= 1; };
    check(alphas(0) == std::array{255, 255} && near(alphas(1)[0]) && alphas(1)[1] == 255, "Fresnel dans la lumière diffuse");
    check(alphas(2)[0] == 255 && near(alphas(2)[1]) && near(alphas(3)[0]) && near(alphas(3)[1]), "Fresnel dans les reflets");
}

// Texture unie de l'unité 1, lue par l'éclairage seul.
void plain_texture(Scene& scene, Color texel) {
    std::array<std::uint8_t, 256> texels{};
    for (std::size_t place = 0; place < texels.size(); place += 4) pixel::Rgba8::write(&texels[place], texel);
    scene.drawing.put(Drawing::texture_address, texels);
    scene.list.write(reg::texture_config, 2).write(reg::texture_unit(1) + 1U, 8U | 8U << 16U);
    scene.list.write(reg::texture_unit(1) + 4U, Drawing::texture_address >> 3U).write(reg::texture_type(1), 0);
}

void bump_test() {
    const auto bumped = [](std::uint32_t options) {
        Scene scene;
        plain_texture(scene, {128, 204, 128, 255});  // normale (0 ; 0,6 ; 0), z à retrouver
        scene.list.write(reg::lighting_config, every_table | 1U << 28U | 1U << 22U | options).write(light_0 + 2U, color(255, 255, 255));
        return scene.lit(1);
    };
    expect(bumped(0), {0.8F, 0.8F, 0.8F, 1}, "relief, profondeur calculée");
    expect(bumped(1U << 30U), {0, 0, 0, 1}, "relief, profondeur lue");
}

void shadow_test() {
    const auto shaded = [](std::uint32_t source, std::uint32_t options) {
        Scene scene;
        plain_texture(scene, {51, 51, 51, 51});
        scene.list.write(reg::lighting_config, every_table | 1U | 1U << 24U | options).write(reg::lighting_off, 0xffff'fffe);
        scene.list.write(light_0 + 2U, color(255, 255, 255)).write(light_0, color(255, 255, 255));
        return scene.lit(source);
    };
    expect(shaded(1, 1U << 16U), {0.2F, 0.2F, 0.2F, 1}, "ombre sur la lumière diffuse");
    expect(shaded(2, 1U << 16U), {1, 1, 1, 1}, "reflets sans ombre");
    expect(shaded(2, 7U << 17U), {0.8F, 0.8F, 0.8F, 0.8F}, "ombre inversée, alpha compris");
}

} // namespace

int main() {
    diffuse_test();
    distance_test();
    spot_test();
    specular_test();
    table_domain_test();
    tangent_test();
    fresnel_test();
    bump_test();
    shadow_test();
}
