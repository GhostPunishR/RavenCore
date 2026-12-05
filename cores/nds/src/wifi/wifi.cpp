#include "wifi/wifi.hpp"

#include <utility>

// Effets des ports du contrôleur Wi-Fi (GBATEK, « DS Wifi ») ; les masques et
// les valeurs initiales sont dans wifi_ports.hpp.
namespace ravenemu::nds {

namespace {

constexpr std::uint32_t ram_begin = 0x4000;
constexpr std::uint32_t ram_end = 0x6000;
constexpr std::uint32_t unused_begin = 0x2000;  // 2000h à 3FFFh : FFFFh sur le DS d'origine
constexpr std::uint32_t buffer_mask = 0x1ffe;   // adresse d'octet dans la RAM, demi-mot aligné
constexpr std::uint16_t if_set_mask = 0xfbff;   // l'IRQ 10 n'existe pas

namespace flag {
constexpr unsigned transmit_count = 8;   // W_TXBUF_COUNT à zéro
constexpr unsigned receive_count = 9;    // W_RXBUF_COUNT à zéro
constexpr unsigned wakeup = 11;          // réveil (W_POWERSTATE)
constexpr unsigned beacon = 14;          // créneau de balise
} // namespace flag

} // namespace

void Wifi::reset() noexcept {
    for (std::size_t index = 0; index < wifi::port_count; ++index) ports_[index] = wifi::port_table[index].initial;
    ram_.fill(0);  // laissée sans valeur au démarrage : 0, pour des parties reproductibles
    baseband_ = {};
    rf_ = {};
    random_ = {};
    microseconds_ = {};
    read_latch_ = 0;
    waitstates_ = 0x30;
    used_ = false;
}

void Wifi::store(std::uint32_t offset, std::uint16_t value) noexcept {
    auto& port = ports_[offset / 2U];
    const auto mask = wifi::port_table[offset / 2U].mask;
    port = static_cast<std::uint16_t>((port & ~mask) | (value & mask));
}

// L'IRQ 24 de l'ARM7 n'est demandée que lorsque W_IF ET W_IE passe de 0 à une
// valeur non nulle (GBATEK, « Wifi Primary IRQ Flag »).
void Wifi::update_interrupt(std::uint16_t before) noexcept {
    if (before == 0 && pending() != 0) irq_.request(irq::wifi);
}
void Wifi::raise(std::uint16_t flags) noexcept {
    const auto before = pending();
    set(0x010, port(0x010) | (flags & if_set_mask));
    update_interrupt(before);
}
// W_RXBUF_COUNT et W_TXBUF_COUNT : décomptés à chaque donnée, ils demandent
// leur IRQ en atteignant 0, puis y restent.
void Wifi::count_down(std::uint32_t offset, unsigned flag) noexcept {
    const auto count = port(offset);
    if (count == 0) return;
    set(offset, count - 1U);
    if (count == 1) raise(static_cast<std::uint16_t>(1U << flag));
}

// Ports de 000h à FFFh, recopiés en 1000h, 6000h et 7000h ; W_RXBUF_RD_DATA
// n'y a que des miroirs passifs.
std::uint16_t Wifi::read(std::uint32_t address, Cycles now) {
    used_ = true;
    const auto offset = address & 0x7ffeU;
    if (offset >= ram_begin && offset < ram_end) return ram_[(offset - ram_begin) / 2U];
    if (offset >= unused_begin && offset < ram_begin) return 0xffff;
    return read_port(offset & 0xffeU, offset < 0x1000, now);
}

void Wifi::write(std::uint32_t address, std::uint16_t value, Cycles now) {
    used_ = true;
    const auto offset = address & 0x7ffeU;
    if (offset >= ram_begin && offset < ram_end) {
        ram_[(offset - ram_begin) / 2U] = value;
        return;
    }
    if (offset >= unused_begin && offset < ram_begin) return;
    write_port(offset & 0xffeU, value, now);
}

// Les ports en écriture seule se lisent comme le port dont ils sont le
// miroir (GBATEK, « Known (W) Mirrors »).
std::uint16_t Wifi::read_port(std::uint32_t offset, bool active, Cycles now) {
    switch (offset) {
    case 0x044: return random_.read(now);
    case 0x060: return active ? read_receive_data() : read_latch_;
    case 0x070: return read_latch_;
    case 0x078: return port(0x068);
    case 0x0ac:
    case 0x0ae:
    case 0x20c: return port(0x09c);
    case 0x0b4: return port(0x0b6);
    case 0x0f8:
    case 0x0fa:
    case 0x0fc:
    case 0x0fe: return static_cast<std::uint16_t>(microseconds_.value(now) >> ((offset - 0x0f8U) * 8U));
    case 0x12a: return static_cast<std::uint16_t>(0x1000U | (port(0x128) & 0xfffU));
    case 0x158: return port(0x15c);
    case 0x15a:
    case 0x228: return 0;
    case 0x178: return port(0x17c);
    case 0x21c: return port(0x010);
    case 0x298:
    case 0x2b0: return port(0x084);
    case 0x2a8: return port(0x238);
    case 0x2d0: return (port(0x03c) & 0x100U) != 0 ? port(0x2d0) : 0xffff;  // W_POWERACK, ouvert en attente
    default: return wifi::port_table[offset / 2U].present ? port(offset) : 0xffff;
    }
}

void Wifi::write_port(std::uint32_t offset, std::uint16_t value, Cycles now) {
    switch (offset) {
    case 0x004: return write_mode(value);
    case 0x010: return set(0x010, port(0x010) & ~value);
    case 0x012: {
        const auto before = pending();
        store(0x012, value);
        return update_interrupt(before);
    }
    case 0x21c: return raise(value);
    case 0x030: return write_receive_control(value);
    case 0x036:
    case 0x0e8:
        store(offset, value);
        microseconds_.run(counting(), now);
        return wake();
    case 0x03c:
        set(0x03c, (port(0x03c) & ~2U) | (value & 2U));
        return wake();
    case 0x040: return write_power_force(value);
    case 0x2d0: return write_power_ack(value);
    case 0x060: return count_down(0x05c, flag::receive_count);  // écriture égarée : décompte quand même
    case 0x070: return write_transmit_data(value);
    case 0x090: return write_command(value);
    case 0x0ac: return set(0x0b0, port(0x0b0) & ~(value & 0xfU));
    case 0x0ae: return set(0x0b0, port(0x0b0) | (value & 0xfU));
    case 0x0b4: return reset_transmit(value);
    case 0x0ea:
        store(0x0ea, value);
        if ((value & 2U) != 0) beacon_interrupt();
        return;
    case 0x0f8:
    case 0x0fa:
    case 0x0fc:
    case 0x0fe: return write_counter(offset, value, now);
    case 0x158: return baseband_transfer(value);
    case 0x17c:
        store(0x17c, value);
        return rf_transfer();
    default: return store(offset, value);
    }
}

// W_MODE_RST (GBATEK, « DS Wifi Control ») : bit 0 passé de 0 à 1 ou de 1 à
// 0, bits 13 et 14 (en écriture seule) remettent des ports à leur valeur
// initiale.
void Wifi::write_mode(std::uint16_t value) noexcept {
    const auto was_on = (port(0x004) & 1U) != 0;
    const auto on = (value & 1U) != 0;
    store(0x004, value);
    if (!was_on && on) {
        set(0x034, 0x0002);
        set(0x19c, 0x0046);
        set(0x214, 0x0009);
        set(0x27c, 0x0005);
    }
    if (was_on && !on) set(0x27c, 0x000a);
    if ((value & 0x2000U) != 0)
        for (const auto offset : wifi::reset13_ports) set(offset, wifi::port_table[offset / 2U].initial);
    if ((value & 0x4000U) != 0)
        for (const auto offset : wifi::reset14_ports) set(offset, wifi::port_table[offset / 2U].initial);
    wake();
}

// W_POWERSTATE bit 1 demande le réveil ; la demande attend que W_POWER_US
// bit 0 soit à 0 et W_MODE_RST bit 0 à 1 (GBATEK, « DS Wifi Power-Down
// Registers »). Le réveil efface le bit 9 et demande l'IRQ 11 ; la demande
// servie, le bit 1 retombe.
void Wifi::wake() noexcept {
    const auto state = port(0x03c);
    if ((state & 2U) == 0 || (port(0x036) & 1U) != 0 || (port(0x004) & 1U) == 0) return;
    set(0x03c, state & ~0x202U);
    if ((state & 0x200U) != 0) raise(1U << flag::wakeup);
}

// W_POWERFORCE bit 15 applique le bit 0 au bit 9 de W_POWERSTATE : la mise
// en veille est immédiate ; le réveil attend un 0 écrit dans W_POWERACK,
// signalé par W_POWERSTATE bit 8. En attente, W_POWERFORCE n'a plus d'effet.
void Wifi::write_power_force(std::uint16_t value) noexcept {
    store(0x040, value);
    const auto state = port(0x03c);
    if ((value & 0x8000U) == 0 || (state & 0x100U) != 0) return;
    const auto asleep = (state & 0x200U) != 0;
    if ((value & 1U) != 0 && !asleep) {
        set(0x034, 0x0002);
        set(0x03c, state | 0x200U);
        set(0x0b0, 0x0000);
        set(0x19c, 0x0046);
        set(0x214, 0x0009);
    } else if ((value & 1U) == 0 && asleep) {
        set(0x03c, state | 0x100U);
    }
}
void Wifi::write_power_ack(std::uint16_t value) noexcept {
    const auto state = port(0x03c);
    if ((state & 0x100U) == 0) return;  // port fermé
    set(0x2d0, value);
    if (value == 0) set(0x03c, (state & ~0x300U) | ((port(0x040) & 1U) << 9U));
}

void Wifi::write_counter(std::uint32_t offset, std::uint16_t value, Cycles now) noexcept {
    const auto shift = (offset - 0x0f8U) * 8U;
    const auto count = microseconds_.value(now) & ~(std::uint64_t{0xffff} << shift);
    microseconds_.set(count | (std::uint64_t{value} << shift), now);
}

// IRQ 14 forcée par W_US_COMPARECNT bit 1, avec ce qui l'accompagne (GBATEK,
// « DS Wifi Timers », « DS Wifi Transmit Control ») : W_BEACON_COUNT reprend
// W_BEACONINT, W_POST_BEACON FFFFh, W_TXREQ_READ perd ses bits 0, 2 et 3.
void Wifi::beacon_interrupt() noexcept {
    set(0x11c, port(0x08c));
    set(0x134, 0xffff);
    set(0x0b0, port(0x0b0) & ~0xdU);
    raise(1U << flag::beacon);
}

// W_RXCNT : bit 0 recopie W_RXBUF_WR_ADDR dans W_RXBUF_WRCSR ; bit 7
// recopie W_TXBUF_REPLY1 dans W_TXBUF_REPLY2 et met REPLY1 à 0.
void Wifi::write_receive_control(std::uint16_t value) noexcept {
    store(0x030, value);
    if ((value & 1U) != 0) set(0x054, port(0x056));
    if ((value & 0x80U) != 0) {
        set(0x098, port(0x094));
        set(0x094, 0);
    }
}

// W_RXBUF_RD_DATA (GBATEK, « DS Wifi Receive Buffer ») : le demi-mot à
// W_RXBUF_RD_ADDR, qui avance de 2, revient à BEGIN en atteignant END, puis
// saute de GAPDISP demi-mots en atteignant GAP.
std::uint16_t Wifi::read_receive_data() noexcept {
    const auto address = port(0x058) & buffer_mask;
    read_latch_ = ram_[address / 2U];
    const auto begin = port(0x050) & buffer_mask;
    const auto end = port(0x052) & buffer_mask;
    const auto gap = port(0x062);
    auto next = (address + 2U) & buffer_mask;
    if (next == end) next = begin;
    if (next == gap) {
        next = gap + port(0x064) * 2U;
        if (next >= end) next = next + begin - end;
    }
    set(0x058, next & buffer_mask);
    count_down(0x05c, flag::receive_count);
    return read_latch_;
}

// W_TXBUF_WR_DATA (GBATEK, « DS Wifi Transmit Buffers ») : écrit à
// W_TXBUF_WR_ADDR, qui avance de 2, puis de GAPDISP demi-mots en atteignant
// GAP.
void Wifi::write_transmit_data(std::uint16_t value) noexcept {
    const auto address = port(0x068) & buffer_mask;
    ram_[address / 2U] = value;
    auto next = (address + 2U) & buffer_mask;
    if (next == port(0x074)) next = (next + port(0x076) * 2U) & buffer_mask;
    set(0x068, next);
    count_down(0x06c, flag::transmit_count);
}

// W_TXBUF_CMD bit 15 ne se lève que tant que W_CMD_COUNT n'est pas nul.
void Wifi::write_command(std::uint16_t value) noexcept {
    if (port(0x118) == 0) value = static_cast<std::uint16_t>((value & 0x7fffU) | (value & port(0x090) & 0x8000U));
    store(0x090, value);
}

// W_TXBUF_RESET : chaque bit efface la demande (bit 15) d'un emplacement.
void Wifi::reset_transmit(std::uint16_t value) noexcept {
    constexpr std::array<std::pair<unsigned, std::uint32_t>, 6> slots{
        {{0, 0x0a0}, {1, 0x090}, {2, 0x0a4}, {3, 0x0a8}, {6, 0x098}, {7, 0x094}}};
    for (const auto& [bit, offset] : slots)
        if (((std::uint32_t{value} >> bit) & 1U) != 0) set(offset, port(offset) & 0x7fffU);
}

// W_BB_CNT (GBATEK, « DS Wifi Baseband Chip (BB) ») : bits 0-7 indice, bits
// 12-15 sens (5 : W_BB_WRITE vers la puce, 6 : la puce vers W_BB_READ). Les
// ports sont coupés par W_BB_POWER bit 15 ou W_POWER_US bit 0. Le transfert
// est immédiat : W_BB_BUSY reste à 0.
void Wifi::baseband_transfer(std::uint16_t value) noexcept {
    if ((port(0x168) & 0x8000U) != 0 || (port(0x036) & 1U) != 0) return;
    const auto index = value & 0xffU;
    switch (value >> 12U) {
    case 5: baseband_.write(index, static_cast<std::uint8_t>(port(0x15a))); break;
    case 6: set(0x15c, baseband_.read(index)); break;
    default: break;
    }
}

// W_RF_DATA2 lance le transfert, de type 2 (GBATEK, « DS Wifi RF Chip ») :
// bits 0-1 haut de la donnée de 18 bits, 2-6 indice, 7 lecture ; W_RF_DATA1
// en porte les 16 bits bas. Une lecture rend la donnée dans ces mêmes bits,
// ce que GBATEK ne précise pas. Immédiat : W_RF_BUSY reste à 0.
void Wifi::rf_transfer() noexcept {
    const auto control = port(0x17c);
    const auto index = (control >> 2U) & 0x1fU;
    if ((control & 0x80U) == 0) return rf_.write(index, ((control & 3U) << 16U) | port(0x17e));
    const auto data = rf_.read(index);
    set(0x17e, data & 0xffffU);
    set(0x17c, (control & ~3U) | (data >> 16U));
}

} // namespace ravenemu::nds
