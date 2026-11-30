#include "gameboy/video.hpp"

#include "gameboy/options.hpp"

#include <array>
#include <cmath>
#include <cstddef>

namespace ravenemu::libretro {

namespace {

// Correction LCD des consoles couleur, la même que RavenEmu Android (réglée à
// l'œil, pas d'après les mesures d'un écran) : environ 28 % de désaturation
// vers la luminance Rec. 709, puis le gamma 1,15 d'un écran réfléchissant.
const std::array<std::uint8_t, 256> lcd_gamma = [] {
    std::array<std::uint8_t, 256> table{};
    for (std::size_t value = 0; value < table.size(); ++value)
        table[value] = static_cast<std::uint8_t>(std::lround(255.0 * std::pow(static_cast<double>(value) / 255.0, 1.15)));
    return table;
}();
std::uint32_t lcd_corrected(std::uint32_t pixel) {
    const int r = static_cast<int>((pixel >> 16U) & 255U);
    const int g = static_cast<int>((pixel >> 8U) & 255U);
    const int b = static_cast<int>(pixel & 255U);
    const int luma = (54 * r + 183 * g + 19 * b) >> 8;
    // 72/256 du chemin vers la luminance : un mélange, toujours entre 0 et 255.
    const auto channel = [luma](int value) -> std::uint32_t {
        return lcd_gamma[static_cast<std::size_t>(value + (((luma - value) * 72) >> 8))];
    };
    return channel(r) << 16U | channel(g) << 8U | channel(b);
}

} // namespace

void blend_output() {
    if (blending == Blending::off) return;
    if (blend_history.size() != output_frame.size()) blend_history = output_frame;
    for (std::size_t i = 0; i < output_frame.size(); ++i) {
        const auto current = output_frame[i];
        const auto previous = blend_history[i];
        std::uint32_t blended = 0;
        for (unsigned shift = 0; shift < 24; shift += 8) {
            const auto now = (current >> shift) & 0xffU;
            const auto before = (previous >> shift) & 0xffU;
            blended |= (blending == Blending::mix ? (now + before + 1) / 2 : (now * 5 + before * 3 + 4) / 8) << shift;
        }
        output_frame[i] = blended;
        blend_history[i] = blending == Blending::mix ? current : blended;
    }
}
// Width of the image sent to the frontend: the players side by side.
unsigned output_width() {
    return core ? static_cast<unsigned>(core->video_spec().width) * static_cast<unsigned>(players.size()) : width;
}
void refresh_video() {
    if (!core || !video_cb) return;
    const auto spec = core->video_spec();
    const auto columns = static_cast<std::size_t>(spec.width);
    const auto stride = static_cast<std::size_t>(output_width());
    for (std::size_t index = 0; index < players.size(); ++index) {
        const auto& player = players[index];
        const bool indexed = player.core->framebuffer_format() == ravenemu::FramebufferFormat::indexed_4;
        const auto* source = player.native_frame.data();
        for (std::size_t row = 0; row < player.native_frame.size() / columns; ++row) {
            auto* line = output_frame.data() + row * stride + index * columns;
            for (std::size_t column = 0; column < columns; ++column) {
                const auto pixel = static_cast<std::uint32_t>(*source++);
                line[column] =
                    indexed ? shades[pixel & 3U] : lcd_correction ? lcd_corrected(pixel) : (pixel & 0x00ffffffU);
            }
        }
    }
    blend_output();
    video_cb(output_frame.data(), static_cast<unsigned>(stride), static_cast<unsigned>(spec.height),
             stride * sizeof(std::uint32_t));
}

} // namespace ravenemu::libretro
