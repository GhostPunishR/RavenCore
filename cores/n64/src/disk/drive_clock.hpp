#pragma once

#include "machine/wall_clock.hpp"

#include <cstdint>

// L'horloge à pile du lecteur 64DD. Les jeux la lisent et la règlent en trois
// mots de deux nombres décimaux : année et mois, jour et heure, minutes et
// secondes. L'année n'a que deux chiffres, de 1996 à 2095.
namespace ravenemu::n64 {

class DriveClock {
public:
    explicit DriveClock(const WallClock& clock) noexcept : clock_(clock) {}

    // Minutes et secondes se lisent en premier : l'heure est figée à ce moment.
    [[nodiscard]] std::uint16_t read_minute_second() noexcept;
    [[nodiscard]] std::uint16_t read_day_hour() const noexcept;
    [[nodiscard]] std::uint16_t read_year_month() const noexcept;

    // Elles s'écrivent en dernier : l'horloge change alors d'un coup. Une date qui
    // n'existe pas est ignorée.
    void write_year_month(std::uint16_t value) noexcept { year_month_ = value; }
    void write_day_hour(std::uint16_t value) noexcept { day_hour_ = value; }
    void write_minute_second(std::uint16_t value) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(offset_, read_, year_month_, day_hour_);
        archive.require(offset_ > -2 * furthest_date && offset_ < 2 * furthest_date && read_ > -3 * furthest_date && read_ < 3 * furthest_date);
    }

private:
    const WallClock& clock_;
    Seconds offset_ = 0; // écart avec l'heure du joueur
    Seconds read_ = 0;   // l'heure figée
    std::uint16_t year_month_ = 0, day_hour_ = 0;
};

} // namespace ravenemu::n64
