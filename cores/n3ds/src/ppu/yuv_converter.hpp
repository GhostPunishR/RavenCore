#pragma once

#include "dma/gapped_transfer.hpp"

#include <array>
#include <cstdint>

// Convertisseur d'images « Y2R » : une image de luminance et de chrominance, celle
// des vidéos et de l'appareil photo, devient une image en couleurs pour l'écran ou une
// texture (GBATEK, « 3DS Video Y2R Registers »).
namespace ravenemu::n3ds {

// Facteurs à huit bits de fraction, puis décalages à cinq bits de fraction. Le
// programme les donne dans cet ordre.
struct YuvCoefficients {
    template <class Archive>
    void serialize(Archive& archive) { archive(luminance, red_v, green_v, green_u, blue_u, red_offset, green_offset, blue_offset); }
    std::uint16_t luminance{}, red_v{}, green_v{}, green_u{}, blue_u{};
    std::int16_t red_offset{}, green_offset{}, blue_offset{};
    friend constexpr bool operator==(const YuvCoefficients&, const YuvCoefficients&) = default;
};
// Normes BT.601 et BT.709, puis les mêmes pour une luminance de 16 à 235.
inline constexpr std::uint32_t yuv_standard_count = 4;
[[nodiscard]] const YuvCoefficients& yuv_standard(std::uint32_t number) noexcept;

enum class YuvFormat : std::uint8_t {
    planar_422,       // trois plans ; une chrominance pour deux points
    planar_420,       // et pour deux lignes
    planar_422_wide,  // les mêmes, un octet utile sur deux
    planar_420_wide,
    packed_422,       // Y, U, Y, V
};

struct YuvConversion {
    static constexpr std::uint32_t largest_width = 1024;

    template <class Archive>
    void serialize(Archive& archive) {
        archive.choice(input, YuvFormat::packed_422);
        archive(output, rotation, tiled, width, lines, alpha, coefficients);
        archive.require(output < 4 && rotation < 4 && width % 8 == 0 && width <= largest_width && lines <= largest_width);
    }

    YuvFormat input{};
    std::uint8_t output{};     // 0 à 3 : 8888, 888, 5551, 565
    std::uint8_t rotation{};   // en quarts de tour vers la droite
    bool tiled{};              // en pavés de 8 × 8, comme une texture
    std::uint32_t width{};     // multiple de 8
    std::uint32_t lines{};
    std::uint8_t alpha{};
    YuvCoefficients coefficients{};
};
struct YuvTransfers {
    template <class Archive>
    void serialize(Archive& archive) { archive(y, u, v, packed, output); }
    GappedTransfer y, u, v, packed;
    GappedTransfer output;
};

// Convertit par bandes de huit lignes, chacune tournée à part. Faux si un transfert
// s'arrête avant la fin de l'image ; les bandes d'avant sont écrites.
[[nodiscard]] bool convert_yuv(AddressSpace& space, const YuvConversion& conversion, YuvTransfers& transfers);

} // namespace ravenemu::n3ds
