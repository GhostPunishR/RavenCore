#include "ppu/display_capture.hpp"
#include "ppu/vram.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>

// Capture d'écran, d'après GBATEK (« DISPCAPCNT ») : sources, mélange,
// tailles, décalages, banque d'écriture au LCDC, début à la ligne 0 et fin à
// la ligne 192.
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;
using Line = std::array<std::uint16_t, 256>;

constexpr std::uint32_t enable = DisplayCapture::enable;
constexpr std::uint32_t full = 3U << 20U;     // 256 × 192
constexpr std::uint32_t source_b = 1U << 29U;
constexpr std::uint32_t blended = 2U << 29U;
constexpr std::uint32_t normal = 0x0001'0000U;  // DISPCNT : affichage normal

Line filled(std::uint16_t color) {
    Line line;
    line.fill(color);
    return line;
}

// Banque A au LCDC (écriture), B au LCDC (lecture de la source B).
Vram capture_vram() {
    Vram vram;
    vram.set_control(0, 0x80);
    vram.set_control(1, 0x80);
    return vram;
}

std::uint32_t at(const Vram& vram, std::uint32_t offset) { return vram.read(Vram::lcdc, offset, 2); }

void sources_test() {
    auto vram = capture_vram();
    const auto red = filled(0x001f);
    const auto layer3d = filled(0x8000);
    const auto fifo = filled(0x7c00);
    DisplayCapture capture;
    capture.write(enable | full, 0xffff'ffffU);
    capture.capture_line(5, red, layer3d, fifo, vram, normal);
    check(at(vram, (5 * 256) * 2) == 0, "pas de capture avant la ligne 0");
    capture.start_frame();
    capture.capture_line(5, red, layer3d, fifo, vram, normal);
    check(at(vram, (5 * 256 + 7) * 2) == 0x801f, "source A : l'image composée, alpha 1");
    capture.write(enable | full | (1U << 24U), 0xffff'ffffU);
    auto three_d = layer3d;
    three_d[3] = 0x03e0;
    capture.capture_line(6, red, three_d, fifo, vram, normal);
    check(at(vram, (6 * 256 + 3) * 2) == 0x83e0 && at(vram, (6 * 256 + 4) * 2) == 0, "source A en 3D : alpha 0 sur un point vide");
    // Source B, VRAM : banque B (DISPCNT bits 18-19), décalage de lecture 8000h.
    vram.write(Vram::lcdc, 0x2'0000U + 0x8000U + (7 * 256 + 1) * 2, 0x83e0, 2);
    vram.write(Vram::lcdc, 0x2'0000U + (7 * 256 + 1) * 2, 0x801f, 2);
    capture.write(enable | full | source_b | (1U << 26U), 0xffff'ffffU);
    capture.capture_line(7, red, layer3d, fifo, vram, normal | (1U << 18U));
    check(at(vram, (7 * 256 + 1) * 2) == 0x83e0, "source B : la VRAM, au décalage de lecture");
    capture.capture_line(7, red, layer3d, fifo, vram, 0x0002'0000U | (1U << 18U));
    check(at(vram, (7 * 256 + 1) * 2) == 0x801f, "mode d'affichage VRAM : décalage de lecture ignoré");
    capture.write(enable | full | source_b | (1U << 25U), 0xffff'ffffU);
    capture.capture_line(8, red, layer3d, fifo, vram, normal);
    check(at(vram, (8 * 256) * 2) == 0xfc00 && capture.reads_fifo(8), "source B : la FIFO de la RAM principale, alpha 1");
}

void blend_test() {
    auto vram = capture_vram();
    const auto red = filled(0x001f);
    const auto layer3d = filled(0x8000);
    vram.write(Vram::lcdc, 0x2'0000U + (2 * 256) * 2, 0xfc00, 2);  // bleu, alpha 1
    DisplayCapture capture;
    capture.write(enable | full | blended | 8U | (8U << 8U), 0xffff'ffffU);
    capture.start_frame();
    capture.capture_line(2, red, layer3d, red, vram, normal | (1U << 18U));
    check(at(vram, (2 * 256) * 2) == 0xbc0f, "A + B : (A × EVA + B × EVB) / 16, alpha 1");
    check(at(vram, (2 * 256 + 1) * 2) == 0x800f, "B d'alpha 0 : sa part compte pour rien");
    vram.write(Vram::lcdc, 0x2'0000U + (3 * 256) * 2, 0xffff, 2);  // blanc, alpha 1
    capture.write(enable | full | blended | 31U | (31U << 8U), 0xffff'ffffU);
    capture.capture_line(3, red, layer3d, red, vram, normal | (1U << 18U));
    check(at(vram, (3 * 256) * 2) == 0xffff, "intensité bornée à 31");
    // EVA et EVB bornés à 16 : petite intensité, 2 × 31 / 16 = 3 sans la borne.
    vram.write(Vram::lcdc, 0x2'0000U + (4 * 256) * 2, 0x8002, 2);
    capture.capture_line(4, filled(0x0040), layer3d, red, vram, normal | (1U << 18U));
    check(at(vram, (4 * 256) * 2) == 0x8042, "EVA et EVB bornés à 16");
    // Une source d'alpha 0 ne compte pas, même colorée ; EVB nul : l'alpha de B ne compte pas.
    vram.write(Vram::lcdc, 0x2'0000U + (5 * 256) * 2, 0x001f, 2);  // rouge, alpha 0
    capture.write(enable | full | blended | (16U << 8U), 0xffff'ffffU);
    capture.capture_line(5, red, filled(0x8000), red, vram, normal | (1U << 18U));
    check(at(vram, (5 * 256) * 2) == 0, "B d'alpha 0 : sa couleur ne compte pas");
    vram.write(Vram::lcdc, 0x2'0000U + (6 * 256) * 2, 0xffff, 2);
    capture.write(enable | full | blended | (1U << 24U) | 16U, 0xffff'ffffU);  // A en 3D, vide ; EVB = 0
    capture.capture_line(6, red, filled(0x8000), red, vram, normal | (1U << 18U));
    check(at(vram, (6 * 256) * 2) == 0, "A vide, EVB nul : alpha 0");
    capture.write(enable | full | blended | (8U << 8U), 0xffff'ffffU);  // EVA = 0
    capture.capture_line(2, red, layer3d, red, vram, normal | (1U << 18U));
    check(at(vram, (2 * 256 + 1) * 2) == 0, "alpha (A et EVA > 0) ou (B et EVB > 0)");
    check(!capture.reads_fifo(2), "source B en VRAM : la FIFO n'est pas lue");
}

void size_test() {
    auto vram = capture_vram();
    const auto red = filled(0x001f);
    const auto layer3d = filled(0x8000);
    DisplayCapture capture;
    capture.write(enable, 0xffff'ffffU);  // 128 × 128
    capture.start_frame();
    capture.capture_line(1, red, layer3d, red, vram, normal);
    capture.capture_line(128, red, layer3d, red, vram, normal);
    check(at(vram, 128 * 2) == 0x801f && at(vram, (128 + 127) * 2) == 0x801f && at(vram, (128 + 128) * 2) == 0,
          "128 × 128 : lignes de 128 points");
    check(at(vram, 128 * 128 * 2) == 0, "128 × 128 : la ligne 128 n'est pas capturée");
    // 128 de large, source B : la VRAM lue en lignes de 256 points, écrite en lignes de 128.
    vram.write(Vram::lcdc, 0x2'0000U + (2 * 256) * 2, 0x83e0, 2);
    capture.write(enable | source_b, 0xffff'ffffU);
    capture.capture_line(2, red, layer3d, red, vram, normal | (1U << 18U));
    check(at(vram, (2 * 128) * 2) == 0x83e0, "128 de large : source B lue sur 256 points par ligne");
    capture.write(enable | (2U << 20U), 0xffff'ffffU);  // 256 × 128
    capture.capture_line(127, red, layer3d, red, vram, normal);
    capture.capture_line(128, red, layer3d, red, vram, normal);
    check(at(vram, (127 * 256) * 2) == 0x801f && at(vram, (128 * 256) * 2) == 0, "256 × 128");
    capture.write(enable | (1U << 20U) | (3U << 18U), 0xffff'ffffU);  // 256 × 64, écriture en 18000h
    capture.capture_line(63, red, layer3d, red, vram, normal);
    capture.capture_line(64, red, layer3d, red, vram, normal);
    check(at(vram, (0x1'8000U + (63 * 256) * 2) & 0x1'ffffU) == 0x801f && at(vram, (0x1'8000U + (64 * 256) * 2) & 0x1'ffffU) == 0,
          "256 × 64, décalage d'écriture replié sur 128 Kio");
    capture.write(enable | full | (2U << 16U), 0xffff'ffffU);  // banque C, qui n'est pas au LCDC
    capture.capture_line(0, red, layer3d, red, vram, normal);
    vram.set_control(2, 0x80);
    check(at(vram, 0x4'0000U) == 0, "banque d'écriture hors du LCDC : rien n'est écrit");
}

void control_test() {
    DisplayCapture capture;
    capture.write(0xffff'ffffU, 0xffff'ffffU);
    check(capture.control() == 0xef3f'1f1fU, "DISPCAPCNT : bits inutilisés à 0");
    capture.write(enable, 0xffff'ffffU);
    capture.end_frame();
    check(capture.control() == enable, "ligne 192 sans capture commencée : le bit 31 reste");
    capture.start_frame();
    capture.end_frame();
    check(capture.control() == 0, "ligne 192 après une capture : le bit 31 retombe");
    capture.write(enable | full | source_b | (1U << 25U), 0xffff'ffffU);
    capture.start_frame();
    capture.write(0, enable);
    check(!capture.reads_fifo(0), "bit 31 remis à 0 : la capture s'arrête");
    capture.write(enable | full | (1U << 25U), 0xffff'ffffU);  // FIFO en source B, mais source A seule
    capture.start_frame();
    check(!capture.reads_fifo(0), "source A seule : la FIFO n'est pas lue");
}

} // namespace

int main() {
    sources_test();
    blend_test();
    size_test();
    control_test();
    return 0;
}
