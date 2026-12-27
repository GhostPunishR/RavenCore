#include "disk/drive_firmware.hpp"

#include "support/big_endian.hpp"

#include <cstddef>
#include <utility>
#include <vector>

namespace ravenemu::n64 {
namespace {

// Réglages de bus d'un lecteur, en tête de sa mémoire comme sur une cartouche.
constexpr std::uint32_t header_word = 0x80270740;
// L'instruction par laquelle les jeux reconnaissent la présence d'un lecteur.
constexpr std::size_t signature_offset = 0x1010;
constexpr std::uint32_t signature = 0x2129FFF8;
constexpr std::size_t region_offset = 0x9FF00;
constexpr std::uint8_t japan_mark = 0xC3;
constexpr std::uint8_t america_mark = 0x04;

// Les lecteurs de développement étaient japonais.
constexpr std::uint8_t region_mark(DiskRegion region) noexcept { return region == DiskRegion::america ? america_mark : japan_mark; }

} // namespace

bool firmware_fits(const Rom& firmware, DiskRegion region) noexcept {
    const auto bytes = firmware.bytes();
    return bytes.size() > region_offset && bytes[region_offset] == region_mark(region)
        && load_big_endian<std::uint32_t>(bytes.data() + signature_offset) == signature;
}

std::shared_ptr<const Rom> blank_firmware(DiskRegion region) {
    std::vector<std::uint8_t> image(firmware_end - firmware_base);
    store_big_endian(image.data(), header_word);
    store_big_endian(image.data() + signature_offset, signature);
    image[region_offset] = region_mark(region);
    return std::make_shared<const Rom>(std::move(image));
}

std::uint8_t firmware_seed(const Rom& firmware) noexcept { return firmware.bytes()[region_offset] == america_mark ? 0xDE : 0xDD; }

} // namespace ravenemu::n64
