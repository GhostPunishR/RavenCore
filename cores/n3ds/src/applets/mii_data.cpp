#include "applets/mii_data.hpp"

#include "applets/record.hpp"
#include "services/owner_profile.hpp"

#include <string>

namespace ravenemu::n3ds {

namespace {

constexpr std::size_t name_room = 10;

// Range des champs de quelques bits à la suite, le premier dans les bits de poids faible.
class BitPacker {
public:
    BitPacker& add(std::uint32_t value, unsigned bits) noexcept {
        packed_ |= (value & ((1U << bits) - 1U)) << used_;
        used_ += bits;
        return *this;
    }
    [[nodiscard]] std::uint32_t value() const noexcept { return packed_; }

private:
    std::uint32_t packed_{};
    unsigned used_{};
};

} // namespace

std::uint16_t mii_checksum(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t sum = 0;
    for (const auto byte : bytes) {
        sum ^= std::uint32_t{byte} << 8U;
        for (int bit = 0; bit < 8; ++bit) sum = (sum << 1U ^ ((sum & 0x8000U) != 0 ? 0x1021U : 0U)) & 0xffffU;
    }
    return static_cast<std::uint16_t>(sum);
}

std::vector<std::uint8_t> owner_mii() {
    Record mii{std::vector<std::uint8_t>(0x60)};
    mii.set<std::uint8_t>(0x00, 3);         // version
    mii.set<std::uint8_t>(0x01, 1);         // copie permise
    mii.set<std::uint8_t>(0x03, 3 << 4);    // créé sur une 3DS
    mii.set<std::uint64_t>(0x04, 1);        // console, puis numéro du Mii : non nuls
    mii.set<std::uint32_t>(0x0c, 0x0100'0090);
    const std::u16string name(owner_name.begin(), owner_name.end());
    mii.set_text(0x1a, name_room, name);
    mii.set<std::uint8_t>(0x2e, 0x40);      // taille et corpulence moyennes
    mii.set<std::uint8_t>(0x2f, 0x40);
    // Visage : première forme de chaque trait, à des tailles et des places médianes.
    mii.set(0x34, BitPacker{}.add(2, 6).add(0, 3).add(4, 4).add(3, 3).add(4, 5).add(2, 4).add(12, 5).value());             // yeux
    mii.set(0x38, BitPacker{}.add(6, 5).add(0, 3).add(4, 4).add(3, 3).add(0, 1).add(6, 4).add(2, 4).add(10, 5).value());   // sourcils
    mii.set(0x3c, static_cast<std::uint16_t>(BitPacker{}.add(1, 5).add(4, 4).add(9, 5).value()));                          // nez
    mii.set(0x3e, static_cast<std::uint16_t>(BitPacker{}.add(23, 6).add(0, 3).add(4, 4).add(3, 3).value()));               // bouche
    mii.set(0x40, static_cast<std::uint16_t>(BitPacker{}.add(13, 5).value()));                                             // sa place
    mii.set(0x42, static_cast<std::uint16_t>(BitPacker{}.add(0, 3).add(0, 3).add(4, 4).add(10, 5).value()));               // barbe
    mii.set(0x44, static_cast<std::uint16_t>(BitPacker{}.add(0, 4).add(0, 3).add(4, 4).add(10, 5).value()));               // lunettes
    mii.set(0x46, static_cast<std::uint16_t>(BitPacker{}.add(0, 1).add(4, 4).add(2, 5).add(20, 5).value()));               // grain de beauté
    mii.set_text(0x48, name_room, name);    // auteur
    const auto sum = mii_checksum(std::span{mii.bytes()}.first(0x5e));
    mii.set(0x5e, static_cast<std::uint16_t>(sum << 8U | sum >> 8U));
    return mii.bytes();
}

} // namespace ravenemu::n3ds
