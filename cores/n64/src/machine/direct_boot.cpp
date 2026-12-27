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

} // namespace

void Machine::boot() noexcept {
    const auto image = rom_->bytes();
    std::copy_n(image.begin(), Rom::boot_size, signal_.memory().begin());
    const auto chip = identify_boot_chip(image.subspan(Rom::header_size, Rom::boot_size - Rom::header_size));

    cpu_.set_reg(11, signal_memory + 0x40U);
    cpu_.set_reg(20, static_cast<std::uint64_t>(rom_->header().tv));
    cpu_.set_reg(22, boot_seed(chip));
    cpu_.set_reg(29, signal_memory + 0x1FF0U);
    cpu_.set_reg(31, signal_memory + 0x1550U);

    const auto size = static_cast<std::uint32_t>(rdram_.size());
    rdram_.write<std::uint32_t>(chip == BootChip::cic_6105 ? memory_size_address_6105 : memory_size_address, size);
    cpu_.jump(signal_memory + 0x40U);
}

} // namespace ravenemu::n64
