#pragma once

#include "support/big_endian.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

// Le contenu de la mémoire centrale : 4 Mio, ou 8 Mio avec l'Expansion Pak.
// Seul le dessin y accède directement ; le reste de la console passe par Rdram,
// qui attend les tracés en cours. Au-delà de sa taille, le circuit ne répond
// pas : les lectures donnent zéro et les écritures se perdent, sans miroir.
//
// Ses puces gardent neuf bits par octet. Le neuvième ne se voit que du RDP et
// de la sortie vidéo : deux bits de plus par mot de 16 bits, où vont la
// couverture des bords et la pente de la profondeur.
namespace ravenemu::n64 {

class RdramCells {
public:
    static constexpr std::size_t standard_size = 4U * 1024U * 1024U;
    static constexpr std::size_t expanded_size = 8U * 1024U * 1024U;

    explicit RdramCells(std::size_t size) : bytes_(size, 0), hidden_(size / 2U, 0) {}

    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    [[nodiscard]] std::span<std::uint8_t> bytes() noexcept { return bytes_; }
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return bytes_; }

    // `address` est aligné sur la taille de T.
    template <std::unsigned_integral T>
    [[nodiscard]] T read(std::uint32_t address) const noexcept {
        return address < bytes_.size() ? load_big_endian<T>(bytes_.data() + address) : T{0};
    }
    template <std::unsigned_integral T>
    void write(std::uint32_t address, T value) noexcept {
        if (address < bytes_.size()) store_big_endian<T>(bytes_.data() + address, value);
    }

    // Les deux bits cachés du mot de 16 bits à cette adresse.
    [[nodiscard]] std::uint8_t hidden(std::uint32_t address) const noexcept {
        return address < bytes_.size() ? hidden_[address / 2U] : std::uint8_t{0};
    }
    void write_hidden(std::uint32_t address, std::uint8_t bits) noexcept {
        if (address < bytes_.size()) hidden_[address / 2U] = bits;
    }

    // Répète un mot de 32 bits, comme le fait un remplissage du RDP : les bits
    // cachés de chaque moitié répètent son dernier bit.
    void fill(std::uint32_t address, std::uint32_t word, std::size_t count) noexcept {
        if (address >= bytes_.size()) return;
        count = std::min(count, (bytes_.size() - address) / 4U);
        std::array<std::uint8_t, 4> pattern;
        store_big_endian(pattern.data(), word);
        const std::array<std::uint8_t, 2> hidden{static_cast<std::uint8_t>(((word >> 16U) & 1U) * 3U), static_cast<std::uint8_t>((word & 1U) * 3U)};
        std::uint8_t* bytes = bytes_.data() + address;
        for (std::size_t i = 0; i < count; ++i) std::memcpy(bytes + i * 4U, pattern.data(), 4);
        std::uint8_t* bits = hidden_.data() + address / 2U;
        for (std::size_t i = 0; i < count; ++i) std::memcpy(bits + i * 2U, hidden.data(), 2);
    }

    // Octets d'un DMA, un par un hors des limites, en bloc sinon.
    void copy_in(std::uint32_t address, std::span<const std::uint8_t> source) noexcept {
        if (address >= bytes_.size()) return;
        const auto count = std::min(source.size(), bytes_.size() - address);
        std::copy_n(source.begin(), count, bytes_.begin() + static_cast<std::ptrdiff_t>(address));
    }
    void copy_out(std::uint32_t address, std::span<std::uint8_t> target) const noexcept {
        const auto count = address < bytes_.size() ? std::min(target.size(), bytes_.size() - address) : std::size_t{0};
        if (count != 0) std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(address), count, target.begin());
        std::fill(target.begin() + static_cast<std::ptrdiff_t>(count), target.end(), std::uint8_t{0});
    }

    // Les bits cachés vont par quatre paires dans un octet : un état y gagne le
    // quart de sa taille, et une paire relue ne dépasse jamais deux bits.
    template <class Archive>
    void serialize(Archive& archive) {
        std::vector<std::uint8_t> packed(hidden_.size() / 4U);
        if constexpr (!Archive::loading) {
            for (std::size_t i = 0; i < packed.size(); ++i) {
                const std::uint8_t* pairs = hidden_.data() + i * 4U;
                packed[i] = static_cast<std::uint8_t>(pairs[0] | (pairs[1] << 2U) | (pairs[2] << 4U) | (pairs[3] << 6U));
            }
        }
        archive(bytes_, packed);
        if constexpr (Archive::loading) {
            for (std::size_t i = 0; i < hidden_.size(); ++i) hidden_[i] = static_cast<std::uint8_t>((packed[i / 4U] >> ((i % 4U) * 2U)) & 3);
        }
    }

private:
    std::vector<std::uint8_t> bytes_;
    std::vector<std::uint8_t> hidden_;
};

} // namespace ravenemu::n64
