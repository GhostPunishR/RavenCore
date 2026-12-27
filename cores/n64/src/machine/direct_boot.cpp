#include "cartridge/boot_chip.hpp"
#include "machine/machine.hpp"
#include "support/big_endian.hpp"

#include <algorithm>

// Démarrage sans la ROM de la PIF, qui appartient à Nintendo. On refait son
// effet : elle copie les 4 premiers Kio de la cartouche dans la DMEM du RSP et
// saute à leur programme de démarrage, qui charge le jeu lui-même. Source :
// « PIF simulation », https://n64.readthedocs.io/.
namespace ravenemu::n64 {
namespace {

constexpr std::uint64_t signal_memory = 0xFFFFFFFFA4000000ULL;

// Taille de la mémoire, où le système des jeux la lit. Le programme de
// démarrage ne l'écrit que s'il règle lui-même la RDRAM.
constexpr std::uint32_t memory_size_address = 0x318;
constexpr std::uint32_t memory_size_address_6105 = 0x3F0;

// Deux programmes de démarrage placent le jeu plus bas que ne le dit l'en-tête.
constexpr std::uint32_t entry_offset(BootChip chip) noexcept {
    if (chip == BootChip::cic_6103) return 0x100000;
    return chip == BootChip::cic_6106 ? 0x200000 : 0;
}

BootChip boot_chip(const Rom& rom) noexcept { return identify_boot_chip(rom.bytes().subspan(Rom::header_size, Rom::boot_size - Rom::header_size)); }

} // namespace

void Machine::boot() noexcept {
    const auto image = rom_->bytes();
    std::copy_n(image.begin(), Rom::boot_size, signal_.memory().begin());
    const auto chip = boot_chip(*rom_);

    cpu_.set_reg(11, signal_memory + 0x40U);
    cpu_.set_reg(20, static_cast<std::uint64_t>(rom_->header().tv));
    cpu_.set_reg(22, boot_seed(chip));
    cpu_.set_reg(29, signal_memory + 0x1FF0U);
    cpu_.set_reg(31, signal_memory + 0x1550U);

    const auto size = static_cast<std::uint32_t>(rdram_.size());
    rdram_.write<std::uint32_t>(chip == BootChip::cic_6105 ? memory_size_address_6105 : memory_size_address, size);
    cpu_.jump(signal_memory + 0x40U);
}

bool Machine::run_to_entry_point() {
    const auto entry = static_cast<std::int32_t>(rom_->header().entry_point - entry_offset(boot_chip(*rom_)));
    const auto address = static_cast<std::uint64_t>(std::int64_t{entry});
    while (cpu_.program_counter() != address) {
        if (scheduler_.now >= cpu_frequency) return false;
        cpu_.step();
        scheduler_.dispatch([this](Event event) { handle(event); });
    }
    return true;
}

} // namespace ravenemu::n64
