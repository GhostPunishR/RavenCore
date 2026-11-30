#include "cartridge/header.hpp"
#include "machine/machine.hpp"
#include "ravenemu/core.hpp"

#include "check.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

/**
 * Filet des états instantanés du DS, entrée non fiable par nature (fichiers
 * `.state` d'un frontend). Comme pour GB, GBC et GBA (state_mutation_test),
 * chaque mutation remplace un mot de 32 bits par une valeur piège : l'état
 * doit être refusé par SaveStateError, ou bien accepté puis exécuté sans
 * incident, et run_frame doit finir. La CI l'exécute aussi sous ASan/UBSan.
 *
 * L'état fait plusieurs Mio, surtout des mémoires : sont balayés tous les mots
 * du début (ordonnanceur, interruptions, IPC, timers, balayage) et de la fin
 * (dates, cycles, bus, CPU), puis ceux qui ne sont pas dans une longue suite
 * d'octets égaux (mémoires vides, image unie), et des positions tirées au sort.
 * Une seule machine sert à toutes les lectures : une lecture acceptée réécrit
 * tout l'état, celui d'une lecture refusée compris. Sous ASan, un mot sur
 * quatre seulement, pour garder la CI brève ; les autres constructions
 * balaient tout.
 */
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;

constexpr std::array<std::uint32_t, 10> traps{
    0x0000'0000U, 0xffff'ffffU, 0x8000'0000U, 0x7fff'ffffU, 0x0001'0000U,
    0x0000'ffffU, 0x0000'0100U, 0x0000'0028U, 0x0000'0008U, 0x4000'0000U,
};

// ARM9 et ARM7 : `b .` chargé en RAM principale.
std::vector<std::uint8_t> idle_rom() {
    std::vector<std::uint8_t> rom(0x800);
    for (std::size_t at : {0x20U, 0x30U}) {
        const std::uint32_t words[] = {0x200, 0x0200'0000U, 0x0200'0000U, 4};
        for (unsigned index = 0; index < 4; ++index)
            for (unsigned byte = 0; byte < 4; ++byte) rom[at + index * 4 + byte] = static_cast<std::uint8_t>(words[index] >> (8U * byte));
    }
    rom[0x200] = 0xfe;
    rom[0x201] = 0xff;
    rom[0x202] = 0xff;
    rom[0x203] = 0xea;
    const auto crc = crc16(std::span<const std::uint8_t>{rom}.first(0x15e));
    rom[0x15e] = static_cast<std::uint8_t>(crc);
    rom[0x15f] = static_cast<std::uint8_t>(crc >> 8U);
    return rom;
}

// Une machine active : IPC, timers, son, géométrie en attente de paramètres,
// sauvée au milieu d'une ligne.
std::vector<std::uint8_t> busy_state(const std::vector<std::uint8_t>& rom) {
    Machine machine{rom};
    auto& bus9 = machine.bus9;
    auto& bus7 = machine.bus7;
    bus9.write32(0x0400'0184U, 0x8008U);       // IPCFIFOCNT : FIFO activée et vidée
    bus9.write32(0x0400'0188U, 0x1234'5678U);  // deux mots vers l'ARM7
    bus9.write32(0x0400'0188U, 0x9abc'def0U);
    bus9.write32(0x0400'0100U, 0x00c1'ff00U);  // TM0 de l'ARM9 : F/64, IRQ
    bus7.write32(0x0400'0104U, 0x0080'8000U);  // TM1 de l'ARM7
    bus7.write32(0x0400'0500U, 0x807fU);       // SOUNDCNT
    bus7.write16(0x0400'0488U, 0xfc00U);
    bus7.write32(0x0400'0480U, 0xe340'007fU);  // SOUND8CNT : PSG, départ
    bus9.write32(0x0400'0400U, 0x0000'1011U);  // PUSH, puis MTX_MODE qui attend son paramètre
    machine.run_frame();
    machine.run_frame();
    machine.run_for(12'345);
    return machine.save_state();
}

#if defined(__SANITIZE_ADDRESS__)
constexpr std::size_t sweep_step = 16;  // octets entre deux mots balayés
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
constexpr std::size_t sweep_step = 16;
#else
constexpr std::size_t sweep_step = 4;
#endif
#else
constexpr std::size_t sweep_step = 4;
#endif

struct Outcome {
    int rejected{};
    int accepted{};
};

// `state` : l'état valide, rendu intact après chaque essai.
void mutate_and_run(Machine& machine, std::vector<std::uint8_t>& state, std::size_t offset, std::uint32_t trap, Outcome& outcome) {
    std::array<std::uint8_t, 4> kept{};
    for (std::size_t index = 0; index < 4; ++index) {
        kept[index] = state[offset + index];
        state[offset + index] = static_cast<std::uint8_t>(trap >> (24U - 8U * index));
    }
    try {
        machine.load_state(state);
        ++outcome.accepted;
        machine.run_frame();  // doit finir
        machine.audio().clear();
    } catch (const ravenemu::SaveStateError&) {
        ++outcome.rejected;
    }
    for (std::size_t index = 0; index < 4; ++index) state[offset + index] = kept[index];
}

// Débuts des mots hors d'une suite d'au moins 64 octets égaux.
std::vector<std::size_t> varied_words(const std::vector<std::uint8_t>& bytes) {
    std::vector<bool> uniform(bytes.size());
    for (std::size_t start = 0; start < bytes.size();) {
        auto end = start;
        while (end < bytes.size() && bytes[end] == bytes[start]) ++end;
        if (end - start >= 64) std::fill(uniform.begin() + static_cast<std::ptrdiff_t>(start), uniform.begin() + static_cast<std::ptrdiff_t>(end), true);
        start = end;
    }
    std::vector<std::size_t> offsets;
    for (std::size_t offset = 0; offset + 4 <= bytes.size(); offset += 4)
        if (!uniform[offset]) offsets.push_back(offset);
    return offsets;
}

} // namespace

int main() {
    const auto rom = idle_rom();
    const auto valid = busy_state(rom);
    Machine machine{rom};
    machine.load_state(valid);
    check(machine.save_state() == valid, "état valide restauré à l'identique");
    auto state = valid;
    Outcome outcome;
    std::size_t tried = 0;
    const auto head = std::min<std::size_t>(2048, valid.size() - 4);
    for (std::size_t offset = 0; offset < head; offset += sweep_step, ++tried)
        mutate_and_run(machine, state, offset, traps[(offset / 4) % traps.size()], outcome);
    const auto tail = valid.size() >= 4096 ? valid.size() - 4096 : 0;
    for (std::size_t offset = tail & ~std::size_t{3}; offset + 4 <= valid.size(); offset += sweep_step, ++tried)
        mutate_and_run(machine, state, offset, traps[(offset / 4 + 3) % traps.size()], outcome);
    // Les mots variés du milieu, 800 au plus (200 sous ASan), répartis.
    auto middle = varied_words(valid);
    std::erase_if(middle, [&](std::size_t offset) { return offset < head || offset >= tail; });
    const auto stride = std::max<std::size_t>(1, middle.size() * sweep_step / 4 / 800);
    for (std::size_t index = 0; index < middle.size(); index += stride, ++tried)
        mutate_and_run(machine, state, middle[index], traps[(index / stride) % traps.size()], outcome);
    std::mt19937 random(0x524e'4453U);
    for (std::size_t round = 0; round < 800 / sweep_step; ++round, ++tried) {
        const auto offset = static_cast<std::size_t>(random() % (valid.size() - 3));
        mutate_and_run(machine, state, offset, traps[random() % traps.size()], outcome);
    }
    check(state == valid, "état d'origine rétabli après chaque essai");
    machine.load_state(valid);
    machine.run_frame();
    check(outcome.rejected > 0 && outcome.accepted > 0, "des corruptions refusées, d'autres acceptées et exécutées");
    check(static_cast<std::size_t>(outcome.rejected + outcome.accepted) == tried, "chaque mutation lue jusqu'au bout");
    std::printf("%zu mutations : %d refusées, %d acceptées et exécutées (%zu mots variés au milieu)\n", tried, outcome.rejected,
                outcome.accepted, middle.size());
    return 0;
}
