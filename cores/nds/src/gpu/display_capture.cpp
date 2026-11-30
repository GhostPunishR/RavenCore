#include "gpu/display_capture.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::nds {

namespace {

constexpr std::array<unsigned, 4> capture_widths{128, 256, 256, 256};
constexpr std::array<unsigned, 4> capture_heights{128, 64, 128, 192};

// Une couleur de 15 bits et son alpha de 1 bit.
struct Source {
    std::uint32_t color{};
    std::uint32_t alpha{};
};

std::uint16_t mix(Source a, Source b, unsigned eva, unsigned evb) noexcept {
    std::uint32_t result = 0;
    for (unsigned shift = 0; shift < 15; shift += 5) {
        const auto value = (((a.color >> shift) & 31U) * a.alpha * eva + ((b.color >> shift) & 31U) * b.alpha * evb) / 16U;
        result |= std::min(31U, value) << shift;
    }
    const auto alpha = (a.alpha != 0 && eva > 0) || (b.alpha != 0 && evb > 0);
    return static_cast<std::uint16_t>(result | (alpha ? 0x8000U : 0U));
}

} // namespace

bool DisplayCapture::capturing(unsigned line) const noexcept {
    return active_ && (control_ & enable) != 0 && line < capture_heights[(control_ >> 20U) & 3U];
}

bool DisplayCapture::reads_fifo(unsigned line) const noexcept {
    return capturing(line) && (control_ & 0x0200'0000U) != 0 && ((control_ >> 29U) & 3U) != 0;
}

void DisplayCapture::capture_line(unsigned line, std::span<const std::uint16_t, width> graphics, std::span<const std::uint16_t, width> layer3d,
                                  std::span<const std::uint16_t, width> fifo, Vram& vram, std::uint32_t display_control) const noexcept {
    if (!capturing(line)) return;
    const auto columns = capture_widths[(control_ >> 20U) & 3U];
    const auto eva = std::min(control_ & 31U, 16U);
    const auto evb = std::min((control_ >> 8U) & 31U, 16U);
    const auto select = (control_ >> 29U) & 3U;
    const auto source_3d = (control_ & 0x0100'0000U) != 0;
    const auto source_fifo = (control_ & 0x0200'0000U) != 0;
    const auto read_bank = (display_control >> 18U) & 3U;
    const auto vram_display = ((display_control >> 16U) & 3U) == 2;
    const auto read_offset = vram_display ? 0U : ((control_ >> 26U) & 3U) * 0x8000U;
    const auto write_bank = (control_ >> 16U) & 3U;
    const auto write_offset = ((control_ >> 18U) & 3U) * 0x8000U;
    for (unsigned x = 0; x < columns; ++x) {
        const Source a = source_3d ? Source{layer3d[x] & 0x7fffU, (layer3d[x] & 0x8000U) == 0 ? 1U : 0U} : Source{graphics[x] & 0x7fffU, 1U};
        Source b{fifo[x] & 0x7fffU, 1U};
        if (!source_fifo) {
            const auto value = vram.bank_halfword(read_bank, (read_offset + (line * width + x) * 2U) & 0x1'ffffU);
            b = {value & 0x7fffU, static_cast<std::uint32_t>(value >> 15U)};
        }
        std::uint16_t result{};
        if (select == 0) result = static_cast<std::uint16_t>(a.color | (a.alpha << 15U));
        else if (select == 1) result = static_cast<std::uint16_t>(b.color | (b.alpha << 15U));
        else result = mix(a, b, eva, evb);
        vram.write(Vram::lcdc, write_bank * 0x2'0000U + ((write_offset + (line * columns + x) * 2U) & 0x1'ffffU), result, 2);
    }
}

} // namespace ravenemu::nds
