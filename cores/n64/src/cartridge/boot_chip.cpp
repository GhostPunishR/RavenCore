#include "cartridge/boot_chip.hpp"

namespace ravenemu::n64 {
namespace {

// CRC-32 usuel (polynôme 0xEDB88320), calculé sans table : 4 Kio, une fois.
std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const auto byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1U) ^ ((crc & 1U) != 0 ? 0xEDB88320U : 0U);
    }
    return ~crc;
}

} // namespace

BootChip identify_boot_chip(std::span<const std::uint8_t> boot_code) noexcept {
    switch (crc32(boot_code)) {
    case 0x6170A4A1U: return BootChip::cic_6101;
    case 0x0B050EE0U: return BootChip::cic_6103;
    case 0x98BC2C86U: return BootChip::cic_6105;
    case 0xACC8580AU: return BootChip::cic_6106;
    default: return BootChip::cic_6102; // 0x90BB6CB5, et les programmes inconnus
    }
}

} // namespace ravenemu::n64
