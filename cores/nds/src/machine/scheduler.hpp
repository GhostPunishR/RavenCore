#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

// Horloge et événements du DS. Le temps se compte en cycles de l'horloge
// système, 33,513982 MHz (GBATEK, « DS Memory Timings ») : celle de l'ARM7 et
// du bus. L'ARM9 tourne au double et compte ses propres cycles.
namespace ravenemu::nds {

using Cycles = std::uint64_t;

inline constexpr Cycles system_clock_hz = 33'513'982;

enum class Event : unsigned {
    lcd,      // début de ligne, puis H-Blank de l'ARM9 et de l'ARM7
    timers9,  // prochain débordement d'un timer de l'ARM9
    timers7,  // prochain débordement d'un timer de l'ARM7
    card,     // bus de la cartouche : mot prêt ou transfert fini
    spi,      // SPI de l'ARM7 : fin d'un transfert (IRQ)
    rtc,      // horloge : la broche /INT peut changer
    geometry, // moteur de géométrie : fin d'une commande
    count,
};

// Une date par événement, au plus une en attente pour chacun ; une table
// courte suffit, parcourue en entier.
class Scheduler {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(times_);
        if constexpr (Archive::loading) refresh();
    }
    static constexpr Cycles never = std::numeric_limits<Cycles>::max();

    void schedule(Event event, Cycles at) noexcept {
        const auto previous = std::exchange(times_[index(event)], at);
        if (at <= next_) next_ = at;
        else if (previous == next_) stale_ = true;  // c'était peut-être la plus proche
    }
    void cancel(Event event) noexcept { schedule(event, never); }
    [[nodiscard]] Cycles time_of(Event event) const noexcept { return times_[index(event)]; }
    [[nodiscard]] Cycles next() noexcept {
        if (stale_) refresh();
        return next_;
    }

    // Retire et rend l'événement échu le plus ancien, s'il y en a un.
    [[nodiscard]] std::optional<Event> take_due(Cycles now) noexcept {
        if (next() > now) return std::nullopt;
        const auto event = static_cast<Event>(std::min_element(times_.begin(), times_.end()) - times_.begin());
        cancel(event);
        return event;
    }

private:
    static constexpr std::size_t index(Event event) noexcept { return static_cast<std::size_t>(event); }
    void refresh() noexcept {
        next_ = *std::min_element(times_.begin(), times_.end());
        stale_ = false;
    }
    std::array<Cycles, static_cast<std::size_t>(Event::count)> times_ = [] {
        std::array<Cycles, static_cast<std::size_t>(Event::count)> times{};
        times.fill(never);
        return times;
    }();
    // Hors état : la plus proche des dates, lue à chaque tranche, et cherchée
    // seulement alors quand la précédente a été repoussée.
    Cycles next_{never};
    bool stale_{};
};

} // namespace ravenemu::nds
