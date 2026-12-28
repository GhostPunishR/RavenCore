#include "infrared/received_packets.hpp"

#include "infrared/crc8.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

void write_words(const SharedBlock& memory, std::uint32_t offset, std::span<const std::uint32_t> words) {
    std::vector<std::uint8_t> bytes(words.size_bytes());
    std::memcpy(bytes.data(), words.data(), bytes.size());
    memory.write(offset, bytes);
}

std::vector<std::uint8_t> wrap(std::uint8_t network, std::span<const std::uint8_t> payload) {
    constexpr std::uint8_t mark = 0xa5, long_size = 0x40;
    std::vector<std::uint8_t> packet{mark, network};
    const auto size = payload.size();
    if (size < long_size) {
        packet.push_back(static_cast<std::uint8_t>(size));
    } else {
        packet.push_back(static_cast<std::uint8_t>(size >> 8U | long_size));
        packet.push_back(static_cast<std::uint8_t>(size));
    }
    packet.insert(packet.end(), payload.begin(), payload.end());
    packet.push_back(crc8(packet));
    return packet;
}

} // namespace

bool ReceivedPackets::add(const SharedBlock& memory, std::uint8_t network, std::span<const std::uint8_t> payload) {
    constexpr std::size_t largest_payload = 0x3fff;
    if (payload.size() > largest_payload || sizes_.size() == capacity_) return false;
    const auto packet = wrap(network, payload);
    if (packet.size() > room() - used_) return false;
    const auto size = static_cast<std::uint32_t>(packet.size());
    const auto entry = (first_ + static_cast<std::uint32_t>(sizes_.size())) % capacity_;
    const auto bytes = begin_ + capacity_ * entry_size;
    const auto before_end = std::min(size, room() - next_byte_);
    memory.write(bytes + next_byte_, std::span{packet}.first(before_end));
    memory.write(bytes, std::span{packet}.subspan(before_end));
    write_words(memory, begin_ + entry * entry_size, std::array{next_byte_, size});
    next_byte_ = (next_byte_ + size) % room();
    used_ += size;
    sizes_.push_back(size);
    show(memory);
    return true;
}

void ReceivedPackets::release(const SharedBlock& memory, std::uint32_t count) {
    const auto read = std::min(count, static_cast<std::uint32_t>(sizes_.size()));
    for (std::uint32_t index = 0; index < read; ++index) used_ -= sizes_[index];
    sizes_.erase(sizes_.begin(), sizes_.begin() + static_cast<std::ptrdiff_t>(read));
    if (capacity_ != 0) first_ = (first_ + read) % capacity_;
    show(memory);
}

// Rang du premier, rang où ira le prochain, et leur nombre.
void ReceivedPackets::show(const SharedBlock& memory) const {
    if (!shows_info_) return;
    const auto count = static_cast<std::uint32_t>(sizes_.size());
    write_words(memory, begin_ - info_size, std::array{first_, (first_ + count) % capacity_, count});
}

} // namespace ravenemu::n3ds
