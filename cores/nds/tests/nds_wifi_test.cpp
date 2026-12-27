#include "interrupts/interrupt_controller.hpp"
#include "machine/machine.hpp"
#include "ravenemu/core.hpp"
#include "ravenemu/state_archive.hpp"
#include "wifi/random_generator.hpp"
#include "wifi/wifi.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

// Contrôleur Wi-Fi du DS d'origine, d'après GBATEK (« DS Wifi ») : ports et
// masques, miroirs, RAM, IRQ 24, veille, puces BB et RF, tampons circulaires,
// compteur de microsecondes, W_RANDOM ; puis son accès par le bus de l'ARM7
// (POWCNT2, largeurs, WIFIWAITCNT) et sa place dans l'état instantané.
namespace {

using namespace ravenemu::nds;
namespace state = ravenemu::state;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

constexpr std::uint32_t registers = 0x0480'8000U;  // région WS1
constexpr std::uint32_t ram = 0x0480'4000U;        // région WS0

struct Rig {
    InterruptController irq{irq::arm7_bits};
    Wifi wifi{irq};
    Cycles now{};

    std::uint16_t get(std::uint32_t offset) { return wifi.read(registers + offset, now); }
    void put(std::uint32_t offset, std::uint16_t value) { wifi.write(registers + offset, value, now); }
    bool irq24() const { return (irq.flags() & (1U << irq::wifi)) != 0; }
    void acknowledge() { irq.write(0x214, 1U << irq::wifi, 0xffff'ffffU); }
    // Ports BB ouverts : W_BB_POWER et W_POWER_US à 0.
    void open_baseband() {
        put(0x168, 0);
        put(0x036, 0);
    }
};

void ports_test() {
    Rig rig;
    check(rig.get(0x000) == 0x1440, "W_ID : 1440h, DS d'origine");
    check(rig.get(0x03c) == 0x0200 && rig.get(0x036) == 0x0001 && rig.get(0x168) == 0x800d && rig.get(0x17e) == 0xc008 &&
              rig.get(0x0f0) == 0xfc00 && rig.get(0x0b0) == 0x0010,
          "valeurs à la mise sous tension");
    rig.put(0x000, 0x1234);
    check(rig.get(0x000) == 0x1440, "W_ID en lecture seule");
    rig.put(0x006, 0xffff);
    rig.put(0x0d0, 0xffff);
    check(rig.get(0x006) == 0x007f && rig.get(0x0d0) == 0x1fff, "bits inscriptibles selon le port");
    rig.put(0x002, 0x1234);
    check(rig.get(0x002) == 0xffff && rig.get(0x30a) == 0xffff, "port inutilisé : FFFFh");
    check(rig.wifi.read(0x0480'2000U, 0) == 0xffff && rig.wifi.read(0x0480'b000U, 0) == 0xffff, "région 2000h-3FFFh : FFFFh");
    for (const std::uint32_t mirror : {0x1000U, 0x6000U, 0x7000U}) {
        rig.wifi.write(registers + mirror + 0x018, static_cast<std::uint16_t>(mirror | 0x18), 0);
        check(rig.get(0x018) == (mirror | 0x18) && rig.wifi.read(0x0480'0000U + mirror + 0x018, 0) == (mirror | 0x18),
              "ports recopiés en 1000h, 6000h et 7000h, dans les deux régions");
    }
    rig.put(0x128, 0xabcd);
    check(rig.get(0x12a) == 0x1bcd, "12Ah : 1000h et les 12 bits bas de 128h");
    rig.put(0x15a, 0x00ff);
    check(rig.get(0x15a) == 0 && rig.get(0x158) == rig.get(0x15c), "ports en écriture seule : leurs miroirs");
    check(rig.get(0x2d0) == 0xffff, "W_POWERACK fermé hors attente");
}

void ram_test() {
    Rig rig;
    for (std::uint32_t offset = 0; offset < 0x2000; offset += 2)
        rig.wifi.write(ram + offset, static_cast<std::uint16_t>((offset & 2U) != 0 ? 0xa5a5 : 0x5a5a), 0);
    bool pattern = true;
    for (std::uint32_t offset = 0; offset < 0x2000; offset += 2)
        pattern = pattern && rig.wifi.read(ram + offset, 0) == ((offset & 2U) != 0 ? 0xa5a5 : 0x5a5a);
    check(pattern, "RAM de 8 Kio : 5A5Ah et A5A5h relus");
    rig.wifi.write(0x0480'c010U, 0x1234, 0);
    check(rig.wifi.read(ram + 0x10, 0) == 0x1234, "RAM vue aussi dans la région WS1");
}

void interrupt_test() {
    Rig rig;
    rig.put(0x21c, 0x0800);
    check(rig.get(0x010) == 0x0800 && rig.get(0x21c) == 0x0800 && !rig.irq24(), "W_IF_SET : drapeau levé, IRQ 24 masquée par W_IE");
    rig.put(0x012, 0x0800);
    check(rig.irq24(), "W_IE : W_IF ET W_IE devient non nul, IRQ 24");
    rig.acknowledge();
    rig.put(0x21c, 0x4000);
    rig.put(0x012, 0x4800);
    check(!rig.irq24(), "W_IF ET W_IE déjà non nul : pas de nouvelle IRQ 24");
    rig.put(0x010, 0x4800);
    check(rig.get(0x010) == 0, "W_IF : 1 efface");
    rig.put(0x21c, 0x4000);
    check(rig.irq24(), "de nouveau de 0 à non nul : IRQ 24");
    rig.put(0x21c, 0x0400);
    check((rig.get(0x010) & 0x0400) == 0, "l'IRQ 10 n'existe pas");
}

void power_test() {
    Rig rig;
    rig.put(0x03c, 0x0002);
    check(rig.get(0x03c) == 0x0202, "réveil demandé : en attente de W_POWER_US et W_MODE_RST");
    rig.put(0x012, 0x0800);
    rig.put(0x036, 0x0000);
    check(rig.get(0x03c) == 0x0202, "W_MODE_RST bit 0 encore à 0 : toujours en veille");
    rig.put(0x004, 0x0001);
    check(rig.get(0x03c) == 0x0000 && (rig.get(0x010) & 0x0800) != 0 && rig.irq24(), "réveil : bit 9 effacé, IRQ 11 puis IRQ 24");
    check(rig.get(0x034) == 2 && rig.get(0x19c) == 0x46 && rig.get(0x214) == 9 && rig.get(0x27c) == 5, "W_MODE_RST bit 0 de 0 à 1");
    rig.put(0x040, 0x0001);
    check(rig.get(0x03c) == 0x0000, "W_POWERFORCE sans bit 15 : sans effet");
    rig.put(0x040, 0x8001);
    check(rig.get(0x03c) == 0x0200 && rig.get(0x0b0) == 0 && rig.get(0x040) == 0x8001, "W_POWERFORCE 8001h : veille immédiate");
    rig.put(0x040, 0x8000);
    check(rig.get(0x03c) == 0x0300 && rig.get(0x2d0) == 0, "W_POWERFORCE 8000h : réveil en attente, W_POWERACK ouvert");
    rig.put(0x040, 0x8001);
    check(rig.get(0x03c) == 0x0300, "en attente, W_POWERFORCE est sans effet");
    rig.put(0x040, 0x8000);
    rig.put(0x2d0, 0x0000);
    check(rig.get(0x03c) == 0x0000 && rig.get(0x2d0) == 0xffff, "0 écrit dans W_POWERACK : bit 9 appliqué, port refermé");
    rig.put(0x004, 0x0000);
    check(rig.get(0x27c) == 0x000a, "W_MODE_RST bit 0 de 1 à 0");
}

void reset_test() {
    Rig rig;
    for (const std::uint32_t offset : {0x02cU, 0x050U, 0x0d0U, 0x056U, 0x278U, 0x012U}) rig.put(offset, 0x0123);
    rig.put(0x004, 0x2000);
    check(rig.get(0x056) == 0 && rig.get(0x278) == 0x000f && rig.get(0x02c) == 0x0123, "W_MODE_RST bit 13 : ses ports seulement");
    check(rig.get(0x034) == 0 && rig.get(0x19c) == 0x0004 && rig.get(0x27c) == 0x000a, "W_MODE_RST bit 0 resté à 0 : sans effet");
    rig.put(0x004, 0x4000);
    check(rig.get(0x02c) == 0x0707 && rig.get(0x050) == 0x4000 && rig.get(0x0d0) == 0x0401 && rig.get(0x012) == 0x0123 &&
              (rig.get(0x004) & 0x6000) == 0,
          "W_MODE_RST bit 14 : ses ports seulement, bits 13 et 14 en écriture seule");
}

void baseband_test() {
    Rig rig;
    rig.put(0x15a, 0x009e);
    rig.put(0x158, 0x5001);
    rig.put(0x158, 0x6001);
    check(rig.get(0x15c) == 0x00b5, "ports BB coupés à la mise sous tension");
    rig.put(0x036, 0);
    rig.put(0x158, 0x5001);
    rig.put(0x158, 0x6001);
    check(rig.get(0x15c) == 0x00b5, "W_BB_POWER bit 15 coupe les ports BB");
    rig.open_baseband();
    rig.put(0x158, 0x5001);
    rig.put(0x158, 0x6001);
    check(rig.get(0x15c) == 0x009e && rig.get(0x15e) == 0, "BB[01h] écrit puis relu, sans attente");
    rig.put(0x158, 0x6000);
    check(rig.get(0x15c) == 0x6d, "BB[00h] : identifiant 6Dh");
    rig.put(0x158, 0x505d);
    rig.put(0x158, 0x605d);
    check(rig.get(0x15c) == 0x01, "BB[5Dh] en lecture seule : 01h");
    rig.put(0x158, 0x500d);
    rig.put(0x158, 0x600d);
    check(rig.get(0x15c) == 0x00, "BB[0Dh] toujours nul");
    rig.put(0x036, 1);
    rig.put(0x158, 0x6000);
    check(rig.get(0x15c) == 0x00, "W_POWER_US bit 0 coupe aussi les ports BB");
}

void rf_test() {
    Rig rig;
    const auto rf = [&](unsigned index, bool read, std::uint32_t data) {
        rig.put(0x17e, static_cast<std::uint16_t>(data));
        rig.put(0x17c, static_cast<std::uint16_t>((read ? 0x80U : 0U) | (index << 2U) | (data >> 16U)));
        return (std::uint32_t{rig.get(0x17c) & 3U} << 16U) | rig.get(0x17e);
    };
    check(rf(0x05, true, 0) == 0x01780 && rf(0x03, true, 0) == 0x1ff78, "RF9008 : valeurs de mise sous tension");
    rf(0x06, false, 0x2e8ba);
    check(rf(0x06, true, 0) == 0x2e8ba && rig.get(0x180) == 0, "registre de 18 bits écrit puis relu, sans attente");
    rf(0x1f, false, 0);
    check(rf(0x06, true, 0) == 0, "RF[1Fh] écrit : la puce revient à la mise sous tension");
}

void receive_test() {
    Rig rig;
    for (std::uint32_t offset = 0; offset < 0x20; offset += 2) rig.wifi.write(ram + offset, static_cast<std::uint16_t>(0x100 + offset), 0);
    rig.put(0x050, 0x4000);
    rig.put(0x052, 0x4010);
    rig.put(0x058, 0x000c);
    rig.put(0x05c, 3);
    rig.put(0x012, 0x0200);
    check(rig.get(0x060) == 0x10c && rig.get(0x1060) == 0x10c && rig.get(0x6060) == 0x10c && rig.get(0x058) == 0x000e,
          "W_RXBUF_RD_DATA, puis ses miroirs passifs");
    check(rig.get(0x060) == 0x10e && rig.get(0x058) == 0x0000 && rig.get(0x070) == 0x10e, "fin du tampon : retour à BEGIN");
    check(!rig.irq24() && rig.get(0x060) == 0x100 && rig.get(0x05c) == 0 && rig.irq24() && (rig.get(0x010) & 0x0200) != 0,
          "W_RXBUF_COUNT à 0 : IRQ 9");
    check(rig.get(0x060) == 0x102 && rig.get(0x05c) == 0, "W_RXBUF_COUNT reste à 0");
    rig.put(0x062, 0x0006);
    rig.put(0x064, 0x0002);
    check(rig.get(0x060) == 0x104 && rig.get(0x058) == 0x000a, "GAP atteint : saut de GAPDISP demi-mots");
    rig.put(0x058, 0x0004);
    rig.put(0x064, 0x0007);
    static_cast<void>(rig.get(0x060));
    check(rig.get(0x058) == 0x0004, "saut au-delà de END : repris depuis BEGIN");
    rig.put(0x056, 0x0123);
    rig.put(0x094, 0x8456);
    rig.put(0x030, 0x8081);
    check(rig.get(0x054) == 0x0123 && rig.get(0x098) == 0x8456 && rig.get(0x094) == 0 && rig.get(0x030) == 0x8000,
          "W_RXCNT : bits 0 et 7 en écriture seule");
}

void transmit_test() {
    Rig rig;
    rig.put(0x068, 0x0010);
    rig.put(0x074, 0x0014);
    rig.put(0x076, 0x0004);
    rig.put(0x06c, 3);
    rig.put(0x012, 0x0100);
    for (const std::uint16_t value : std::array<std::uint16_t, 3>{0xaaaa, 0xbbbb, 0xcccc}) rig.put(0x070, value);
    check(rig.wifi.read(ram + 0x10, 0) == 0xaaaa && rig.wifi.read(ram + 0x12, 0) == 0xbbbb && rig.wifi.read(ram + 0x1c, 0) == 0xcccc &&
              rig.get(0x068) == 0x001e && rig.get(0x078) == 0x001e,
          "W_TXBUF_WR_DATA : saut de GAPDISP demi-mots en atteignant GAP");
    check(rig.get(0x06c) == 0 && rig.irq24() && (rig.get(0x010) & 0x0100) != 0, "W_TXBUF_COUNT à 0 : IRQ 8");
    rig.put(0x0ae, 0x000f);
    rig.put(0x0ac, 0x0005);
    check(rig.get(0x0b0) == 0x001a && rig.get(0x0ac) == rig.get(0x09c), "W_TXREQ_SET puis W_TXREQ_RESET");
    for (const std::uint32_t offset : {0x0a0U, 0x0a4U, 0x0a8U}) rig.put(offset, 0x8123);
    rig.put(0x0b4, 0x0005);
    check(rig.get(0x0a0) == 0x0123 && rig.get(0x0a4) == 0x0123 && rig.get(0x0a8) == 0x8123, "W_TXBUF_RESET : demandes effacées");
    rig.put(0x090, 0x8001);
    check(rig.get(0x090) == 0x0001, "W_TXBUF_CMD bit 15 refusé tant que W_CMD_COUNT est nul");
    rig.put(0x118, 5);
    rig.put(0x090, 0x8001);
    check(rig.get(0x090) == 0x8001, "W_TXBUF_CMD bit 15 avec W_CMD_COUNT non nul");
    rig.put(0x08c, 0x00ce);
    rig.put(0x0ea, 0x0002);
    check((rig.get(0x010) & 0x4000) != 0 && rig.get(0x11c) == 0x00ce && rig.get(0x134) == 0xffff && rig.get(0x0b0) == 0x0012 &&
              rig.get(0x0ea) == 0,
          "W_US_COMPARECNT bit 1 : IRQ 14 et ses rechargements");
}

void counter_test() {
    Rig rig;
    rig.put(0x0e8, 1);
    rig.now = system_clock_hz;
    check(rig.get(0x0f8) == 0, "W_POWER_US bit 0 à 1 : compteur arrêté");
    rig.put(0x036, 0);
    rig.now = 3 * system_clock_hz;
    const auto count = [&] {
        std::uint64_t value = 0;
        for (unsigned part = 0; part < 4; ++part) value |= std::uint64_t{rig.get(0x0f8 + 2 * part)} << (16U * part);
        return value;
    };
    check(count() == 2'000'000, "deux secondes : 2 000 000 µs, sans dérive");
    rig.now += 33;
    check(count() == 2'000'000, "33 cycles : moins d'une microseconde");
    rig.now += 1;
    check(count() == 2'000'001, "34 cycles : une microseconde");
    rig.put(0x0fc, 0x0001);
    check(count() == (std::uint64_t{1} << 32U) + 2'000'001, "W_US_COUNT2 écrit");
    rig.put(0x0f8, 0x0100);
    check(count() == (std::uint64_t{1} << 32U) + 0x1e'0100, "W_US_COUNT0 remplacé, pas combiné");
    rig.put(0x0e8, 0);
    rig.now += system_clock_hz;
    check(count() == (std::uint64_t{1} << 32U) + 0x1e'0100, "W_US_COUNTCNT à 0 : compteur arrêté");
}

void random_test() {
    Rig rig;
    rig.now = 1000;
    static_cast<void>(rig.get(0x044));
    rig.now = 1001;
    const auto older = rig.get(0x044);
    rig.now = 5000;
    const auto newer = rig.get(0x044);
    check(newer == wifi::random_step(older) && older < 0x800 && newer < 0x800,
          "W_RANDOM : la valeur verrouillée à la lecture précédente, un pas plus loin");
    // La période se mesure depuis une valeur lue sur le port : celle de la
    // suite du contrôleur, et non d'une autre suite de la même règle.
    auto x = older;
    unsigned period = 0;
    do {
        x = wifi::random_step(x);
        ++period;
    } while (x != older);
    check(period == 0x5fd, "W_RANDOM : 5FDh valeurs avant de recommencer");
    const auto advance = [](std::uint16_t value, unsigned steps) {
        for (unsigned step = 0; step < steps; ++step) value = wifi::random_step(value);
        return value;
    };
    // `older` est la valeur du cycle 1000 ; la lecture à 5000 a verrouillé
    // celle du cycle 5000, plus de deux périodes plus loin.
    rig.now = 6000;
    const auto mirrored = rig.get(0x1044);
    const auto direct = rig.get(0x044);
    check(mirrored == advance(older, 4000) && direct == advance(older, 5000) && direct != mirrored,
          "W_RANDOM 4000 cycles plus loin ; le miroir 1044h verrouille comme 044h");
}

// Le bus de l'ARM7 : POWCNT2 bit 1, largeurs, WIFIWAITCNT, IRQ 24 dans IF.
void bus_test() {
    const std::initializer_list<std::uint32_t> idle{0xeafffffeU};  // b .
    Machine machine{build_test_rom("####", idle, idle)};
    auto& bus = machine.bus7;
    check(bus.read16(registers) == 0 && bus.read32(0x0400'0204U) >> 16U == 0, "POWCNT2 bit 1 à 0 : ports coupés, lus à 0");
    bus.write16(registers + 0x012, 0x0800);
    bus.write16(0x0400'0206U, 0x0001);
    bus.write32(0x0400'0304U, 3);
    check(bus.read16(registers + 0x012) == 0 && bus.read32(0x0400'0204U) >> 16U == 0x30,
          "écritures ignorées tant que coupés, WIFIWAITCNT compris (30h)");
    bus.write16(0x0400'0206U, 0xffff);
    check(bus.read16(0x0400'0206U) == 0x3f, "WIFIWAITCNT : bits 0 à 5");
    check(bus.read32(registers) == 0xffff'1440U && bus.read8(registers + 1) == 0x14, "mot : deux demi-mots ; octet : dans son demi-mot");
    bus.write32(ram, 0x1234'5678U);
    bus.write8(ram, 0xff);
    check(bus.read16(ram) == 0x5678 && bus.read16(ram + 2) == 0x1234, "mot écrit en deux demi-mots ; STRB ignoré");
    machine.hw.irq7.write(0x210, 1U << irq::wifi, 0xffff'ffffU);
    bus.write16(registers + 0x012, 0x0800);
    bus.write16(registers + 0x21c, 0x0800);
    check((machine.hw.irq7.flags() & (1U << irq::wifi)) != 0, "IRQ 24 dans IF de l'ARM7");
}

// Une machine qui tourne à vide, puis se sert de la Wi-Fi : compteur lancé,
// RAM et W_IE écrits.
struct WifiMachine {
    std::vector<std::uint8_t> rom = build_test_rom("####", {0xeafffffeU}, {0xeafffffeU});  // b .
    Machine machine{rom};

    void use_wifi() {
        machine.bus7.write32(0x0400'0304U, 3);
        machine.bus7.write16(registers + 0x0e8, 1);
        machine.bus7.write16(registers + 0x036, 0);
        machine.bus7.write32(ram + 0x100, 0xcafe'f00dU);
        machine.bus7.write16(registers + 0x012, 0x1234);
        machine.run_frame();
    }
};

std::uint16_t state_version(const std::vector<std::uint8_t>& bytes) {
    return static_cast<std::uint16_t>((bytes[4] << 8U) | bytes[5]);
}

// Version 3 de l'état, écrite dès que la Wi-Fi a servi : les deux
// dispositions, la même suite après relecture ; une version 1 se relit avec
// la Wi-Fi à la mise sous tension.
void state_test() {
    WifiMachine rig;
    auto& machine = rig.machine;
    machine.run_frame();
    const auto untouched = machine.save_state();
    check(state_version(untouched) == 1, "Wi-Fi jamais servie : état de version 1");
    machine.bus7.write32(0x0400'0304U, 3);
    check(machine.bus7.read32(0x0400'0204U) >> 16U == 0x30 && state_version(machine.save_state()) == 1,
          "WIFIWAITCNT lu, Wi-Fi alimentée : toujours la version 1");
    rig.use_wifi();
    const auto state = machine.save_state();
    check(state_version(state) == 3 && state.size() > untouched.size(), "Wi-Fi servie : état de version 3");
    bool layouts = true;
    for (const unsigned index_bytes : {4U, 8U}) {
        Machine copy{rig.rom};
        copy.load_state(machine.save_state(index_bytes));
        layouts = layouts && copy.bus7.read32(ram + 0x100) == 0xcafe'f00dU && copy.bus7.read16(registers + 0x012) == 0x1234;
    }
    check(layouts, "version 3 relue dans les deux dispositions");
    Machine copy{rig.rom};
    copy.load_state(state);
    for (unsigned frame = 0; frame < 3; ++frame) {
        copy.run_frame();
        machine.run_frame();
    }
    check(copy.save_state() == machine.save_state() && copy.bus7.read16(registers + 0x0f8) == machine.bus7.read16(registers + 0x0f8),
          "relu : même suite, même compteur de microsecondes");
    machine.load_state(untouched);
    machine.bus7.write32(0x0400'0304U, 3);
    check(machine.bus7.read16(registers + 0x012) == 0 && machine.bus7.read32(ram + 0x100) == 0, "version 1 : Wi-Fi à la mise sous tension");
}

// Veille (HALTCNT = C0h) : version 3 avec la Wi-Fi, version 2 sans.
void sleep_state_test() {
    WifiMachine rig;
    rig.use_wifi();
    rig.machine.hw.power_down(0xc0U);
    const auto sleeping = rig.machine.save_state();
    Machine woken{rig.rom};
    woken.load_state(sleeping);
    check(state_version(sleeping) == 3 && woken.asleep() && woken.save_state() == sleeping &&
              woken.bus7.read32(ram + 0x100) == 0xcafe'f00dU,
          "version 3 prise en veille : relue en veille, Wi-Fi comprise");
    WifiMachine dozing;
    dozing.machine.run_frame();
    dozing.machine.hw.power_down(0xc0U);
    const auto asleep_only = dozing.machine.save_state();
    woken.load_state(asleep_only);
    woken.bus7.write32(0x0400'0304U, 3);
    check(state_version(asleep_only) == 2 && woken.asleep() && woken.bus7.read16(registers + 0x012) == 0 &&
              woken.bus7.read32(ram + 0x100) == 0,
          "version 2 : relue en veille, Wi-Fi à la mise sous tension");
}

// États de version 3 faux : tronqué, version inconnue, compteur de
// microsecondes daté après l'horloge de l'ARM7.
void corrupt_state_test() {
    WifiMachine rig;
    rig.use_wifi();
    const auto state = rig.machine.save_state();
    const auto saved_at = rig.machine.hw.arm7_time();
    const auto& rom = rig.rom;
    auto truncated = state;
    truncated.pop_back();
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(truncated); }, "version 3 tronquée acceptée");
    auto future = state;
    future[5] = 5;
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(future); }, "version 5 acceptée");
    // La date du compteur de microsecondes, gros-boutiste, précède running_,
    // read_latch_, waitstates_ et used_ : les octets 14 à 7 avant la fin.
    const auto dated = [&](Cycles time) {
        auto bytes = state;
        for (unsigned index = 0; index < 8; ++index)
            bytes[bytes.size() - 14 + index] = static_cast<std::uint8_t>(time >> (56U - 8U * index));
        return bytes;
    };
    Cycles stored = 0;
    for (unsigned index = 0; index < 8; ++index) stored = (stored << 8U) | state[state.size() - 14 + index];
    check(stored != 0 && stored <= saved_at && dated(stored) == state, "date du compteur de microsecondes à sa place");
    Machine on_time{rom};
    on_time.load_state(dated(saved_at));
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(dated(saved_at + 1)); },
                                             "compteur de microsecondes daté après l'ARM7 accepté");
}

// Un état de la Wi-Fi faux, quel qu'il soit, ne fait lire ni écrire hors de
// ses tableaux : chaque mot remplacé par une valeur piège, puis tous les
// ports lus et écrits.
void mutation_test() {
    Rig rig;
    rig.put(0x0e8, 1);
    rig.put(0x036, 0);
    ravenemu::detail::BinaryWriter out;
    state::Writer writer{out};
    writer(rig.wifi);
    const auto valid = std::move(out).take();
    constexpr std::array<std::uint32_t, 4> traps{0xffff'ffffU, 0x8000'0000U, 0x0000'ffffU, 0x7fff'0000U};
    unsigned rejected = 0;
    unsigned accepted = 0;
    constexpr std::size_t ram_begin = 2 * wifi::port_count;  // la RAM, de simples données, n'est pas balayée
    constexpr std::size_t ram_end = ram_begin + 0x2000;
    for (std::size_t offset = 0; offset + 4 <= valid.size(); offset = offset + 2 == ram_begin ? ram_end : offset + 2) {
        auto bytes = valid;
        const auto trap = traps[(offset / 2) % traps.size()];
        for (unsigned index = 0; index < 4; ++index) bytes[offset + index] = static_cast<std::uint8_t>(trap >> (24U - 8U * index));
        Rig mutant;
        ravenemu::detail::BinaryReader in{bytes};
        state::Reader reader{in};
        try {
            reader(mutant.wifi);
        } catch (const ravenemu::SaveStateError&) {
            ++rejected;
            continue;
        }
        ++accepted;
        mutant.now = 1'000'000;
        for (std::uint32_t port = 0; port < 0x1000; port += 2) static_cast<void>(mutant.get(port));
        for (std::uint32_t port = 0; port < 0x1000; port += 2) mutant.put(port, 0xffff);
        for (std::uint32_t port = 0; port < 0x1000; port += 2) static_cast<void>(mutant.get(port));
    }
    check(accepted > 0 && rejected > 0, "états faux : refusés, ou lus puis sans accès hors limites");
}

} // namespace

int main() {
    ports_test();
    ram_test();
    interrupt_test();
    power_test();
    reset_test();
    baseband_test();
    rf_test();
    receive_test();
    transmit_test();
    counter_test();
    random_test();
    bus_test();
    state_test();
    sleep_state_test();
    corrupt_state_test();
    mutation_test();
    return 0;
}
