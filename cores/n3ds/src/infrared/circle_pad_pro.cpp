#include "infrared/circle_pad_pro.hpp"

#include "infrared/crc8.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <utility>

namespace ravenemu::n3ds {

namespace {

// Une position est faite de deux nombres de douze bits. Le jeu en ôte le centre, la
// multiplie par l'échelle, puis la divise par huit pour retrouver la course du premier
// stick.
constexpr std::uint32_t center = 0x800;
constexpr int steps = 8;
constexpr float scale = 1.0F;

constexpr std::array<std::uint8_t, 3> pack(std::uint32_t x, std::uint32_t y) noexcept {
    const auto pair = y << 12U | x;
    return {static_cast<std::uint8_t>(pair), static_cast<std::uint8_t>(pair >> 8U), static_cast<std::uint8_t>(pair >> 16U)};
}
constexpr std::uint32_t position(std::int16_t axis) noexcept {
    return static_cast<std::uint32_t>(std::clamp(static_cast<int>(center) + axis * steps, 0, 0xfff));
}

// Réglage d'usine : l'accessoire en garde plusieurs exemplaires, ici tous pareils.
constexpr std::size_t calibration_size = 0x10;
constexpr std::array<std::uint8_t, calibration_size> calibration() noexcept {
    std::array<std::uint8_t, calibration_size> bytes{};
    std::ranges::copy(pack(center, center), bytes.begin() + 1);
    for (unsigned byte = 0; byte < 4; ++byte)
        bytes[4 + byte] = bytes[8 + byte] = static_cast<std::uint8_t>(std::bit_cast<std::uint32_t>(scale) >> 8U * byte);
    bytes.back() = crc8(std::span{bytes}.first(calibration_size - 1));
    return bytes;
}

} // namespace

void CirclePadPro::receive(std::span<const std::uint8_t> request, Ticks now) {
    if (request.size() < 2) return;
    // Le deuxième octet donne le délai de la réponse, en millisecondes.
    const auto delay = duration(std::int64_t{std::max<std::uint8_t>(request[1], 1)} * 1'000'000);
    const auto answer = [&](Message message) {
        answer_ = std::move(message);
        answer_time_ = after(now, delay);
    };
    switch (request[0]) {
    case 1:  // les commandes, aussi souvent que demandé
        report_period_ = delay;
        next_report_ = after(now, delay);
        break;
    case 2: {  // une partie du réglage d'usine
        if (request.size() < 6) return;
        constexpr auto kept = calibration();
        const auto offset = std::size_t{request[3]} << 8U | request[2], size = std::size_t{request[5]} << 8U | request[4];
        Message message{0x11, request[2], request[3], request[4], request[5]};
        for (std::size_t index = 0; index < size; ++index) message.push_back(kept[(offset + index) % calibration_size]);
        answer(std::move(message));
        break;
    }
    // Leur effet n'est pas connu.
    case 3: answer({0x12, 0}); break;
    case 4: answer({0x13, 0}); break;
    case 5: answer({0x14, 0}); break;
    default: break;
    }
}

CirclePadPro::Message CirclePadPro::report() const {
    constexpr std::uint32_t full_battery = 0x1f;
    const auto place = pack(position(controls_.second_stick_x), position(controls_.second_stick_y));
    // Un bouton pressé vaut 0.
    const auto released = [this](std::uint32_t wanted, unsigned bit) { return (controls_.buttons & wanted) == 0 ? 1U << bit : 0U; };
    const auto rest = full_battery | released(button::zl, 5) | released(button::zr, 6) | released(button::r, 7);
    return {0x10, place[0], place[1], place[2], static_cast<std::uint8_t>(rest), 0};
}

std::optional<CirclePadPro::Message> CirclePadPro::next_message(Ticks now) {
    if (!answer_.empty() && answer_time_ <= now) return std::exchange(answer_, {});
    if (report_period_ == 0 || next_report_ > now) return std::nullopt;
    next_report_ = std::max(after(next_report_, report_period_), now + 1);
    return report();
}

void CirclePadPro::fall_silent() noexcept {
    report_period_ = 0;
    answer_.clear();
}

} // namespace ravenemu::n3ds
