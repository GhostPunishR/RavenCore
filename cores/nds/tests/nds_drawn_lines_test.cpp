#include "machine/machine.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <cstdint>
#include <random>
#include <vector>

/**
 * Lignes et rendus 3D réutilisés (drawn_lines.hpp, render_thread.hpp), lignes
 * dessinées sur un fil (line_thread.hpp) : deux machines reçoivent les mêmes
 * écritures, l'une réutilise ce qui n'a pas changé et confie le reste à ses
 * fils, l'autre redessine tout sur-le-champ, et leurs images doivent rester
 * identiques.
 */
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t loop = 0xeafffffeU;  // b .

std::uint32_t word(std::mt19937& random) { return static_cast<std::uint32_t>(random()); }

// Une écriture de 8, 16 ou 32 bits de l'ARM9.
struct Write {
    std::uint32_t address;
    std::uint32_t value;
    unsigned width;
};

struct Console {
    explicit Console(bool redraw) : redraws(redraw) {
        machine.set_threaded(!redraw);
        const auto put = [&](std::uint32_t address, std::uint32_t value, unsigned width) { write({address, value, width}); };
        put(0x0400'0240U, 0x81U, 1);  // VRAM A : fonds du moteur A
        put(0x0400'0241U, 0x82U, 1);  // B : objets du moteur A
        put(0x0400'0242U, 0x84U, 1);  // C : fonds du moteur B
        put(0x0400'0243U, 0x84U, 1);  // D : objets du moteur B
        for (const auto engine : {0U, 0x1000U}) {
            put(0x0400'0000U + engine, 0x0001'1f44U, 4);  // mode 4, tous les fonds, objets
            // Cartes et tuiles dans les 8 premiers Kio, les fonds affines devant.
            put(0x0400'0008U + engine, 0x0102'0003U, 4);
            put(0x0400'000cU + engine, 0x4200'0201U, 4);
            put(0x0400'0020U + engine, 0x0000'0100U, 4);
            put(0x0400'0024U + engine, 0x0100'0000U, 4);
            put(0x0400'0030U + engine, 0x0000'0100U, 4);
            put(0x0400'0034U + engine, 0x0100'0000U, 4);
        }
        std::mt19937 random{7};
        for (const auto area : {0x0600'0000U, 0x0620'0000U, 0x0640'0000U, 0x0660'0000U})
            for (std::uint32_t offset = 0; offset < 0x2000; offset += 4) put(area + offset, word(random), 4);
        for (std::uint32_t offset = 0; offset < 0x800; offset += 4) {
            put(0x0500'0000U + offset, word(random), 4);
            put(0x0700'0000U + offset, word(random), 4);
        }
    }

    void write(const Write& access) {
        auto& bus = machine.bus9;
        if (access.width == 1) bus.write8(access.address, access.value & 0xffU);
        else if (access.width == 2) bus.write16(access.address, access.value & 0xffffU);
        else bus.write32(access.address, access.value);
    }
    void run(Cycles cycles) {
        forget();
        machine.run_for(cycles);
    }
    void run_frame() {
        forget();
        machine.run_frame();
    }
    void forget() {
        if (!redraws) return;
        machine.hw.drawn_a.forget();
        machine.hw.drawn_b.forget();
        machine.hw.render_thread.forget();
    }

    bool redraws;
    Machine machine{build_test_rom("####", {loop}, {loop})};
};

// Un triangle plein à l'écran, puis SWAP_BUFFERS.
std::vector<Write> triangle(std::uint32_t color) {
    std::vector<Write> writes{{0x0400'0580U, 0xbfff'0000U, 4}, {0x0400'0440U, 0, 4}, {0x0400'0454U, 0, 4},
                              {0x0400'0440U, 1, 4},           {0x0400'0454U, 0, 4}, {0x0400'04a4U, 0x001f'00c0U, 4},
                              {0x0400'0480U, color, 4},       {0x0400'0500U, 0, 4}};
    for (const auto xy : {0xf000'f000U, 0xf000'1000U, 0x1000'0000U}) {
        writes.push_back({0x0400'048cU, xy, 4});
        writes.push_back({0x0400'048cU, 0, 4});
    }
    writes.push_back({0x0400'0540U, 0, 4});
    return writes;
}

// Ce qu'un jeu change entre deux lignes : palettes, OAM, VRAM, registres,
// projection des banques, écran de chaque moteur, 3D, capture.
std::vector<Write> change(std::mt19937& random) {
    const auto engine = (word(random) & 1U) * 0x1000U;
    const auto value = word(random);
    const auto offset = word(random) & 0x7fcU;
    switch (random() % 14) {
    case 0: return {{0x0500'0000U + offset, value, 4}};
    case 1: return {{0x0700'0000U + offset, value, 4}};
    case 2: return {{0x0600'0000U + engine * 0x200U + offset, value, 4}};
    case 3: return {{0x0640'0000U + engine * 0x200U + offset, value, 2}};
    case 4: return {{0x0400'0010U + engine + (offset & 0xcU), value, 4}};               // défilement
    case 5: return {{0x0400'0028U + engine + (offset & 0x14U), value & 0x000f'ffffU, 4}};  // points de référence
    case 6: return {{0x0400'0040U + engine + (offset & 0xcU), value, 4}};               // fenêtres, mosaïque
    case 7: return {{0x0400'0050U + engine, value, 4}};                                 // effets
    case 8: return {{0x0400'006cU + engine, value & 0xc007U, 2}};                       // luminosité, jusqu'à 7/16
    case 9: return {{0x0400'0304U, (value & 0x8000U) | 0x020fU, 2}};                    // POWCNT1
    case 10: return {{0x0400'0240U, value % 3 == 0 ? 0x80U : 0x81U, 1}};                // banque A retirée ou rendue
    case 11: return triangle(value & 0x7fffU);
    case 12: return {{0x0400'0350U, value & 0x001f'ffffU, 4}, {0x0400'0060U, value & 0xc3fU, 2}};  // fond 3D, DISP3DCNT
    default:  // mode d'affichage, BG0 en 3D ou non ; capture du moteur A dans la banque C
        if ((value & 3U) == 0)
            return {{0x0400'0242U, 0x80U, 1}, {0x0400'0064U, 0x8032'0010U, 4}};
        return {{0x0400'0000U + engine, 0x0000'1f44U | ((1U + value % 5 / 4) << 16U) | (engine == 0 ? value & 8U : 0U), 4}};
    }
}

void same_images_test() {
    std::mt19937 random{20'261'223};
    Console reused{false};
    Console redrawn{true};
    auto different = 0U;
    std::vector<std::uint32_t> previous;
    std::vector<std::uint8_t> state;
    for (unsigned frame = 0; frame < 240; ++frame) {
        // Une image sur deux est tranquille, comme dans un jeu à 30 images par seconde.
        const auto changes = frame % 2 == 0 ? 1 + random() % 4 : 0U;
        for (unsigned index = 0; index < changes; ++index) {
            const Cycles wait = random() % (LcdTiming::frame_cycles / 4);
            const auto writes = change(random);
            for (auto* console : {&reused, &redrawn}) {
                console->run(wait);
                for (const auto& access : writes) console->write(access);
            }
        }
        if (frame == 100) state = reused.machine.save_state();
        if (frame == 151)
            for (auto* console : {&reused, &redrawn}) console->machine.load_state(state);
        reused.run_frame();
        redrawn.run_frame();
        check(reused.machine.frame() == redrawn.machine.frame(), "image identique, réutilisée ou redessinée");
        if (previous != reused.machine.frame()) ++different;
        previous = reused.machine.frame();
    }
    check(different > 60, "la scène change");
    check(reused.machine.save_state() == redrawn.machine.save_state(), "état identique, réutilisé ou redessiné");
}

// Sans écriture, rien n'est redessiné ; un SWAP_BUFFERS, un registre du rendu
// ou une banque de VRAM font refaire le rendu 3D, et lui seul la ligne du
// moteur A.
void reuse_test() {
    Console console{false};
    auto& machine = console.machine;
    console.write({0x0400'0000U, 0x0001'0108U, 4});  // BG0 en 3D
    for (const auto& access : triangle(0x001fU)) console.write(access);
    for (unsigned frame = 0; frame < 3; ++frame) machine.run_frame();
    const auto image = machine.hw.render_thread.image();
    // Une couleur posée dans l'image y reste tant que la ligne n'est pas redessinée.
    constexpr std::uint32_t mark = 0xff12'3456U;
    const auto a = Hardware::screen_pixels + 50 * 256;  // moteur A en bas (POWCNT1 bit 15 à 0)
    const auto b = std::size_t{50} * 256;
    const auto mark_lines = [&] { machine.hw.frame[a] = machine.hw.frame[b] = mark; };
    mark_lines();
    machine.run_frame();
    check(machine.hw.render_thread.image() == image && machine.hw.frame[a] == mark && machine.hw.frame[b] == mark,
          "rien n'a changé : ni rendu 3D, ni ligne");
    const auto redrawn = [&](std::initializer_list<Write> writes) {
        for (const auto& access : writes) console.write(access);
        mark_lines();
        machine.run_frame();
        machine.run_frame();
        return std::pair{machine.hw.frame[a] != mark, machine.hw.frame[b] != mark};
    };
    check(redrawn({{0x0400'0540U, 0, 4}}) == std::pair{true, false} && machine.hw.render_thread.image() == image + 1,
          "SWAP_BUFFERS : la 3D et le moteur A");
    check(redrawn({{0x0400'0350U, 0x001f'7fffU, 4}}) == std::pair{true, false} && machine.hw.render_thread.image() == image + 2,
          "CLEAR_COLOR : la 3D et le moteur A");
    check(redrawn({{0x0620'0000U, 1, 2}}) == std::pair{false, true} && machine.hw.render_thread.image() == image + 2,
          "fond du moteur B : lui seul");
    check(redrawn({{0x0500'0000U, 1, 2}}) == std::pair{true, true} && machine.hw.render_thread.image() == image + 2,
          "palette : les deux moteurs");
    check(redrawn({{0x0700'0000U, 1, 2}}) == std::pair{true, true} && machine.hw.render_thread.image() == image + 2,
          "OAM : les deux moteurs");
    check(redrawn({{0x0400'0246U, 0x80U, 1}}) == std::pair{true, true} && machine.hw.render_thread.image() == image + 3,
          "VRAMCNT : tout");
    // Mode 6 : BG0 est la 3D sans DISPCNT bit 3.
    redrawn({{0x0400'0000U, 0x0001'0106U, 4}});
    check(redrawn({{0x0400'0540U, 0, 4}}) == std::pair{true, false}, "mode 6, SWAP_BUFFERS : le moteur A");
}

// Ce que l'écran ou la capture lit hors des sources comptées : la VRAM
// affichée telle quelle, l'image du moteur A pendant une capture, et des
// points de référence écrits en cours d'image, qui changent la suivante.
void special_lines_test() {
    Console console{false};
    auto& machine = console.machine;
    const auto a = Hardware::screen_pixels + 100 * 256;
    console.write({0x0400'0243U, 0x80U, 1});  // banque D au LCDC
    console.write({0x0400'0000U, 0x000e'0000U, 4});  // mode 2, banque D
    console.write({0x0686'0000U + 100 * 512, 0x001fU, 2});
    machine.run_frame();
    machine.run_frame();
    check(machine.frame()[a] == 0xffff'0000U, "VRAM affichée");
    console.write({0x0686'0000U + 100 * 512, 0x7c00U, 2});
    machine.run_frame();
    check(machine.frame()[a] == 0xff00'00ffU, "VRAM affichée, réécrite au LCDC : la ligne la suit");

    console.write({0x0400'0000U, 0x0001'0000U, 4});  // mode 1, sans calque : la couleur de fond
    console.write({0x0500'0000U, 0x03e0U, 2});
    machine.run_frame();
    machine.run_frame();
    console.write({0x0400'0064U, 0x8033'0010U, 4});  // capture du moteur A dans la banque D
    machine.run_frame();
    check(machine.bus9.read16(0x0686'0000U + 100 * 512) == 0x83e0U, "image inchangée, mais capturée");

    // BG2 affine : à la ligne 96, BG2Y repart de 0 pour le reste de l'image.
    console.write({0x0400'0000U, 0x0001'0404U, 4});
    console.write({0x0400'002cU, 0, 4});
    machine.run_frame();
    machine.run_frame();
    const auto straight = machine.frame();
    machine.run_for((LcdTiming::lines - LcdTiming::visible_lines + 96) * LcdTiming::line_cycles);
    console.write({0x0400'002cU, 0, 4});
    machine.run_frame();
    check(machine.frame() != straight, "BG2Y réécrit en cours d'image");
    machine.run_frame();
    check(machine.frame() == straight, "image suivante : mêmes registres, mais points de référence d'origine");
}

// Une écriture à la ligne 100 : les lignes déjà commencées, encore en attente
// sur leur fil, gardent l'ancien contenu, et les suivantes prennent le nouveau.
void middle_of_frame_test() {
    Console console{false};
    auto& machine = console.machine;
    const auto fill = [&](std::uint32_t address, std::uint32_t bytes, std::uint32_t value) {
        for (std::uint32_t offset = 0; offset < bytes; offset += 4) console.write({address + offset, value, 4});
    };
    // Moteur B, écran du haut : BG0 de tuiles 0 en 16 couleurs, et un objet de 64 × 64.
    console.write({0x0400'1000U, 0x0001'1110U, 4});
    console.write({0x0400'1008U, 0x0000'0100U, 2});  // tuiles à 0, carte à 0x800
    fill(0x0620'0800U, 0x800, 0);
    fill(0x0660'0000U, 64 * 32, 0x3333'3333U);
    fill(0x0700'0400U, 0x400, 0x0200'0200U);  // objets éteints
    console.write({0x0700'0400U, 0x0000'0200U, 4});
    console.write({0x0500'0400U, 0x001f'0000U, 4});  // couleurs 1, 2 et 3 : rouge, vert, bleu
    console.write({0x0500'0404U, 0x7c00'03e0U, 4});
    console.write({0x0500'0604U, 0x7c00'0000U, 4});  // couleur 3 des objets : bleu
    constexpr auto red = 0xffff'0000U;
    constexpr auto green = 0xff00'ff00U;
    constexpr auto blue = 0xff00'00ffU;
    const auto pixel = [&](unsigned x, unsigned y) { return machine.frame()[y * 256 + x]; };
    const auto split = [&](const std::vector<Write>& before, const std::vector<Write>& after) {
        for (const auto& access : before) console.write(access);
        machine.run_for((LcdTiming::lines - LcdTiming::visible_lines + 100) * LcdTiming::line_cycles);
        check(machine.hw.lcd.line() == 100 && machine.hw.line_thread.busy(), "ligne 100 commencée, lignes en attente");
        for (const auto& access : after) console.write(access);
        machine.run_frame();
    };
    std::vector<Write> tile_red;
    std::vector<Write> tile_green;
    for (std::uint32_t row = 0; row < 8; ++row) {
        tile_red.push_back({0x0620'0000U + row * 4, 0x1111'1111U, 4});
        tile_green.push_back({0x0620'0000U + row * 4, 0x2222'2222U, 4});
    }
    machine.run_frame();
    split(tile_red, tile_green);
    check(pixel(200, 0) == red && pixel(200, 100) == red && pixel(200, 101) == green && pixel(200, 191) == green,
          "VRAM : ligne 100 à l'ancienne, ligne 101 à la nouvelle");
    split(tile_red, {{0x0500'0402U, 0x7c00U, 2}});  // la couleur 1 devient bleue
    check(pixel(200, 100) == red && pixel(200, 101) == blue, "palette : ligne 100 à l'ancienne, ligne 101 à la nouvelle");
    // Objet de 64 × 64 en (0, 70), déplacé en x = 128 à la ligne 100.
    split({{0x0500'0402U, 0x001fU, 2}, {0x0700'0400U, 0xc000'0000U | 70U, 4}, {0x0700'0404U, 0, 2}},
          {{0x0700'0402U, 0xc000U | 128U, 2}});
    check(pixel(10, 69) == red && pixel(10, 100) == blue && pixel(130, 100) == red && pixel(10, 101) == red && pixel(130, 101) == blue,
          "OAM : ligne 100 à l'ancienne, ligne 101 à la nouvelle");
}

} // namespace

int main() {
    same_images_test();
    reuse_test();
    special_lines_test();
    middle_of_frame_test();
    return 0;
}
