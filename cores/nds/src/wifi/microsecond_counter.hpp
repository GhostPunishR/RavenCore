#pragma once

#include "machine/scheduler.hpp"

#include <cstdint>

// W_US_COUNT (GBATEK, « DS Wifi Timers ») : compteur de 64 bits en
// microsecondes, cadencé par l'oscillateur de 22 MHz de la carte Wi-Fi divisé
// par 22. Il avance quand W_US_COUNTCNT bit 0 vaut 1 et W_POWER_US bit 0 vaut
// 0. Compté à la demande depuis la date système : 33 513 982 cycles par
// seconde, sans erreur cumulée (le reste est gardé en millionièmes).
namespace ravenemu::nds::wifi {

class MicrosecondCounter {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(count_, remainder_, since_, running_);
        archive.require(remainder_ < system_clock_hz);
    }

    [[nodiscard]] std::uint64_t value(Cycles now) noexcept {
        update(now);
        return count_;
    }
    void set(std::uint64_t count, Cycles now) noexcept {
        update(now);
        count_ = count;
    }
    void run(bool running, Cycles now) noexcept {
        update(now);
        running_ = running;
    }
    // Date du dernier calcul : celle d'un accès de l'ARM7, jamais après son
    // horloge (Machine::check_times).
    [[nodiscard]] Cycles updated_at() const noexcept { return since_; }

private:
    void update(Cycles now) noexcept {
        if (now <= since_) return;
        if (running_) {
            constexpr Cycles per_second = 1'000'000;
            const auto elapsed = now - since_;
            const auto part = remainder_ + elapsed % system_clock_hz * per_second;
            count_ += elapsed / system_clock_hz * per_second + part / system_clock_hz;
            remainder_ = part % system_clock_hz;
        }
        since_ = now;
    }

    std::uint64_t count_{};
    Cycles remainder_{};  // cycles × 10⁶, modulo system_clock_hz
    Cycles since_{};
    bool running_{};
};

} // namespace ravenemu::nds::wifi
