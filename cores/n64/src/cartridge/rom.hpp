#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Image d'une cartouche. Trois ordres d'octets circulent : celui de la console
// (.z64), par mots de 32 bits retournés (.n64) et par paires échangées (.v64).
// Les quatre premiers octets, les mêmes sur toutes les cartouches, disent
// lequel ; l'image est remise dans l'ordre de la console.
namespace ravenemu::n64 {

enum class TvType : std::uint8_t { pal = 0, ntsc = 1, mpal = 2 };

struct RomHeader {
    std::uint32_t entry_point = 0; // adresse virtuelle du programme
    std::string title;
    std::string game_code; // quatre lettres ; la dernière est la région
    std::uint8_t revision = 0;
    TvType tv = TvType::ntsc;
};

class Rom {
public:
    static constexpr std::size_t header_size = 0x40;
    static constexpr std::size_t boot_size = 0x1000; // en-tête et programme de démarrage
    static constexpr std::size_t maximum_size = 0xFC00000; // du bas de la zone à la PIF

    // Lève RomLoadError si ce n'est pas une image de cartouche N64.
    explicit Rom(std::vector<std::uint8_t> image);
    // Le port de la cartouche, vide : un disque 64DD se joue seul.
    [[nodiscard]] static std::shared_ptr<const Rom> none();

    [[nodiscard]] bool present() const noexcept { return !image_.empty(); }

    [[nodiscard]] const RomHeader& header() const noexcept { return header_; }
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return image_; }

    // SHA-256 de l'image, calculé à la première demande.
    [[nodiscard]] const std::array<std::uint8_t, 32>& hash() const;

    // Lit deux octets, comme le bus de la cartouche. Sans rien au bout, le bus
    // garde l'adresse basse qu'on vient d'y poser.
    [[nodiscard]] std::uint16_t read16(std::uint32_t offset) const noexcept {
        if (offset + 1U >= image_.size()) return static_cast<std::uint16_t>(offset);
        return static_cast<std::uint16_t>((image_[offset] << 8U) | image_[offset + 1U]);
    }

private:
    Rom() = default;

    std::vector<std::uint8_t> image_;
    RomHeader header_;
    mutable std::optional<std::array<std::uint8_t, 32>> hash_;
};

} // namespace ravenemu::n64
