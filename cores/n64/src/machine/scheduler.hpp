#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

// Le temps de la console, compté en cycles du VR4300 (93,75 MHz), et les dates
// auxquelles le matériel a quelque chose à faire. Le processeur tourne sans
// rien vérifier d'autre jusqu'à la plus proche.
namespace ravenemu::n64 {

using Cycles = std::uint64_t;

inline constexpr Cycles cpu_frequency = 93'750'000;
// Le RCP (RSP, RDP, interfaces) tourne aux deux tiers de cette fréquence.
[[nodiscard]] constexpr Cycles rcp_cycles(Cycles count) noexcept { return count * 3 / 2; }

enum class Event : std::uint8_t {
    signal_processor, // prochaine tranche du programme du RSP
    display_processor, // suite d'une liste du RDP, ou fin de ses tracés
    timer,            // Count atteint Compare
    video_interrupt,  // la ligne demandée par VI_V_INTR
    video_field,      // fin de l'image visible, puis fin de la trame
    cartridge_dma,    // fin d'un DMA du PI
    cartridge_write,  // fin d'une écriture du processeur sur le bus du PI
    serial_dma,       // fin d'un DMA du SI
    audio_buffer,     // fin d'un tampon du AI
    disk_command,     // fin d'une commande du lecteur 64DD
    disk_sector,      // secteur suivant sous la tête du lecteur 64DD
    count
};

inline constexpr std::size_t event_count = static_cast<std::size_t>(Event::count);

class Scheduler {
public:
    static constexpr Cycles never = std::numeric_limits<Cycles>::max();
    // Quatre siècles de jeu : sous cette date, aucune somme de dates ne déborde.
    static constexpr Cycles latest = Cycles{1} << 60U;

    Cycles now = 0;

    [[nodiscard]] Cycles next() const noexcept { return next_; }
    [[nodiscard]] Cycles date(Event event) const noexcept { return due_[slot(event)]; }
    [[nodiscard]] bool pending(Event event) const noexcept { return due_[slot(event)] != never; }

    void at(Event event, Cycles date) noexcept {
        due_[slot(event)] = date;
        next_ = *std::min_element(due_.begin(), due_.end());
    }
    void after(Event event, Cycles delay) noexcept { at(event, now + delay); }
    void cancel(Event event) noexcept { at(event, never); }

    // Appelle `handler(événement)` pour chaque date atteinte, dans l'ordre des
    // dates. Un gestionnaire peut reprogrammer le sien ou celui d'un autre.
    template <class Handler>
    void dispatch(Handler handler) {
        while (next_ <= now) {
            const auto found = std::min_element(due_.begin(), due_.end());
            const auto event = static_cast<Event>(found - due_.begin());
            cancel(event);
            handler(event);
        }
    }

    // Entre deux trames, tout ce qui était échu a été traité.
    template <class Archive>
    void serialize(Archive& archive) {
        archive(now, due_);
        archive.require(now <= latest && *std::min_element(due_.begin(), due_.end()) >= now);
        next_ = *std::min_element(due_.begin(), due_.end());
    }

private:
    static constexpr std::size_t slot(Event event) noexcept { return static_cast<std::size_t>(event); }
    static constexpr std::array<Cycles, event_count> all_never() noexcept {
        std::array<Cycles, event_count> dates{};
        dates.fill(never);
        return dates;
    }

    std::array<Cycles, event_count> due_ = all_never();
    Cycles next_ = never;
};

} // namespace ravenemu::n64
