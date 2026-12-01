#include "machine/machine.hpp"

#include "check.hpp"

#include "../homebrew/timing.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <span>
#include <vector>

// Sonde de temps (cores/nds/homebrew/timing_arm9.c), démarrée directement :
// ses durées, en cycles de 33 MHz, sont relues en RAM principale et affichées.
// Elles fixent le modèle actuel du cœur : l'ARM9 puis l'ARM7 avancent par
// tranches d'au plus Machine::max_slice cycles, et les événements se traitent
// entre deux tranches. Les bornes vérifiées ici découlent de ce modèle ; la
// référence matérielle s'obtient en lançant la même ROM sur une console.
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;

constexpr const char* names[TIMING_MEASURES] = {"IPCSYNC", "RAM", "FIFO IPC", "IF minuteur", "DMA 256 mots"};

std::uint32_t word(Machine& machine, std::uint32_t address) {
    const auto* bytes = machine.hw.memory.main(address);
    return std::uint32_t{bytes[0]} | std::uint32_t{bytes[1]} << 8U | std::uint32_t{bytes[2]} << 16U | std::uint32_t{bytes[3]} << 24U;
}

struct Measure {
    std::array<std::uint32_t, TIMING_SAMPLES> samples{};
    [[nodiscard]] std::uint32_t low() const { return *std::ranges::min_element(samples); }
    [[nodiscard]] std::uint32_t high() const { return *std::ranges::max_element(samples); }
};

std::array<Measure, TIMING_MEASURES> run(const std::vector<std::uint8_t>& rom) {
    Machine machine{rom};
    for (int frame = 0; frame < 60 && word(machine, TIMING_RESULTS + 4) != TIMING_DONE; ++frame) machine.run_frame();
    check(word(machine, TIMING_RESULTS) == TIMING_MAGIC && word(machine, TIMING_RESULTS + 4) == TIMING_DONE,
          "sonde de temps : mesures finies en moins d'une seconde");
    std::array<Measure, TIMING_MEASURES> measures{};
    for (unsigned measure = 0; measure < TIMING_MEASURES; ++measure)
        for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample)
            measures[measure].samples[sample] = word(machine, TIMING_RESULTS + 8 + 4 * (measure * TIMING_SAMPLES + sample));
    return measures;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("usage : nds_raven_timing_tests raven_timing.nds\n", stderr);
        return 2;
    }
    std::ifstream file{argv[1], std::ios::binary};
    const std::vector<std::uint8_t> rom{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    const auto measures = run(rom);
    const auto again = run(rom);
    for (unsigned measure = 0; measure < TIMING_MEASURES; ++measure)
        check(measures[measure].samples == again[measure].samples, "sonde de temps : mêmes durées à chaque lancement");
    // Un aller-retour : la boucle d'attente de chaque CPU, plus au plus une
    // tranche, car l'ARM9 ne voit la réponse de l'ARM7 qu'à la tranche suivante.
    for (const auto measure : {MEASURE_SYNC, MEASURE_RAM, MEASURE_FIFO})
        check(measures[measure].low() > 0 && measures[measure].high() <= Machine::max_slice + 32,
              "aller-retour entre les CPU : au plus une tranche de retard");
    // La tranche s'arrête au débordement du minuteur : le drapeau se voit
    // au tour suivant de la boucle, toujours au même nombre de cycles.
    check(measures[MEASURE_IRQ_FLAG].low() == measures[MEASURE_IRQ_FLAG].high() && measures[MEASURE_IRQ_FLAG].high() <= 32,
          "drapeau d'IRQ d'un minuteur : vu à date fixe après le débordement");
    // L'ARM9 compte en demi-cycles : une copie identique dure n ou n + 1 cycles.
    check(measures[MEASURE_DMA].high() - measures[MEASURE_DMA].low() <= 1, "DMA immédiate : même durée à chaque essai");
    std::puts("Mesure          min    max   (cycles de 33 MHz, 16 essais)");
    for (unsigned measure = 0; measure < TIMING_MEASURES; ++measure) {
        std::printf("%-12s %6u %6u  :", names[measure], measures[measure].low(), measures[measure].high());
        for (const auto cycles : measures[measure].samples) std::printf(" %u", cycles);
        std::puts("");
    }
    return 0;
}
