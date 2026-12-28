#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

// Son compressé « DSP-ADPCM », celui de la GameCube : des trames de huit octets,
// un en-tête puis quatorze échantillons de quatre bits. Chacun est l'écart à une
// prévision tirée des deux précédents.
namespace ravenemu::n3ds {

struct AdpcmHistory {
    template <class Archive>
    void serialize(Archive& archive) { archive(previous, before); }
    std::int16_t previous{};
    std::int16_t before{};
};

class AdpcmDecoder {
public:
    static constexpr std::uint32_t frame_bytes = 8;
    static constexpr std::uint32_t frame_samples = 14;

    // Octets qu'occupent autant d'échantillons.
    [[nodiscard]] static constexpr std::uint64_t bytes(std::uint64_t samples) noexcept {
        const auto rest = samples % frame_samples;
        return samples / frame_samples * frame_bytes + (rest == 0 ? 0 : 1 + (rest + 1) / 2);
    }

    // Huit paires, une par prévision.
    void set_coefficients(const std::array<std::int16_t, 16>& values) noexcept { coefficients_ = values; }
    void set_history(AdpcmHistory history) noexcept { history_ = history; }

    // Échantillon n° `index` ; ils se lisent dans l'ordre.
    [[nodiscard]] std::int16_t next(std::span<const std::uint8_t> input, std::uint32_t index) {
        const auto frame = input.subspan(index / frame_samples * std::size_t{frame_bytes});
        const auto place = index % frame_samples;
        const auto pair = std::size_t{(frame[0] >> 4U) & 7U} * 2;
        const auto packed = frame[1 + place / 2];
        const auto code = place % 2 == 0 ? packed >> 4U : packed & 15U;
        const auto difference = (static_cast<std::int32_t>(code ^ 8U) - 8) * (1 << (frame[0] & 15U));
        const auto expected = std::int64_t{coefficients_[pair]} * history_.previous + std::int64_t{coefficients_[pair + 1]} * history_.before;
        const auto value = (std::int64_t{difference} * 2048 + 1024 + expected) >> 11U;
        history_.before = history_.previous;
        history_.previous = static_cast<std::int16_t>(std::clamp<std::int64_t>(value, -0x8000, 0x7fff));
        return history_.previous;
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(coefficients_, history_); }

private:
    std::array<std::int16_t, 16> coefficients_{};
    AdpcmHistory history_;
};

} // namespace ravenemu::n3ds
