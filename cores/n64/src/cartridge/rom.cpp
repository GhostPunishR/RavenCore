#include "cartridge/rom.hpp"

#include "ravenemu/core.hpp"
#include "ravenemu/sha256.hpp"
#include "support/big_endian.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace ravenemu::n64 {
namespace {

// Le premier octet d'une cartouche est toujours 0x80 ; les trois suivants sont
// ses réglages de bus. La place de ce 0x80 donne l'ordre des octets.
void to_console_order(std::vector<std::uint8_t>& image) {
    if (image[0] == 0x80) return;
    if (image[1] == 0x80) {
        image.resize(image.size() & ~std::size_t{1});
        for (std::size_t i = 0; i < image.size(); i += 2) std::swap(image[i], image[i + 1]);
    } else if (image[3] == 0x80) {
        image.resize(image.size() & ~std::size_t{3});
        for (std::size_t i = 0; i < image.size(); i += 4) {
            std::swap(image[i], image[i + 3]);
            std::swap(image[i + 1], image[i + 2]);
        }
    } else {
        throw RomLoadError("Ce fichier n'est pas une image de cartouche Nintendo 64");
    }
}

std::string printable(std::span<const std::uint8_t> bytes) {
    std::string text;
    for (const auto byte : bytes) text.push_back(byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : ' ');
    text.erase(text.find_last_not_of(' ') + 1);
    return text;
}

// La région est la dernière lettre du code du jeu.
TvType tv_of_region(char region) noexcept {
    switch (region) {
    case 'D': case 'F': case 'H': case 'I': case 'P': case 'S': case 'U': case 'W': case 'X': case 'Y': case 'Z':
        return TvType::pal;
    case 'B':
        return TvType::mpal;
    default:
        return TvType::ntsc;
    }
}

RomHeader read_header(std::span<const std::uint8_t> image) {
    RomHeader header;
    header.entry_point = load_big_endian<std::uint32_t>(image.data() + 0x08);
    header.title = printable(image.subspan(0x20, 20));
    header.game_code = printable(image.subspan(0x3B, 4));
    header.revision = image[0x3F];
    header.tv = tv_of_region(static_cast<char>(image[0x3E]));
    return header;
}

} // namespace

Rom::Rom(std::vector<std::uint8_t> image) : image_(std::move(image)) {
    if (image_.size() < boot_size) throw RomLoadError("Image de cartouche Nintendo 64 trop courte");
    if (image_.size() > maximum_size) throw RomLoadError("Image de cartouche Nintendo 64 trop grande");
    to_console_order(image_);
    header_ = read_header(image_);
}

std::shared_ptr<const Rom> Rom::none() { return std::shared_ptr<const Rom>(new Rom); }

const std::array<std::uint8_t, 32>& Rom::hash() const {
    if (!hash_) hash_ = ravenemu::detail::sha256(image_);
    return *hash_;
}

} // namespace ravenemu::n64
