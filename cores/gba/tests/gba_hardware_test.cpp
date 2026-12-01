#include "machine/machine.hpp"
#include "serial/remote_serial_link.hpp"

#include "check.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

/**
 * Fidélité matérielle du cœur GBA, d'après GBATEK : appels du BIOS, HALTCNT,
 * port série sans câble, capture vidéo par DMA3, redémarrage d'un DMA, temps
 * de rendu des objets, bus ouvert et durées des multiplications.
 */
namespace ravenemu::gba::testing {

using ravenemu::testing::check;

constexpr std::uint32_t code_address = 0x0300'0100U;

class Fixture {
public:
    Fixture() : machine_(make_rom(), std::nullopt, std::nullopt, [] { return std::int64_t{0}; }) {}

    Machine& machine() noexcept { return machine_; }
    Bus& bus() noexcept { return machine_.bus; }

    void arm(std::initializer_list<std::uint32_t> code) {
        auto at = code_address;
        for (const auto word : code) { store32(at, word); at += 4; }
        machine_.cpu.reset(static_cast<std::int32_t>(code_address));
    }
    void run_code() {
        for (int step = 0; step < 1000; ++step) {
            const auto pc = machine_.cpu.state.regs[15];
            machine_.cpu.step();
            if (machine_.cpu.state.regs[15] == pc) return;
        }
        throw std::runtime_error("programme de test sans boucle finale");
    }
    [[nodiscard]] std::uint32_t reg(int index) const {
        return static_cast<std::uint32_t>(machine_.cpu.state.regs[static_cast<std::size_t>(index)]);
    }
    void store32(std::uint32_t address, std::uint32_t value) {
        for (unsigned index = 0; index < 4; ++index)
            machine_.bus.iwram[(address + index) & 0x7fffU] = static_cast<std::uint8_t>(value >> (8U * index));
    }
    [[nodiscard]] int io16(int offset) const {
        return machine_.bus.io[static_cast<std::size_t>(offset)] | machine_.bus.io[static_cast<std::size_t>(offset + 1)] << 8;
    }

private:
    // ROM minimale : boucle `b .` en 0x08000000.
    static RomImage make_rom() {
        std::vector<std::uint8_t> rom(0x200);
        rom[0] = 0xfe; rom[1] = 0xff; rom[2] = 0xff; rom[3] = 0xea;
        rom[0xb2] = 0x96;
        return std::make_shared<const std::vector<std::uint8_t>>(std::move(rom));
    }
    Machine machine_;
};

void bios_checksum_and_midi_key() {
    Fixture fixture;
    fixture.store32(0x0300'0004U, 0x0100'0000U);  // WaveData.frequency
    fixture.arm({
        0xef0d'0000U,  // swi GetBiosChecksum
        0xe1a0'4000U,  // mov r4, r0
        0xe3a0'0403U,  // mov r0, #0x03000000
        0xe3a0'10a8U,  // mov r1, #168
        0xe3a0'2000U,  // mov r2, #0
        0xef1f'0000U,  // swi MidiKey2Freq
        0xeaff'fffeU,  // b .
    });
    fixture.run_code();
    check(fixture.reg(4) == 0xbaae'187fU, "GetBiosChecksum : somme du BIOS GBA attendue");
    check(fixture.reg(0) == 0x0080'0000U, "MidiKey2Freq : une octave sous 180 divise par deux");
}

// MidiKey2Freq hors de la plage des touches : le résultat sature au lieu de
// convertir une valeur infinie ou NaN en entier (comportement indéfini).
void midi_key_out_of_range() {
    Fixture fixture;
    const auto call = [&fixture](std::uint32_t frequency, std::int32_t key) {
        fixture.store32(0x0300'0004U, frequency);
        fixture.arm({0xef1f'0000U, 0xeaff'fffeU});  // swi MidiKey2Freq ; b .
        auto& regs = fixture.machine().cpu.state.regs;
        regs[0] = 0x0300'0000;
        regs[1] = key;
        regs[2] = 0;
        fixture.run_code();
        return fixture.reg(0);
    };
    check(call(0x0100'0000U, 0x7fff'ffff) == 0xffff'ffffU, "MidiKey2Freq : fréquence infinie non saturée");
    check(call(0x0100'0000U, 300) == 0xffff'ffffU, "MidiKey2Freq : fréquence au-delà de 32 bits non saturée");
    check(call(0, 0x7fff'ffff) == 0, "MidiKey2Freq : fréquence nulle sur une touche extrême");
    check(call(0x0100'0000U, -0x7fff'ffff) == 0, "MidiKey2Freq : touche très basse");
    check(call(0x0100'0000U, 168) == 0x0080'0000U, "MidiKey2Freq : une octave sous 180");
}

// CpuFastSet copie par blocs de huit mots : le compte est arrondi au multiple
// de 8 supérieur (GBATEK), en copie comme en remplissage.
void cpu_fast_set_copies_whole_blocks() {
    Fixture fixture;
    for (std::uint32_t index = 0; index < 32; ++index) fixture.store32(0x0300'0400U + 4 * index, 0x1111'0000U + index);
    const auto call = [&fixture](std::uint32_t control) {
        for (std::uint32_t index = 0; index < 32; ++index) fixture.store32(0x0300'0600U + 4 * index, 0);
        fixture.arm({0xef0c'0000U, 0xeaff'fffeU});  // swi CpuFastSet ; b .
        auto& regs = fixture.machine().cpu.state.regs;
        regs[0] = 0x0300'0400;
        regs[1] = 0x0300'0600;
        regs[2] = static_cast<std::int32_t>(control);
        fixture.run_code();
    };
    const auto word = [&fixture](std::uint32_t index) {
        return static_cast<std::uint32_t>(fixture.bus().read32(i32(0x0300'0600U + 4 * index)));
    };
    call(1);
    bool copied = true;
    for (std::uint32_t index = 0; index < 8; ++index) copied &= word(index) == 0x1111'0000U + index;
    check(copied && word(8) == 0, "CpuFastSet : un compte de 1 copie un bloc de huit mots");
    call(9);
    copied = true;
    for (std::uint32_t index = 0; index < 16; ++index) copied &= word(index) == 0x1111'0000U + index;
    check(copied && word(16) == 0, "CpuFastSet : un compte de 9 copie deux blocs");
    call((1U << 24U) | 3U);  // remplissage
    bool filled = true;
    for (std::uint32_t index = 0; index < 8; ++index) filled &= word(index) == 0x1111'0000U;
    check(filled && word(8) == 0, "CpuFastSet : un remplissage de 3 mots remplit un bloc");
    call(0);
    check(word(0) == 0, "CpuFastSet : un compte nul copie quelque chose");
}

// EEPROM et ROM de plus de 16 Mio : seuls les 256 derniers octets de
// 0x0D000000-0x0DFFFFFF vont à l'EEPROM, le reste lit la ROM (GBATEK). Jusqu'à
// 16 Mio, toute la région est à l'EEPROM.
void eeprom_window_follows_rom_size() {
    const auto machine = [](std::size_t size) {
        auto rom = std::make_shared<std::vector<std::uint8_t>>(size);
        (*rom)[0xb2] = 0x96;
        if (size > 0x0100'0000U) { (*rom)[0x0100'0000U] = 0x34; (*rom)[0x0100'0001U] = 0x12; }
        return std::make_unique<Machine>(std::move(rom), GbaSaveType::eeprom_8k, std::nullopt,
                                         [] { return std::int64_t{0}; });
    };
    auto large = machine(0x0200'0000U);
    check(large->bus.read16(i32(0x0d00'0000U)) == 0x1234, "EEPROM et ROM de 32 Mio : ROM masquée par l'EEPROM");
    check(large->bus.read16(i32(0x0dff'fefeU)) == 0, "EEPROM et ROM de 32 Mio : fenêtre EEPROM plus large que 256 octets");
    check(large->bus.read16(i32(0x0dff'ff00U)) == 1 && large->bus.read16(i32(0x0dff'fffeU)) == 1,
          "EEPROM et ROM de 32 Mio : EEPROM absente de ses 256 derniers octets");
    auto small = machine(0x0100'0000U);
    check(small->bus.read16(i32(0x0d00'0000U)) == 1 && small->bus.read16(i32(0x0d80'0000U)) == 1,
          "EEPROM et ROM de 16 Mio : toute la région 0x0D doit être l'EEPROM");
}

void sound_bias_keeps_resolution() {
    Fixture fixture;
    fixture.bus().write16(i32(0x0400'0088U), 0xc000);
    fixture.arm({0xe3a0'0001U, 0xef19'0000U, 0xeaff'fffeU});  // mov r0, #1 ; swi SoundBias
    fixture.run_code();
    check(fixture.io16(0x88) == 0xc200, "SoundBias : niveau 0x200 attendu, résolution conservée");
    fixture.arm({0xe3a0'0000U, 0xef19'0000U, 0xeaff'fffeU});
    fixture.run_code();
    check(fixture.io16(0x88) == 0xc000, "SoundBias : niveau 0 attendu");
}

// SoftReset efface 0x03007E00..0x03007FFF et repart en EWRAM si [0x03007FFA] != 0.
void soft_reset_follows_return_flag() {
    Fixture fixture;
    fixture.machine().bus.iwram[0x7ffa] = 1;
    fixture.machine().bus.iwram[0x7e00] = 0x55;
    fixture.arm({0xef00'0000U});  // swi SoftReset
    fixture.machine().cpu.step();
    check(fixture.reg(15) == 0x0200'0000U, "SoftReset : retour en EWRAM attendu");
    check(fixture.machine().bus.iwram[0x7e00] == 0 && fixture.machine().bus.iwram[0x7ffa] == 0,
          "SoftReset : zone réservée de l'IWRAM non effacée");
}

// Écrire HALTCNT arrête le CPU jusqu'à une interruption activée et demandée.
void haltcnt_write_halts() {
    Fixture fixture;
    auto& machine = fixture.machine();
    machine.bus.write16(i32(0x0400'0004U), 0x0008);  // DISPSTAT : IRQ VBlank
    machine.bus.write16(i32(0x0400'0200U), 0x0001);  // IE : VBlank
    machine.bus.write8(i32(0x0400'0301U), 0);
    check(machine.cpu.state.halted, "HALTCNT n'a pas arrêté le CPU");
    machine.run_frame();
    check(!machine.cpu.state.halted, "le CPU arrêté ne s'est pas réveillé au VBlank");
}

// Port série sans câble : l'horloge interne termine le transfert, l'externe attend.
void serial_without_cable() {
    Fixture internal;
    internal.bus().write16(i32(0x0400'0128U), 0x4081);  // départ, horloge interne, IRQ
    internal.machine().run_frame();
    check((internal.io16(0x128) & 0x80) == 0, "transfert série à horloge interne jamais terminé");
    check(internal.machine().bus.io[0x12a] == 0xff, "sans câble, les bits reçus valent 1");
    check((internal.machine().interrupts.flags & 0x80) != 0, "IRQ série absente");

    Fixture external;
    external.bus().write16(i32(0x0400'0128U), 0x4080);  // horloge externe
    external.machine().run_frame();
    check((external.io16(0x128) & 0x80) != 0, "horloge externe sans partenaire : le transfert doit attendre");

    Fixture multi;
    multi.bus().write16(i32(0x0400'012aU), 0x1234);       // SIOMLT_SEND
    multi.bus().write16(i32(0x0400'0128U), 0x6083);       // multijoueur, 115200 bauds, départ, IRQ
    multi.machine().run_frame();
    check((multi.io16(0x128) & 0x80) == 0, "transfert multijoueur jamais terminé");
    check(multi.bus().read16(i32(0x0400'0120U)) == 0x1234 && multi.bus().read16(i32(0x0400'0122U)) == 0xffff,
          "SIOMULTI : enfants absents à 0xFFFF");
    // RegisterRamReset (bit 5) remet le port série à zéro, données reçues comprises.
    multi.machine().cpu.state.regs[0] = 0x20;
    multi.machine().bios.handle_swi(0x01);
    multi.bus().write16(i32(0x0400'0128U), 0x2003);
    check(multi.bus().read16(i32(0x0400'0120U)) == 0, "RegisterRamReset : SIOMULTI0 gardé");
}

// Câble distant : un transfert du partenaire qui attend encore son cycle quand
// la machine s'en va (oubliée sans y toucher, ou détachée) reçoit sa réponse,
// lignes au repos, au lieu de laisser le partenaire l'attendre sans fin.
void remote_deferred_transfer_answered() {
    for (const bool machine_gone : {true, false}) {
        std::unique_ptr<RemoteLink> partner;
        std::unique_ptr<RemoteLink> console;
        partner = std::make_unique<RemoteLink>(RemoteLink::Family::game_boy_advance,
                                               [&](std::span<const std::uint8_t> bytes) { static_cast<void>(console->receive(bytes)); });
        console = std::make_unique<RemoteLink>(RemoteLink::Family::game_boy_advance,
                                               [&](std::span<const std::uint8_t> bytes) { static_cast<void>(partner->receive(bytes)); });
        Fixture fixture;
        fixture.bus().write16(i32(0x0400'0128U), 0x0080);  // mode normal 8 bits, horloge externe, départ
        RemoteSerialLink link(*console, 1);
        link.attach(fixture.machine().serial);
        partner->set_connected(true);
        console->set_connected(true);
        link.service();
        partner->send(RemoteLink::Transfer{1, RemoteLink::Mode::normal8, 0x11, 512, 0});
        link.service();
        partner->send(RemoteLink::Transfer{2, RemoteLink::Mode::normal8, 0x22, 512, 100'000});
        link.service();  // le transfert 2 attend que cette console atteigne son cycle
        check(link.deferred(), "câble distant : transfert du partenaire en attente");
        const auto reply_to = [&](std::uint32_t id) {
            std::optional<std::uint32_t> data;
            while (auto message = partner->take())
                if (const auto* reply = std::get_if<RemoteLink::Reply>(&*message); reply != nullptr && reply->id == id) data = reply->data;
            return data;
        };
        check(!reply_to(2), "transfert en attente : pas encore de réponse");
        // Oubliée, la machine n'est pas touchée : lignes relâchées. Détachée,
        // elle quitte le transfert et répond par son niveau de repos.
        const auto expected = machine_gone ? Serial::released(Serial::Mode::normal8)
                                           : fixture.machine().serial.idle_level(Serial::Mode::normal8);
        if (machine_gone) link.forget();
        else link.detach();
        check(reply_to(2) == expected && !link.deferred(), "machine partie : le partenaire reçoit sa réponse, lignes au repos");
    }
}

// Capture vidéo : DMA3 en déclenchement spécial copie une unité par ligne,
// de VCOUNT 2 à 161, puis s'arrête à la ligne 162.
void dma3_video_capture() {
    Fixture fixture;
    auto& bus = fixture.bus();
    for (std::uint32_t index = 0; index < 0x200; ++index) {
        bus.write32(i32(0x0200'0000U + index * 4), i32(index + 1));
    }
    bus.write32(i32(0x0400'00d4U), i32(0x0200'0000U));
    bus.write32(i32(0x0400'00d8U), i32(0x0201'0000U));
    bus.write16(i32(0x0400'00dcU), 1);
    bus.write16(i32(0x0400'00deU), 0xb600);  // actif, spécial, 32 bits, répétition
    fixture.machine().run_frame();
    check(u32(bus.read32(i32(0x0201'0000U))) == 1, "capture : première ligne absente");
    check(u32(bus.read32(i32(0x0201'0000U + 159 * 4))) == 160, "capture : 160 lignes attendues");
    check(bus.read32(i32(0x0201'0000U + 160 * 4)) == 0, "capture : transfert au-delà de la ligne 161");
    check((fixture.io16(0xde) & 0x8000) == 0, "capture : DMA3 non arrêté à la ligne 162");
}

// Décompressions du BIOS (SWI 0x10 à 0x18), sur des flux construits d'après
// les formats de GBATEK. Les jeux n'en exercent qu'une partie (LZ77 et RLE) :
// ce test couvre aussi BitUnPack, Huffman et les filtres différentiels.
std::vector<int> decompress(int swi, std::initializer_list<int> stream, int output_bytes, std::int32_t parameters = 0) {
    Fixture fixture;
    auto& bus = fixture.bus();
    const auto source = i32(0x0200'0000U);
    const auto destination = i32(0x0201'0000U);
    auto at = source;
    for (const auto byte : stream) {
        bus.write8(at, byte);
        at = add32(at, 1);
    }
    auto& registers = fixture.machine().cpu.state.regs;
    registers[0] = source;
    registers[1] = destination;
    registers[2] = parameters;
    fixture.machine().bios.handle_swi(swi);
    std::vector<int> output;
    for (int index = 0; index < output_bytes; ++index) output.push_back(bus.read8(add32(destination, index)));
    return output;
}

void bios_decompression() {
    // LZ77 : en-tête 0x10, 9 octets ; trois littéraux puis une copie de 6
    // octets à distance 3 (longueur - 3 = 3, distance - 1 = 2).
    const std::vector<int> abcabcabc{'A', 'B', 'C', 'A', 'B', 'C', 'A', 'B', 'C'};
    check(decompress(0x11, {0x10, 9, 0, 0, 0x10, 'A', 'B', 'C', 0x30, 0x02}, 9) == abcabcabc, "LZ77 (WRAM)");
    check(decompress(0x12, {0x10, 9, 0, 0, 0x10, 'A', 'B', 'C', 0x30, 0x02}, 9) == abcabcabc, "LZ77 (VRAM)");
    // RLE : 5 × 'A' (0x80 | 5 - 3), puis 2 octets bruts (2 - 1).
    const std::vector<int> rle{'A', 'A', 'A', 'A', 'A', 'X', 'Y'};
    check(decompress(0x14, {0x30, 7, 0, 0, 0x82, 'A', 0x01, 'X', 'Y'}, 7) == rle, "RLE (WRAM)");
    check(decompress(0x15, {0x30, 7, 0, 0, 0x82, 'A', 0x01, 'X', 'Y'}, 7) == rle, "RLE (VRAM)");
    // Filtres différentiels : chaque valeur ajoute un écart à la précédente.
    check(decompress(0x16, {0x81, 4, 0, 0, 1, 1, 1, 1}, 4) == std::vector<int>{1, 2, 3, 4}, "Diff8 (WRAM)");
    check(decompress(0x17, {0x81, 4, 0, 0, 1, 1, 1, 1}, 4) == std::vector<int>{1, 2, 3, 4}, "Diff8 (VRAM)");
    check(decompress(0x18, {0x82, 4, 0, 0, 0x00, 0x01, 0x01, 0x00}, 4) == std::vector<int>{0x00, 0x01, 0x01, 0x01},
          "Diff16");
    // Huffman 8 bits : racine en S+5 (0xC0, deux feuilles), feuilles 'A' et
    // 'B' en S+6 et S+7, flux en S+8 lu bit 31 en premier : 0, 1, 1, 0.
    check(decompress(0x13, {0x28, 4, 0, 0, 0x01, 0xc0, 'A', 'B', 0, 0, 0, 0x60}, 4) ==
              std::vector<int>{'A', 'B', 'B', 'A'},
          "Huffman");
    // BitUnPack : l'octet 0x93 donne, de 2 bits en 2 bits, 3, 0, 1, 2 ; le
    // décalage 1 s'applique sauf aux zéros (bit 31 du décalage à 0), puis
    // chaque valeur occupe 4 bits du mot écrit : 0x00003204.
    const auto parameters = i32(0x0200'0100U);
    Fixture fixture;
    auto& bus = fixture.bus();
    bus.write8(i32(0x0200'0000U), 0x93);
    bus.write16(parameters, 1);
    bus.write8(add32(parameters, 2), 2);
    bus.write8(add32(parameters, 3), 4);
    bus.write32(add32(parameters, 4), 1);
    auto& registers = fixture.machine().cpu.state.regs;
    registers[0] = i32(0x0200'0000U);
    registers[1] = i32(0x0201'0000U);
    registers[2] = parameters;
    fixture.machine().bios.handle_swi(0x10);
    check(u32(bus.read32(i32(0x0201'0000U))) == 0x0000'3204U, "BitUnPack");
}

// Un arbre Huffman en chaîne : 255 nœuds par symbole, 1 Mio à produire, le
// tout lu dans la ROM la plus lente (WS0 à 8 attentes). La console y
// passerait une minute et demie et le compteur d'attente du bus (int)
// déborderait : le BIOS s'arrête au plafond, sans rien écrire.
void endless_huffman_stops_at_its_cycle_cap() {
    std::vector<std::uint8_t> rom(0x1000);
    rom[0] = 0xfe; rom[1] = 0xff; rom[2] = 0xff; rom[3] = 0xea;
    rom[0xb2] = 0x96;
    constexpr std::size_t stream = 0x400, tree = stream + 4;
    rom[stream] = 0x28;      // Huffman, symboles de 8 bits
    rom[stream + 3] = 0x10;  // 0x100000 octets
    rom[tree] = 0xff;        // arbre de 512 octets
    // Chaque nœud mène à la paire suivante ; les deux derniers ont deux feuilles.
    rom[tree + 508] = 0xc0;
    rom[tree + 509] = 0xc0;
    Machine machine(std::make_shared<const std::vector<std::uint8_t>>(std::move(rom)), std::nullopt, std::nullopt,
                    [] { return std::int64_t{0}; });
    machine.bus.write16(i32(0x0400'0204U), 0x000c);  // WAITCNT : WS0 premier accès à 8 attentes
    auto& registers = machine.cpu.state.regs;
    registers[0] = i32(0x0800'0000U + stream);
    registers[1] = i32(0x0200'0000U);
    machine.bus.write32(i32(0x0200'0000U), 0x1234'5678);
    machine.bus.diagnostics.drain();
    const auto before = machine.bus.wait_cycles;
    machine.bios.handle_swi(0x13);
    const auto spent = static_cast<std::int64_t>(machine.bus.wait_cycles) - before;
    check(spent > BiosDecompression::max_huffman_cycles &&
              spent < BiosDecompression::max_huffman_cycles + 1000,
          "Huffman sans fin : temps du BIOS non borné");
    const auto messages = machine.bus.diagnostics.drain();
    check(machine.bus.diagnostics.count(DiagnosticEvent::decompression_error) > 0 && !messages.empty(),
          "Huffman sans fin : arrêt non signalé");
    check(u32(machine.bus.read32(i32(0x0200'0000U))) == 0x1234'5678U, "Huffman interrompu : sortie écrite");
}

// ObjAffineSet : r3, l'écart entre deux valeurs, vient du jeu. Ses multiples
// sont calculés modulo 2^32, sans débordement signé.
void obj_affine_set_takes_any_stride() {
    Fixture fixture;
    auto& bus = fixture.bus();
    const auto source = i32(0x0200'0000U);
    bus.write16(source, 0x0100);           // échelle X 1.0
    bus.write16(add32(source, 2), 0x0100); // échelle Y 1.0
    bus.write16(add32(source, 4), 0);      // angle 0
    auto& registers = fixture.machine().cpu.state.regs;
    registers[0] = source;
    registers[1] = i32(0x0300'0000U);
    registers[2] = 1;
    registers[3] = 0x4000'0000;  // 2 × r3 et 4 × r3 sortent d'un int
    fixture.machine().bios.handle_swi(0x0f);
    check(bus.read16(i32(0x0300'0000U)) == 0x0100, "ObjAffineSet : PA");
    registers[0] = source;
    registers[1] = i32(0x0300'0100U);
    bus.write16(i32(0x0300'0100U), 0x7777);
    registers[3] = i32(0x8000'0000U);  // 2 × r3 = 2^32 : PC (0 pour un angle nul) tombe sur PA
    fixture.machine().bios.handle_swi(0x0f);
    check(bus.read16(i32(0x0300'0100U)) == 0, "ObjAffineSet : écart négatif extrême mal calculé modulo 2^32");
}

// Un DMA ne redémarre que quand le bit 15 de son contrôle passe de 0 à 1.
// GTA Advance arrête son DMA de son en réécrivant 0xB600 en 0x8400 (bit 15
// gardé, déclenchement immédiat), puis efface le bit 15 : si la réécriture
// relançait le canal, 0x4000 mots partiraient de FIFO A à travers les E/S.
void rewriting_an_enabled_dma_keeps_it_stopped() {
    Fixture fixture;
    auto& bus = fixture.bus();
    for (std::uint32_t index = 0; index < 0x100; ++index) {
        bus.write32(i32(0x0200'0000U + index * 4), i32(0x4a10'4a10U));
    }
    bus.write16(i32(0x0400'0200U), 0x0005);         // IE : V-Blank et V-Count
    bus.write32(i32(0x0400'00bcU), i32(0x0200'0000U));
    bus.write32(i32(0x0400'00c0U), i32(0x0400'00a0U));  // FIFO A
    bus.write16(i32(0x0400'00c4U), 0);
    bus.write16(i32(0x0400'00c6U), 0xb600);         // actif, FIFO, 32 bits, répétition
    bus.write16(i32(0x0400'00c6U), 0x8400);         // bit 15 gardé, immédiat
    fixture.machine().run_frame(4096);
    check(fixture.io16(0x200) == 0x0005, "DMA relancé sans passage de 0 à 1 : E/S écrasées");
    check(fixture.io16(0xc6) == 0x8400, "réglages du DMA actif non conservés");
    bus.write16(i32(0x0400'00c6U), 0x0400);
    check(fixture.io16(0xc6) == 0x0400, "DMA non arrêté");

    // Un DMA immédiat efface son bit 15 en fin de transfert : la réécriture
    // suivante est un nouveau passage de 0 à 1, qui relance la copie.
    bus.write32(i32(0x0200'1000U), 0x1111);
    bus.write32(i32(0x0400'00d4U), i32(0x0200'1000U));
    bus.write32(i32(0x0400'00d8U), i32(0x0200'2000U));
    bus.write16(i32(0x0400'00dcU), 1);
    bus.write16(i32(0x0400'00deU), 0x8400);
    fixture.machine().run_frame(256);
    check(u32(bus.read32(i32(0x0200'2000U))) == 0x1111, "DMA immédiat non lancé");
    check((fixture.io16(0xde) & 0x8000) == 0, "DMA immédiat resté actif");
    bus.write32(i32(0x0200'1000U), 0x2222);
    bus.write16(i32(0x0400'00deU), 0x8400);
    fixture.machine().run_frame(256);
    check(u32(bus.read32(i32(0x0200'2000U))) == 0x2222, "DMA immédiat non relancé après sa fin");
}

// Temps de rendu des objets : 1210 cycles par ligne (954 si H-Blank libre).
// Des objets 64×64 hors écran consomment ce temps ; l'objet visible suivant
// n'est tracé que sur les colonnes qu'il reste.
int visible_sprite_columns(int hidden_sprites, bool hblank_free) {
    Fixture fixture;
    auto& bus = fixture.bus();
    const auto oam16 = [&](int offset, int value) {
        bus.oam[static_cast<std::size_t>(offset)] = static_cast<std::uint8_t>(value);
        bus.oam[static_cast<std::size_t>(offset + 1)] = static_cast<std::uint8_t>(value >> 8);
    };
    for (int sprite = 0; sprite < 128; ++sprite) oam16(sprite * 8, 0x0200);  // désactivés
    for (int sprite = 0; sprite <= hidden_sprites; ++sprite) {
        const auto x = sprite < hidden_sprites ? 300 : 0;  // 300 : hors écran, mais sur la ligne
        oam16(sprite * 8, 0x0000); oam16(sprite * 8 + 2, 0xc000 | x); oam16(sprite * 8 + 4, 0);
    }
    std::fill(bus.vram.begin() + 0x10000, bus.vram.begin() + 0x10000 + 64 * 32, std::uint8_t{0x11});
    bus.palette[0x202] = 0x1f;  // couleur 1 des objets : rouge
    bus.io[0] = static_cast<std::uint8_t>(hblank_free ? 0x60 : 0x40); bus.io[1] = 0x10;  // OBJ, 1D
    fixture.machine().ppu.tick(1000);  // trace la ligne 0
    const auto backdrop = fixture.machine().ppu.frame[200];
    int columns = 0;
    while (columns < 64 && fixture.machine().ppu.frame[static_cast<std::size_t>(columns)] != backdrop) ++columns;
    return columns;
}

void object_rendering_budget() {
    check(visible_sprite_columns(0, false) == 64, "objet seul : 64 colonnes attendues");
    check(visible_sprite_columns(18, false) == 1210 - 18 * 64, "1210 cycles : 58 colonnes restantes attendues");
    check(visible_sprite_columns(19, false) == 0, "temps épuisé : objet suivant tracé");
    check(visible_sprite_columns(14, true) == 954 - 14 * 64, "H-Blank libre : budget de 954 cycles attendu");
}

// Une zone non câblée rend le dernier mot préchargé par le pipeline.
void open_bus_returns_prefetch() {
    Fixture fixture;
    fixture.arm({
        0xe3a0'1201U,  // mov r1, #0x10000000
        0xe591'0000U,  // ldr r0, [r1]           (en 0x104, précharge 0x10C)
        0xe1a0'0000U,  // nop
        0xeaff'fffeU,  // b .                    (en 0x10C)
    });
    fixture.run_code();
    check(fixture.reg(0) == 0xeaff'fffeU, "bus ouvert : dernier mot préchargé attendu");
}

// Durées (GBATEK) : MUL 1S+mI, UMULL/SMULL 1S+(m+1)I, décalage par registre +1I.
void multiply_and_shift_timings() {
    Fixture fixture;
    fixture.arm({
        0xe3a0'20ffU,  // mov r2, #0xff
        0xe000'0291U,  // mul r0, r1, r2         (m = 1)
        0xe3a0'2412U,  // mov r2, #0x12000000
        0xe000'0291U,  // mul r0, r1, r2         (m = 4)
        0xe3e0'2000U,  // mvn r2, #0             (0xFFFFFFFF)
        0xe000'0291U,  // mul r0, r1, r2         (m = 1 en signé)
        0xe081'0293U,  // umull r0, r1, r3, r2   (m = 4 en non signé)
        0xe0c1'0293U,  // smull r0, r1, r3, r2   (m = 1)
        0xe081'0312U,  // add r0, r1, r2, lsl r3
        0xe081'0182U,  // add r0, r1, r2, lsl #3
    });
    auto& cpu = fixture.machine().cpu;
    std::vector<int> costs;
    for (int step = 0; step < 10; ++step) costs.push_back(cpu.step());
    check(costs[1] == 2 && costs[3] == 5 && costs[5] == 2, "MUL : 1S + mI selon l'opérande");
    check(costs[6] == 6 && costs[7] == 3, "UMULL/SMULL : 1S + (m + 1)I");
    check(costs[8] == 2 && costs[9] == 1, "décalage par registre : 1I de plus");
}

// Un état restauré doit reprendre au cycle près : le CPU ne s'arrête jamais
// ici, si bien qu'une seule attente de trop décale toute la suite. L'accès
// séquentiel en cours n'était pas sauvegardé (bogue antérieur au format 12).
void save_state_resumes_cycle_exact() {
    std::vector<std::uint8_t> rom(0x200);
    rom[0xb2] = 0x96;
    const auto put = [&](std::size_t at, std::uint32_t word) {
        for (unsigned index = 0; index < 4; ++index) rom[at + index] = static_cast<std::uint8_t>(word >> (8U * index));
    };
    put(0, 0xea00'002eU);  // b 0xc0
    for (std::size_t index = 0; index < 16; ++index) put(0xc0 + index * 4, 0xe283'3001U);  // add r3, r3, #1
    put(0x100, 0xeaff'ffeeU);  // b 0xc0
    auto core = make_gba_core(std::nullopt);
    core->set_clock_epoch(0);
    core->load_rom(rom, {});
    std::vector<std::int32_t> frame(240 * 160);
    const auto run = [&](int frames) { for (int index = 0; index < frames; ++index) core->run_frame(frame, false); };
    run(7);
    const auto saved = core->save_state();
    run(10);
    const auto continued = core->save_state();
    core->load_state(saved);
    run(10);
    check(core->save_state() == continued, "état restauré : reprise décalée de quelques cycles");
}

// Appel `swi number` exécuté par le CPU, avec r0 et r1 donnés ; r2 porte une
// marque que le BIOS doit laisser.
struct BiosRegisters {
    std::uint32_t r0, r1, r2, r3;
};
BiosRegisters call_bios(int number, std::uint32_t r0, std::uint32_t r1) {
    Fixture fixture;
    fixture.arm({0xef00'0000U | static_cast<std::uint32_t>(number) << 16U, 0xeaff'fffeU});  // swi number ; b .
    auto& registers = fixture.machine().cpu.state.regs;
    registers[0] = i32(r0);
    registers[1] = i32(r1);
    registers[2] = i32(0x1234'5678U);
    registers[3] = 0;
    fixture.run_code();
    return {fixture.reg(0), fixture.reg(1), fixture.reg(2), fixture.reg(3)};
}

// Angle exact, en unités du BIOS (un tour vaut 0x10000).
double exact_angle(double radians) { return radians * 32768.0 / std::numbers::pi; }

// ArcTan (SWI 0x09) évalue le polynôme du BIOS par la méthode de Horner sur
// a = −t² / 2^14, laissé en r1 ; le polynôme reste en r3.
// - t = 0 : a = 0, le polynôme se réduit à son dernier coefficient, 0xA2F9.
// - t = ±1 (±0x4000) : a = −0x4000 = −1, si bien que chaque pas change le
//   signe de la somme : 0xA9, 0x390 − 0xA9 = 0x2E7, 0x91C − 0x2E7 = 0x635,
//   0x981, 0xD29, 0x1358, 0x22F9, puis 0xA2F9 − 0x22F9 = 0x8000. L'angle
//   vaut (±0x4000 × 0x8000) >> 16 = ±0x2000, soit ±π/4 exactement.
void bios_arc_tan_follows_its_polynomial() {
    const auto zero = call_bios(0x09, 0, 0);
    check(zero.r0 == 0 && zero.r1 == 0 && zero.r3 == 0xa2f9, "ArcTan(0) : polynôme réduit à 0xA2F9 attendu");
    const auto one = call_bios(0x09, 0x4000, 0);
    check(one.r0 == 0x2000 && one.r1 == 0xffff'c000U && one.r3 == 0x8000, "ArcTan(1) : π/4 et a = -1 attendus");
    check(one.r2 == 0x1234'5678U, "ArcTan : r2 modifié");
    const auto minus_one = call_bios(0x09, 0xffff'c000U, 0);
    check(minus_one.r0 == 0xffff'e000U && minus_one.r1 == 0xffff'c000U && minus_one.r3 == 0x8000,
          "ArcTan(-1) : -π/4 attendu");

    // Sur [−1, 1], l'approximation du BIOS reste à moins de 1,4 unité de
    // l'arc tangente exacte.
    Fixture fixture;
    auto& registers = fixture.machine().cpu.state.regs;
    for (int tangent = -0x4000; tangent <= 0x4000; tangent += 3) {
        registers[0] = tangent;
        fixture.machine().bios.handle_swi(0x09);
        const auto expected = exact_angle(std::atan(tangent / 16384.0));
        check(std::abs(registers[0] - expected) < 1.4, "ArcTan : trop loin de l'arc tangente sur [-1, 1]");
    }
}

// ArcTan2 (SWI 0x0A) : angle de (x, y) sur un tour. Sur un axe, l'angle est
// direct et r1 garde y ; ailleurs, ArcTan reçoit la tangente du plus petit
// côté sur le plus grand, et son a reste en r1. r3 vaut toujours 0x170.
void bios_arc_tan2_places_the_angle_in_its_quadrant() {
    struct Case {
        std::uint32_t x, y, angle, r1;
    };
    // Diagonales : tangente ±1, donc ArcTan rend ±0x2000 et a = −0x4000.
    for (const auto& [x, y, angle, r1] : {
             Case{0x4000, 0, 0, 0},
             Case{0xffff'c000U, 0, 0x8000, 0},
             Case{0, 0x4000, 0x4000, 0x4000},
             Case{0, 0xffff'c000U, 0xc000, 0xffff'c000U},
             Case{0x4000, 0x4000, 0x2000, 0xffff'c000U},
             Case{0xffff'c000U, 0x4000, 0x6000, 0xffff'c000U},
             Case{0xffff'c000U, 0xffff'c000U, 0xa000, 0xffff'c000U},
             Case{0x4000, 0xffff'c000U, 0xe000, 0xffff'c000U},
         }) {
        const auto result = call_bios(0x0a, x, y);
        check(result.r0 == angle && result.r1 == r1 && result.r3 == 0x170 && result.r2 == 0x1234'5678U,
              "ArcTan2 : angle d'un axe ou d'une diagonale faux");
    }

    // Partout ailleurs, l'angle reste à moins de 3 unités de l'angle exact.
    Fixture fixture;
    auto& registers = fixture.machine().cpu.state.regs;
    auto state = 0x2545'f491U;
    const auto next = [&state] {
        state ^= state << 13U;
        state ^= state >> 17U;
        state ^= state << 5U;
        return static_cast<int>(state % 0x1'fffeU) - 0xffff;  // de -0xFFFF à 0xFFFE
    };
    for (int index = 0; index < 20000; ++index) {
        const auto x = next();
        const auto y = next();
        if (x == 0 && y == 0) continue;
        registers[0] = x;
        registers[1] = y;
        fixture.machine().bios.handle_swi(0x0a);
        check(registers[0] >= 0 && registers[0] <= 0xffff, "ArcTan2 : angle hors de 0..0xFFFF");
        auto error = std::fmod(registers[0] - exact_angle(std::atan2(y, x)) + 0x18000, 0x10000) - 0x8000;
        check(std::abs(error) < 3.0, "ArcTan2 : trop loin de l'angle exact");
    }
}

// Div (SWI 0x06) : quotient tronqué vers zéro, reste, valeur absolue du
// quotient (GBATEK : -1234 / 10 rend -123, -4 et 123). DivArm (0x07) prend
// ses opérandes dans l'ordre inverse. 0/0, 1/0 et -1/0 rendent le signe du
// numérateur, le numérateur et 1 ; -0x80000000 / -1 déborde sur lui-même.
void bios_divide_by_zero_and_overflow() {
    struct Case {
        int swi;
        std::uint32_t r0, r1, quotient, remainder, magnitude;
    };
    for (const auto& [swi, r0, r1, quotient, remainder, magnitude] : {
             Case{0x06, u32(-1234), 10, u32(-123), u32(-4), 123},
             Case{0x07, 10, u32(-1234), u32(-123), u32(-4), 123},
             Case{0x06, 1, 0, 1, 1, 1},
             Case{0x06, 0xffff'ffffU, 0, 0xffff'ffffU, 0xffff'ffffU, 1},
             Case{0x06, 0, 0, 1, 0, 1},
             Case{0x06, 0x8000'0000U, 0xffff'ffffU, 0x8000'0000U, 0, 0x8000'0000U},
         }) {
        const auto result = call_bios(swi, r0, r1);
        check(result.r0 == quotient && result.r1 == remainder && result.r3 == magnitude &&
                  result.r2 == 0x1234'5678U,
              "Div : quotient, reste ou valeur absolue faux");
    }
}

// Au-delà, le BIOS double sans fin un diviseur nul : la console reste dans le
// BIOS, en mode superviseur et IRQ masquées, même si une IRQ est en attente.
void bios_divide_by_zero_hangs() {
    for (const auto& [swi, numerator] : {std::pair{0x06, 5U}, std::pair{0x06, 0x8000'0000U}, std::pair{0x07, u32(-2)}}) {
        Fixture fixture;
        fixture.arm({0xef00'0000U | static_cast<std::uint32_t>(swi) << 16U, 0xeaff'fffeU});  // swi ; b .
        auto& machine = fixture.machine();
        auto& registers = machine.cpu.state.regs;
        registers[0] = i32(swi == 0x06 ? numerator : 0U);
        registers[1] = i32(swi == 0x06 ? 0U : numerator);
        machine.run_frame(100);
        machine.interrupts.enable = 1 << InterruptController::vblank;
        machine.interrupts.master_enable = true;
        machine.interrupts.request(InterruptController::vblank);
        machine.run_frame(2000);
        check(fixture.reg(15) == 0x3b4 && machine.cpu.state.irq_disabled &&
                  (machine.cpu.state.cpsr() & 0x1f) == CpuState::mode_supervisor,
              "Div par zéro : la console doit rester bloquée dans le BIOS");
    }
}

// Relecture des registres d'E/S (GBATEK) : chaque registre est écrit, puis
// relu. Les bits inutilisés se lisent 0, comme la suite de tests de mGBA le
// relève sur console. Un registre en écriture seule ou inutilisé rend le bus
// ouvert quand le mot de 32 bits entier est illisible, 0 sinon.
void io_registers_read_back_console_values() {
    struct Case {
        int offset;
        int written;
        int expected;
        const char* name;
    };
    Fixture fixture;
    auto& bus = fixture.bus();
    bus.write16(i32(0x0400'0084U), 0x0080);  // son allumé
    for (const auto& [offset, written, expected, name] : std::initializer_list<Case>{
             {0x008, 0xffff, 0xdfff, "BG0CNT"},
             {0x00c, 0xffff, 0xffff, "BG2CNT"},
             {0x048, 0xffff, 0x3f3f, "WININ"},
             {0x050, 0xffff, 0x3fff, "BLDCNT"},
             {0x052, 0xffff, 0x1f1f, "BLDALPHA"},
             {0x060, 0xffff, 0x007f, "SOUND1CNT_L"},
             {0x062, 0xffff, 0xffc0, "SOUND1CNT_H"},
             {0x072, 0xffff, 0xe000, "SOUND3CNT_H"},
             {0x080, 0xffff, 0xff77, "SOUNDCNT_L"},
             {0x082, 0xffff, 0x770f, "SOUNDCNT_H"},
             {0x0ba, 0x7fe0, 0x77e0, "DMA0CNT_H"},
             {0x0de, 0x7fe0, 0x7fe0, "DMA3CNT_H"},
             {0x140, 0xffff, 0x0040, "JOYCNT"},
             {0x150, 0xffff, 0x0000, "JOY_RECV_L"},
             {0x154, 0xffff, 0x0000, "JOY_TRANS_L"},
             {0x204, 0xffff, 0x7fff, "WAITCNT"},
             {0x066, 0xffff, 0x0000, "0x066 (SOUND1CNT_X se lit)"},
             {0x0b8, 0xffff, 0x0000, "DMA0CNT_L (DMA0CNT_H se lit)"},
             {0x136, 0xffff, 0x0000, "0x136 (RCNT se lit)"},
             {0x302, 0xffff, 0x0000, "0x302 (POSTFLG se lit)"},
             {0x010, 0xffff, 0xbeef, "BG0HOFS"},
             {0x012, 0xffff, 0xdead, "BG0VOFS"},
             {0x04e, 0xffff, 0xdead, "0x04E (MOSAIC en écriture seule)"},
             {0x054, 0xffff, 0xbeef, "BLDY"},
             {0x0b0, 0xffff, 0xbeef, "DMA0SAD"},
             {0x0e0, 0xffff, 0xbeef, "0x0E0"},
         }) {
        bus.write16(i32(0x0400'0000U + static_cast<std::uint32_t>(offset)), written);
        bus.last_fetch = 0xdead'beefU;  // bus ouvert : dernière instruction lue
        check(bus.read16(i32(0x0400'0000U + static_cast<std::uint32_t>(offset))) == expected, name);
    }
    // DISPSTAT : bits 6 et 7 à 0. SOUNDCNT_X : canaux en cours, en lecture seule.
    bus.write16(i32(0x0400'0004U), 0xffff);
    check((bus.read16(i32(0x0400'0004U)) & 0xffc0) == 0xff00, "DISPSTAT : bits 6 et 7 relus");
    bus.write16(i32(0x0400'0084U), 0x00ff);
    check(bus.read16(i32(0x0400'0084U)) == 0x0080, "SOUNDCNT_X : canaux à l'arrêt relus en cours");
    bus.write16(i32(0x0400'0068U), 0xf000);  // canal 2 : volume 15
    bus.write16(i32(0x0400'006cU), 0x8000);  // départ
    check(bus.read16(i32(0x0400'0084U)) == 0x0082, "SOUNDCNT_X : canal 2 en cours non signalé");
    // Son éteint (GBATEK) : les registres du PSG, 0x60 à 0x81, repartent de
    // zéro et ignorent les écritures ; un départ demandé entre-temps est perdu.
    bus.write16(i32(0x0400'0080U), 0x1177);  // SOUNDCNT_L
    bus.write16(i32(0x0400'0084U), 0x0000);
    check(bus.read16(i32(0x0400'0084U)) == 0x0000, "SOUNDCNT_X : son éteint relu allumé");
    check(bus.read16(i32(0x0400'0068U)) == 0 && bus.read16(i32(0x0400'0080U)) == 0,
          "son éteint : registres du PSG non remis à zéro");
    bus.write16(i32(0x0400'0068U), 0xf000);
    bus.write16(i32(0x0400'006cU), 0x8000);  // départ du canal 2, son éteint
    check(bus.read16(i32(0x0400'0084U)) == 0x0000 && bus.read16(i32(0x0400'0068U)) == 0,
          "son éteint : écriture du PSG gardée");
    bus.write16(i32(0x0400'0084U), 0x0080);
    check(bus.read16(i32(0x0400'0084U)) == 0x0080, "son rallumé : canal parti pendant l'arrêt");
    // Le réglage d'avant l'arrêt est perdu : sans nouveau volume, le DAC du
    // canal 2 reste éteint et le départ ne le fait pas jouer.
    bus.write16(i32(0x0400'006cU), 0x8000);
    check(bus.read16(i32(0x0400'0084U)) == 0x0080, "son rallumé : réglage du canal 2 gardé de l'arrêt");
}

// Port série relu selon son mode (GBATEK), valeurs relevées sur console sans
// câble par la suite de tests de mGBA.
void serial_registers_read_by_mode() {
    Fixture fixture;
    auto& bus = fixture.bus();
    const auto read = [&bus](std::uint32_t offset) { return bus.read16(i32(0x0400'0000U + offset)); };
    const auto write = [&bus](std::uint32_t offset, int value) { bus.write16(i32(0x0400'0000U + offset), value); };

    // Mode normal 8 bits : SIODATA32 se lit 0 ; RCNT donne SC et SI hautes,
    // SD basse, SO basse (SIOCNT bit 3 à 0).
    write(0x128, 0x0000);
    write(0x120, 0xffff);
    check(read(0x120) == 0, "mode normal 8 bits : SIODATA32 relu");
    write(0x134, 0x3fff);
    check(read(0x134) == 0x01f5, "mode normal : RCNT");
    write(0x128, 0xcfff);
    check(read(0x128) == 0x4f8f, "mode normal 8 bits : SIOCNT");

    // Mode normal 32 bits : SIODATA32 se relit, SIOMULTI2-3 non.
    write(0x128, 0x1000);
    write(0x120, 0xffff);
    write(0x124, 0xffff);
    check(read(0x120) == 0xffff && read(0x124) == 0, "mode normal 32 bits : SIODATA32");

    // Multijoueur : SIOMULTI0-3 rendent les données reçues, pas l'écriture du
    // CPU, que SIODATA32 garde pour le mode normal 32 bits.
    write(0x128, 0x2000);
    write(0x120, 0x1234);
    check(read(0x120) == 0 && read(0x126) == 0, "multijoueur : écriture relue dans SIOMULTI");
    write(0x134, 0x3fff);
    check(read(0x134) == 0x01ff, "multijoueur : RCNT");
    write(0x128, 0xefff);
    check(read(0x128) == 0x6f8f, "multijoueur : SIOCNT");
    write(0x128, 0x1000);
    check(read(0x120) == 0x1234, "SIODATA32 : écriture faite en multijoueur perdue");

    // UART, non émulé : FIFO de réception vide.
    write(0x128, 0x3000);
    write(0x128, 0xffff);
    check(read(0x128) == 0x7faf && read(0x12a) == 0, "UART : SIOCNT ou SIODATA8");

    // GPIO : les lignes telles qu'écrites. JOY Bus, non émulé : SI et SO hautes.
    write(0x128, 0x0000);
    write(0x134, 0xbfff);
    check(read(0x134) == 0x81ff, "GPIO : RCNT");
    write(0x134, 0xffff);
    write(0x128, 0xcfff);
    check(read(0x134) == 0xc1fc && read(0x128) == 0x4f8f, "JOY Bus : RCNT ou SIOCNT");
}

} // namespace ravenemu::gba::testing

int main() {
    using namespace ravenemu::gba::testing;
    bios_checksum_and_midi_key();
    midi_key_out_of_range();
    cpu_fast_set_copies_whole_blocks();
    eeprom_window_follows_rom_size();
    bios_arc_tan_follows_its_polynomial();
    bios_arc_tan2_places_the_angle_in_its_quadrant();
    bios_divide_by_zero_and_overflow();
    bios_divide_by_zero_hangs();
    sound_bias_keeps_resolution();
    soft_reset_follows_return_flag();
    haltcnt_write_halts();
    serial_without_cable();
    remote_deferred_transfer_answered();
    io_registers_read_back_console_values();
    serial_registers_read_by_mode();
    bios_decompression();
    endless_huffman_stops_at_its_cycle_cap();
    obj_affine_set_takes_any_stride();
    dma3_video_capture();
    rewriting_an_enabled_dma_keeps_it_stopped();
    object_rendering_budget();
    open_bus_returns_prefetch();
    multiply_and_shift_timings();
    save_state_resumes_cycle_exact();
    return 0;
}
