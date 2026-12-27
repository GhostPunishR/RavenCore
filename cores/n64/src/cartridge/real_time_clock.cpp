#include "cartridge/real_time_clock.hpp"

#include "support/big_endian.hpp"

#include <algorithm>

namespace ravenemu::n64 {
namespace {

// Bits du premier octet, puis du deuxième, du bloc 0.
constexpr std::uint8_t protect_memory = 0x01;
constexpr std::uint8_t protect_time = 0x02;
constexpr std::uint8_t stop = 0x04;

constexpr std::uint8_t stopped_status = 0x80;
constexpr std::uint8_t hours_of_24 = 0x80; // toujours levé avec l'heure

} // namespace

bool has_real_time_clock(const Rom& rom) noexcept {
    if (!rom.present()) return false;
    const auto image = rom.bytes();
    if (image[0x3C] == 'E' && image[0x3D] == 'D') return (image[0x3F] & 1U) != 0; // convention « ED »
    return image[0x3C] == 'A' && image[0x3D] == 'F';
}

bool RealTimeClock::stopped() const noexcept { return (control()[1] & stop) != 0; }
std::uint8_t RealTimeClock::status() const noexcept { return stopped() ? stopped_status : std::uint8_t{0}; }

// La sauvegarde vient d'un fichier : une valeur folle est ramenée dans les bornes.
Seconds RealTimeClock::stored() const noexcept {
    const auto value = static_cast<Seconds>(load_big_endian<std::uint64_t>(saved_.data() + 2 * block_size));
    return std::clamp(value, -furthest_date, furthest_date);
}
void RealTimeClock::store(Seconds seconds) noexcept { store_big_endian(saved_.data() + 2 * block_size, static_cast<std::uint64_t>(seconds)); }

JoybusReply RealTimeClock::answer(std::span<const std::uint8_t> sent) noexcept {
    if (!present_) return {};
    switch (static_cast<JoybusCommand>(sent[0])) {
    case JoybusCommand::identify_clock: return {0x00, 0x10, status()};
    case JoybusCommand::read_clock: return sent.size() < 2 ? JoybusReply{} : read(sent[1]);
    case JoybusCommand::write_clock:
        if (sent.size() < 2 + block_size) return {};
        write(sent[1], sent.subspan(2, block_size));
        return {status()};
    default: return {};
    }
}

JoybusReply RealTimeClock::read(std::uint8_t block) const noexcept {
    JoybusReply reply;
    reply.length = block_size + 1;
    reply.bytes[block_size] = status();
    if (block == 0) std::ranges::copy(control(), reply.bytes.begin());
    if (block == 1) std::ranges::copy(memory(), reply.bytes.begin());
    if (block == 2) {
        const auto time = stopped() ? stored() : clock_.now() + stored();
        const auto date = to_date(time);
        const auto years = date.year - 1900;
        reply = {to_bcd(date.second), to_bcd(date.minute), static_cast<std::uint8_t>(to_bcd(date.hour) | hours_of_24), to_bcd(date.day),
                 static_cast<std::uint8_t>(weekday(time)), to_bcd(date.month), to_bcd(years % 100), to_bcd(years / 100), status()};
    }
    return reply;
}

void RealTimeClock::write(std::uint8_t block, std::span<const std::uint8_t> data) noexcept {
    if (block == 0) {
        const bool was_stopped = stopped();
        std::ranges::copy(data, control().begin());
        if (stopped() && !was_stopped) store(clock_.now() + stored());
        if (!stopped() && was_stopped) store(stored() - clock_.now());
    }
    if (block == 1 && (control()[0] & protect_memory) == 0) std::ranges::copy(data, memory().begin());
    if (block == 2 && (control()[0] & protect_time) == 0) write_time(data);
}

// Une date qui n'existe pas est ignorée.
void RealTimeClock::write_time(std::span<const std::uint8_t> data) noexcept {
    const DateTime date{.year = 1900 + from_bcd(data[7]) * 100 + from_bcd(data[6]),
                        .month = from_bcd(data[5]),
                        .day = from_bcd(data[3]),
                        .hour = from_bcd(data[2] & 0x7FU),
                        .minute = from_bcd(data[1]),
                        .second = from_bcd(data[0])};
    const auto seconds = to_seconds(date);
    if (seconds) store(stopped() ? *seconds : *seconds - clock_.now());
}

} // namespace ravenemu::n64
