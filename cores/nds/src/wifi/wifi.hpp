#pragma once

#include "interrupts/interrupt_controller.hpp"
#include "machine/scheduler.hpp"
#include "wifi/baseband.hpp"
#include "wifi/microsecond_counter.hpp"
#include "wifi/random_generator.hpp"
#include "wifi/rf_chip.hpp"
#include "wifi/wifi_ports.hpp"

#include <array>
#include <cstdint>

// Contrôleur Wi-Fi du DS d'origine, sur le bus de l'ARM7 (GBATEK, « DS Wifi ») :
// ses ports, sa RAM de 8 Kio, les puces BB et RF, la mise en veille, le
// compteur de microsecondes, W_RANDOM et l'IRQ 24. Les accès se font par
// demi-mots (Bus7 coupe un mot en deux, lit un octet dans son demi-mot et
// ignore l'écriture d'un octet).
// Aucune trame n'est émise ni reçue : les emplacements d'émission, les
// balises, le mode multijoueur et les statistiques gardent ce qu'on y écrit,
// sans autre effet. Les minuteries de balise (W_BEACON_COUNT, W_US_COMPARE,
// W_POST_BEACON) ne décomptent pas ; W_RAM_DISABLE et les attentes de
// WIFIWAITCNT sont sans effet. Assez pour l'initialisation des jeux, qui
// vérifient les puces avant d'afficher leur menu.
namespace ravenemu::nds {

class Wifi {
public:
    explicit Wifi(InterruptController& irq7) noexcept : irq_(irq7) { reset(); }

    // État instantané (ravenemu/state_archive.hpp) : écrit par la version 3 de
    // l'état de la machine seulement (machine_state.cpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(ports_, ram_, baseband_, rf_, random_, microseconds_, read_latch_, waitstates_, used_);
    }
    // État de mise sous tension, WIFIWAITCNT réglé comme le laisse le firmware.
    void reset() noexcept;

    // Demi-mot à `address`, de 0x04800000 à 0x0480FFFF, aligné sur 2.
    std::uint16_t read(std::uint32_t address, Cycles now);
    void write(std::uint32_t address, std::uint16_t value, Cycles now);

    // WIFIWAITCNT (0x04000206) : bits 0-5, mis à 30h par le firmware.
    [[nodiscard]] std::uint32_t waitstates() const noexcept { return waitstates_; }
    void write_waitstates(std::uint32_t value, std::uint32_t mask) noexcept {
        waitstates_ = static_cast<std::uint16_t>((waitstates_ & ~mask) | (value & mask & 0x3fU));
        used_ = true;
    }
    // Vrai dès que le jeu a accédé à la Wi-Fi ou à WIFIWAITCNT : l'état
    // instantané ne l'inclut qu'alors.
    [[nodiscard]] bool used() const noexcept { return used_; }
    // Date du dernier calcul du compteur de microsecondes (Machine::check_times).
    [[nodiscard]] Cycles counter_updated_at() const noexcept { return microseconds_.updated_at(); }

private:
    [[nodiscard]] std::uint16_t port(std::uint32_t offset) const noexcept { return ports_[offset / 2U]; }
    void set(std::uint32_t offset, std::uint32_t value) noexcept { ports_[offset / 2U] = static_cast<std::uint16_t>(value); }
    void store(std::uint32_t offset, std::uint16_t value) noexcept;
    [[nodiscard]] std::uint16_t pending() const noexcept { return port(0x010) & port(0x012); }
    void raise(std::uint16_t flags) noexcept;
    void update_interrupt(std::uint16_t before) noexcept;
    void count_down(std::uint32_t offset, unsigned flag) noexcept;

    std::uint16_t read_port(std::uint32_t offset, bool active, Cycles now);
    void write_port(std::uint32_t offset, std::uint16_t value, Cycles now);
    void write_mode(std::uint16_t value) noexcept;
    void wake() noexcept;
    void write_power_force(std::uint16_t value) noexcept;
    void write_power_ack(std::uint16_t value) noexcept;
    [[nodiscard]] bool counting() const noexcept { return (port(0x0e8) & 1U) != 0 && (port(0x036) & 1U) == 0; }
    void write_counter(std::uint32_t offset, std::uint16_t value, Cycles now) noexcept;
    void beacon_interrupt() noexcept;
    void write_receive_control(std::uint16_t value) noexcept;
    std::uint16_t read_receive_data() noexcept;
    void write_transmit_data(std::uint16_t value) noexcept;
    void write_command(std::uint16_t value) noexcept;
    void reset_transmit(std::uint16_t value) noexcept;
    void baseband_transfer(std::uint16_t value) noexcept;
    void rf_transfer() noexcept;

    InterruptController& irq_;
    std::array<std::uint16_t, wifi::port_count> ports_{};
    std::array<std::uint16_t, 0x1000> ram_{};  // 0x04804000 à 0x04805FFF
    wifi::Baseband baseband_;
    wifi::RfChip rf_;
    wifi::RandomGenerator random_;
    wifi::MicrosecondCounter microseconds_;
    std::uint16_t read_latch_{};  // dernier W_RXBUF_RD_DATA, pour ses miroirs passifs
    std::uint16_t waitstates_{};
    bool used_{};
};

} // namespace ravenemu::nds
