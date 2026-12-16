#include "machine/machine.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

/**
 * Rendu 3D sur un fil à part (render_thread.hpp) : deux machines jouent la
 * même scène, l'une avec le fil, l'autre sans, et doivent rester identiques
 * octet pour octet, images et états instantanés.
 *
 * La scène : l'ARM9 tourne dans une boucle de calcul (il n'attend jamais),
 * et chaque image, la DMA de géométrie (mode 7) envoie quelques centaines de
 * triangles texturés, opaques puis translucides, depuis une liste en RAM
 * principale. Pendant le rendu, entre la ligne 214 et l'image suivante,
 * l'hôte écrit comme le ferait le CPU : CLEAR_COLOR, puis VRAMCNT pour
 * changer la texture, et prend ou relit un état.
 */
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

const std::initializer_list<std::uint32_t> busy_arm9{
    0xe2800001U,  // .Lloop: add r0, r0, #1
    0xe0211000U,  //         eor r1, r1, r0
    0xe2522001U,  //         subs r2, r2, #1
    0xeafffffbU,  //         b .Lloop
};
constexpr std::uint32_t idle_arm7 = 0xeafffffeU;  // b .

constexpr std::uint32_t lists = 0x0210'0000U;  // deux listes de commandes, une image sur deux
constexpr std::uint32_t list_bytes = 0x4'0000U;
constexpr unsigned triangles = 400;

// Une ligne après le début du rendu, et assez loin pour qu'il soit en cours.
constexpr Cycles into_render = (Machine::render_3d_line - LcdTiming::visible_lines + 8) * LcdTiming::line_cycles;

std::uint32_t texel(unsigned x, unsigned y, unsigned pattern) noexcept {
    return 0x8000U | (((x * 7U) ^ (y * 13U) ^ pattern) & 0x7fffU);
}

class Scene {
public:
    explicit Scene(bool threaded) {
        machine.hw.render_thread.set_threaded(threaded);
        auto& bus = machine.bus9;
        write_texture(0);
        bus.write32(0x0400'0000U, 0x0001'0108U);  // DISPCNT : affichage normal, BG0 en 3D
        // DISP3DCNT : textures, mélange des translucides, contours et
        // brouillard, qui finissent chaque ligne après les polygones.
        bus.write32(0x0400'0060U, 0xa9U | (2U << 8U));
        bus.write32(0x0400'0350U, 0x001f'2108U);  // CLEAR_COLOR : alpha 31, identifiant 0
        bus.write32(0x0400'0354U, 0x7fffU);       // CLEAR_DEPTH : le plus loin
        bus.write32(0x0400'0330U, 0x7c00'03e0U);  // EDGE_COLOR 0 et 1
        bus.write32(0x0400'0358U, 0x0010'7c1fU);  // FOG_COLOR
        bus.write32(0x0400'035cU, 0x4000U);       // FOG_OFFSET
        for (std::uint32_t offset = 0; offset < 0x20; offset += 4)  // FOG_TABLE croissante
            bus.write32(0x0400'0360U + offset, 0x0302'0100U + offset * 0x0101'0101U);
        for (const auto mode : {0U, 1U}) {
            bus.write32(0x0400'0440U, mode);  // MTX_MODE, MTX_IDENTITY
            bus.write32(0x0400'0454U, 0);
        }
        machine.run_frame();  // jusqu'au V-Blank, où commence chaque image de la scène
    }

    // Banque A au LCDC, texture de 64 × 64 en couleurs directes, puis
    // emplacement de texture 0.
    void write_texture(unsigned pattern) {
        auto& bus = machine.bus9;
        bus.write8(0x0400'0240U, 0x80);
        for (unsigned y = 0; y < 64; ++y)
            for (unsigned x = 0; x < 64; ++x) bus.write16(0x0680'0000U + (y * 64 + x) * 2, texel(x, y, pattern));
        bus.write8(0x0400'0240U, 0x83);
    }

    // Liste de l'image `frame` : la moitié des triangles opaques, l'autre
    // d'alpha 20, puis SWAP_BUFFERS ; envoyée par la DMA 0 de l'ARM9.
    void submit(unsigned frame) {
        const auto start = lists + (frame & 1U) * list_bytes;
        auto at = start;
        const auto put = [&](std::uint32_t word) {
            store(machine.hw.memory.main(at), word, 4);
            at += 4;
        };
        std::uint32_t seed = 0x1234'5678U + frame * 0x9e37'79b9U;
        const auto next = [&] {
            seed = seed * 1'664'525U + 1'013'904'223U;
            return seed >> 16U;
        };
        const auto coordinate = [&] { return static_cast<std::uint32_t>(static_cast<std::int32_t>(next() % 0x2000U) - 0x1000) & 0xffffU; };
        for (const auto alpha : {31U, 20U}) {
            put(0x0040'2a29U);  // POLYGON_ATTR, TEXIMAGE_PARAM, BEGIN_VTXS
            put((alpha << 16U) | ((alpha == 31 ? 9U : 12U) << 24U) | 0x80c0U);  // identifiant, brouillard
            put((7U << 26U) | (3U << 23U) | (3U << 20U) | (3U << 16U));  // directe, 64 × 64, répétée
            put(0);                                                       // triangles
            for (unsigned triangle = 0; triangle < triangles / 2; ++triangle) {
                put(0x2322'2322U);  // TEXCOORD, VTX_16, TEXCOORD, VTX_16
                for (unsigned vertex = 0; vertex < 2; ++vertex) {
                    put((next() & 0x3ffU) | ((next() & 0x3ffU) << 16U));
                    put(coordinate() | (coordinate() << 16U));
                    put(coordinate());
                }
                put(0x0000'2322U);  // TEXCOORD, VTX_16
                put((next() & 0x3ffU) | ((next() & 0x3ffU) << 16U));
                put(coordinate() | (coordinate() << 16U));
                put(coordinate());
            }
        }
        put(0x50U);  // SWAP_BUFFERS : translucides triés, profondeur en Z
        put(0);
        auto& bus = machine.bus9;
        bus.write32(0x0400'00b0U, start);
        bus.write32(0x0400'00b4U, 0x0400'0400U);  // GXFIFO
        // Mots de 32 bits, destination fixe, départ par le FIFO de géométrie.
        bus.write32(0x0400'00b8U, ((at - start) / 4) | (2U << 21U) | (1U << 26U) | (7U << 27U) | (1U << 31U));
    }

    Machine machine{build_test_rom("####", busy_arm9, {idle_arm7})};
};

// L'image n'est pas le seul plan arrière : la scène dessine bien.
bool drawn(const std::vector<std::uint32_t>& frame) {
    unsigned colors = 0;
    for (std::size_t index = Hardware::screen_pixels; index < frame.size() && colors < 2; ++index)
        colors = frame[index] != frame[Hardware::screen_pixels] ? 2 : 1;
    return colors == 2;
}

void same_frames_test() {
    Scene threaded{true};
    Scene direct{false};
    check(threaded.machine.hw.render_thread.threaded() && !direct.machine.hw.render_thread.threaded(), "un fil, puis aucun");
    std::vector<std::uint8_t> middle_state;
    for (unsigned frame = 0; frame < 12; ++frame) {
        for (auto* scene : {&threaded, &direct}) {
            scene->submit(frame);
            scene->machine.run_for(into_render);
        }
        check(threaded.machine.hw.render_thread.busy() && !direct.machine.hw.render_thread.busy(),
              "ligne 222 : le rendu du fil est lancé, pas encore attendu");
        for (auto* scene : {&threaded, &direct}) {
            auto& bus = scene->machine.bus9;
            // Écrits pendant le rendu, ils ne valent que pour l'image suivante.
            if (frame == 3) bus.write32(0x0400'0350U, 0x001f'7c00U);
            if (frame == 5) scene->write_texture(0x1555U);
        }
        if (frame == 5) check(!threaded.machine.hw.render_thread.busy(), "VRAMCNT écrit : le rendu en cours attendu d'abord");
        if (frame == 7) {
            middle_state = threaded.machine.save_state();
            check(middle_state == direct.machine.save_state(), "état pris pendant le rendu : identique avec ou sans fil");
        }
        for (auto* scene : {&threaded, &direct}) scene->machine.run_frame();
        check(threaded.machine.frame() == direct.machine.frame(), "image identique avec ou sans fil");
        // Liste de l'image N : échangée au V-Blank suivant, rendue, puis affichée.
        if (frame >= 1) check(drawn(threaded.machine.frame()), "les triangles sont dessinés");
    }
    check(threaded.machine.save_state() == direct.machine.save_state(), "état final identique avec ou sans fil");

    // Un état relu pendant un rendu en cours : le rendu est attendu, puis
    // l'image et la suite sont celles de la machine sans fil.
    Scene restored{true};
    restored.submit(0);
    restored.machine.run_for(into_render);
    check(restored.machine.hw.render_thread.busy(), "rendu en cours avant la relecture");
    restored.machine.load_state(middle_state);
    Scene replay{false};
    replay.machine.load_state(middle_state);
    for (unsigned frame = 8; frame < 12; ++frame) {
        for (auto* scene : {&restored, &replay}) {
            if (frame > 8) {
                scene->submit(frame);
                scene->machine.run_for(into_render);
            }
            scene->machine.run_frame();
        }
        check(restored.machine.frame() == replay.machine.frame(), "après la relecture : image identique avec ou sans fil");
    }
}

// Le fil coupé puis rendu en cours de partie : l'image ne change pas.
void toggle_test() {
    Scene toggled{true};
    Scene direct{false};
    for (unsigned frame = 0; frame < 6; ++frame) {
        for (auto* scene : {&toggled, &direct}) {
            scene->submit(frame);
            scene->machine.run_for(into_render);
        }
        toggled.machine.hw.render_thread.set_threaded(frame % 2 == 1);
        check(!toggled.machine.hw.render_thread.busy(), "fil changé : le rendu en cours attendu d'abord");
        for (auto* scene : {&toggled, &direct}) scene->machine.run_frame();
        check(toggled.machine.frame() == direct.machine.frame(), "fil coupé ou rendu : image identique");
    }
}

bool same_pixels(const Renderer& a, const Renderer& b) {
    for (unsigned y = 0; y < Renderer::height; ++y)
        for (unsigned x = 0; x < Renderer::width; ++x) {
            const auto& p = a.pixel(x, y);
            const auto& q = b.pixel(x, y);
            if (p.color != q.color || p.alpha != q.alpha || p.depth != q.depth || p.polygon_id != q.polygon_id ||
                p.edge != q.edge || p.fog != q.fog)
                return false;
        }
    return true;
}

// Les registres sont recopiés au lancement : les changer juste après, avant
// que le fil ne les lise, ne change pas l'image. Contours et brouillard les
// lisent en fin de ligne.
void registers_copied_test() {
    Scene scene{false};
    for (unsigned frame = 0; frame < 2; ++frame) {
        scene.submit(frame);
        scene.machine.run_frame();
    }
    const auto& hw = scene.machine.hw;
    const auto& ram = hw.geometry.polygons().rendering();
    check(!ram.polygons.empty(), "RAM de rendu remplie par la scène");
    constexpr std::uint32_t display_control = 0xa9U | (2U << 8U);  // textures, mélange, contours, brouillard
    auto registers = hw.render_registers;
    registers.write(0x38, 0x001f'03e0U, ~0U);  // FOG_COLOR
    registers.write(0x10, 0x7c00'001fU, ~0U);  // EDGE_COLOR 0 et 1
    const auto reference = std::make_unique<Renderer>();
    reference->render(ram, display_control, registers, hw.vram);
    const auto renderer = std::make_unique<Renderer>();
    RenderThread thread{*renderer};
    for (int round = 0; round < 20; ++round) {
        auto changed = registers;
        thread.start(ram, display_control, changed, hw.vram);
        for (std::uint32_t offset = 0; offset < 0xa0; offset += 4) changed.write(offset, 0x5555'5555U, ~0U);
        thread.finish();
        check(same_pixels(*renderer, *reference), "registres changés pendant le rendu : l'image de ceux du lancement");
    }
}

} // namespace

int main() {
    same_frames_test();
    toggle_test();
    registers_copied_test();
    return 0;
}
