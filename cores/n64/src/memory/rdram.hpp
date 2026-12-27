#pragma once

#include "memory/drawing_claims.hpp"
#include "memory/rdram_cells.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>

// La mémoire centrale, vue de toute la console sauf du dessin : un accès à un
// bloc où le RDP n'a pas fini attend qu'il le rende.
namespace ravenemu::n64 {

class Rdram {
public:
    static constexpr std::size_t standard_size = RdramCells::standard_size;
    static constexpr std::size_t expanded_size = RdramCells::expanded_size;

    explicit Rdram(std::size_t size = expanded_size) : cells_(size), claims_(size) {}

    [[nodiscard]] std::size_t size() const noexcept { return cells_.size(); }
    // Pour le dessin, et pour réserver ce qu'il touchera.
    [[nodiscard]] RdramCells& cells() noexcept { return cells_; }
    [[nodiscard]] DrawingClaims& claims() noexcept { return claims_; }

    // Toute la mémoire, tracés finis.
    [[nodiscard]] std::span<std::uint8_t> bytes() noexcept {
        claims_.finish();
        claims_.mark_all_changed();
        return cells_.bytes();
    }

    // `address` est aligné sur la taille de T.
    template <std::unsigned_integral T>
    [[nodiscard]] T read(std::uint32_t address) const noexcept {
        if (address >= cells_.size()) return T{0};
        claims_.before_read(address);
        return cells_.read<T>(address);
    }
    template <std::unsigned_integral T>
    void write(std::uint32_t address, T value) noexcept {
        if (address >= cells_.size()) return;
        claims_.before_write(address);
        cells_.write<T>(address, value);
    }
    [[nodiscard]] std::uint8_t hidden(std::uint32_t address) const noexcept {
        if (address >= cells_.size()) return 0;
        claims_.before_read(address);
        return cells_.hidden(address);
    }

    // Octets d'un DMA.
    void copy_in(std::uint32_t address, std::span<const std::uint8_t> source) noexcept {
        each_block(address, source.size(), [this](std::size_t at) { claims_.before_write(at); });
        cells_.copy_in(address, source);
    }
    void copy_out(std::uint32_t address, std::span<std::uint8_t> target) const noexcept {
        each_block(address, target.size(), [this](std::size_t at) { claims_.before_read(at); });
        cells_.copy_out(address, target);
    }

    // Appelle `visit(adresse, octets)` pour chaque bloc changé depuis la
    // dernière fois. Un bloc où l'on dessine encore attend la fois suivante.
    template <class Visit>
    void visit_changes(Visit visit) {
        claims_.visit_changes([&](std::size_t address) {
            visit(address, std::span<const std::uint8_t>{cells_.bytes()}.subspan(address, DrawingClaims::block_size));
        });
    }

    template <class Archive>
    void serialize(Archive& archive) {
        claims_.finish();
        archive(cells_);
        if constexpr (Archive::loading) claims_.mark_all_changed();
    }

private:
    template <class Touch>
    void each_block(std::size_t address, std::size_t count, Touch touch) const noexcept {
        const std::size_t end = std::min(address + count, cells_.size());
        for (; address < end; address = (address / DrawingClaims::block_size + 1U) * DrawingClaims::block_size) touch(address);
    }

    RdramCells cells_;
    mutable DrawingClaims claims_; // lire peut attendre
};

} // namespace ravenemu::n64
