#pragma once

#include "cartridge/rom.hpp"
#include "cartridge/save_data.hpp"
#include "machine/wall_clock.hpp"
#include "serial/joybus.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

// L'horloge à pile d'une cartouche, sur le même canal que l'EEPROM. Un seul jeu
// du commerce en a une, Dōbutsu no Mori. Elle se lit et s'écrit par blocs de
// 8 octets : le 0 la commande, le 1 est une mémoire libre, le 2 est l'heure.
//
// RavenCore garde l'écart entre l'heure du jeu et celle de l'hôte : l'heure
// avance donc aussi quand la console est éteinte, comme avec la pile.
namespace ravenemu::n64 {

// Le jeu Dōbutsu no Mori, ou un jeu amateur dont l'en-tête la demande.
[[nodiscard]] bool has_real_time_clock(const Rom& rom) noexcept;

class RealTimeClock {
public:
    RealTimeClock(std::span<std::uint8_t, SaveData::clock_size> saved, const WallClock& clock, bool present) noexcept
        : saved_(saved), clock_(clock), present_(present) {}

    [[nodiscard]] JoybusReply answer(std::span<const std::uint8_t> sent) noexcept;

private:
    static constexpr std::size_t block_size = 8;

    // Dans la sauvegarde : le bloc 0, le bloc 1, puis l'écart avec l'hôte. À
    // l'arrêt, c'est l'heure elle-même.
    [[nodiscard]] std::span<std::uint8_t, block_size> control() const noexcept { return saved_.first<block_size>(); }
    [[nodiscard]] std::span<std::uint8_t, block_size> memory() const noexcept { return saved_.subspan<block_size, block_size>(); }
    [[nodiscard]] bool stopped() const noexcept;
    [[nodiscard]] Seconds stored() const noexcept;
    void store(Seconds seconds) noexcept;
    [[nodiscard]] std::uint8_t status() const noexcept;

    [[nodiscard]] JoybusReply read(std::uint8_t block) const noexcept;
    void write(std::uint8_t block, std::span<const std::uint8_t> data) noexcept;
    void write_time(std::span<const std::uint8_t> data) noexcept;

    std::span<std::uint8_t, SaveData::clock_size> saved_;
    const WallClock& clock_;
    bool present_;
};

} // namespace ravenemu::n64
