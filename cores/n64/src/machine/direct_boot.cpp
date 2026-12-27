#include "cartridge/boot_chip.hpp"
#include "disk/drive_firmware.hpp"
#include "machine/machine.hpp"
#include "support/big_endian.hpp"

#include <algorithm>
#include <array>

// Démarrage sans la ROM de la PIF, qui appartient à Nintendo. On refait son
// effet : elle copie les 4 premiers Kio de la cartouche dans la DMEM du RSP et
// saute à leur programme de démarrage, qui charge le jeu lui-même. Source :
// « PIF simulation », https://n64.readthedocs.io/.
//
// Sans cartouche, elle fait de même avec la mémoire du lecteur 64DD, dont le
// programme lance le disque. Quand le joueur n'a pas fourni cette mémoire, on
// refait aussi l'effet de ce programme. Source : « 64DD IPL »,
// https://github.com/LuigiBlood/64dd/wiki.
namespace ravenemu::n64 {
namespace {

constexpr std::uint64_t signal_memory = 0xFFFFFFFFA4000000ULL;

// Taille de la mémoire, où le système des jeux la lit. Le programme de
// démarrage ne l'écrit que s'il règle lui-même la RDRAM.
constexpr std::uint32_t memory_size_address = 0x318;
constexpr std::uint32_t memory_size_address_6105 = 0x3F0;

// Ce que le système d'un jeu trouve en mémoire à son premier départ : le type du
// téléviseur, d'où vient le programme (1 : le lecteur 64DD) et à quelle adresse.
constexpr std::uint32_t tv_type_address = 0x300;
constexpr std::uint32_t boot_device_address = 0x304;
constexpr std::uint32_t boot_base_address = 0x308;
constexpr std::uint32_t drive_boot_base = 0xA6000000;
// L'identité du disque de démarrage, et les quatre octets de sa région, chacun
// derrière un des vecteurs d'exception.
constexpr std::uint32_t disk_identity_address = 0x1A0;
constexpr std::array<std::uint32_t, 4> disk_region_addresses{0x10, 0x90, 0x110, 0x190};
constexpr std::uint32_t physical_mask = 0x1FFFFFFF;

// Deux programmes de démarrage placent le jeu plus bas que ne le dit l'en-tête.
constexpr std::uint32_t entry_offset(BootChip chip) noexcept {
    if (chip == BootChip::cic_6103) return 0x100000;
    return chip == BootChip::cic_6106 ? 0x200000 : 0;
}

BootChip boot_chip(const Rom& rom) noexcept { return identify_boot_chip(rom.bytes().subspan(Rom::header_size, Rom::boot_size - Rom::header_size)); }

} // namespace

// Une mémoire vide n'a pas de programme de démarrage : c'est celui du disque qui
// est lancé, directement.
bool Machine::starts_disk() const noexcept {
    return !rom_->present() && load_big_endian<std::uint32_t>(disk_firmware_->bytes().data() + Rom::header_size) == 0;
}

void Machine::boot() noexcept {
    if (rom_->present()) boot_from(*rom_, false);
    else if (starts_disk()) start_disk();
    else boot_from(*disk_firmware_, true);
}

void Machine::boot_from(const Rom& image, bool in_drive) noexcept {
    std::copy_n(image.bytes().begin(), Rom::boot_size, signal_.memory().begin());
    const auto chip = boot_chip(image);

    cpu_.set_reg(11, signal_memory + 0x40U);
    cpu_.set_reg(19, in_drive ? 1 : 0);
    cpu_.set_reg(20, static_cast<std::uint64_t>(image.header().tv));
    cpu_.set_reg(22, in_drive ? firmware_seed(image) : boot_seed(chip));
    cpu_.set_reg(29, signal_memory + 0x1FF0U);
    cpu_.set_reg(31, signal_memory + 0x1550U);

    const auto size = static_cast<std::uint32_t>(rdram_.size());
    rdram_.write<std::uint32_t>(chip == BootChip::cic_6105 ? memory_size_address_6105 : memory_size_address, size);
    cpu_.jump(signal_memory + 0x40U);
}

void Machine::start_disk() noexcept {
    const auto& disk = *disk_;
    std::uint32_t address = disk.load_address() & physical_mask;
    const std::size_t end = std::min(DiskGeometry::system_block_count + disk.load_count(), DiskGeometry::block_count);
    for (std::size_t number = DiskGeometry::system_block_count; number < end; ++number) {
        const auto block = disk.block(number);
        rdram_.copy_in(address, block);
        address += static_cast<std::uint32_t>(block.size());
    }
    rdram_.write<std::uint32_t>(tv_type_address, static_cast<std::uint32_t>(rom_->header().tv));
    rdram_.write<std::uint32_t>(boot_device_address, 1);
    rdram_.write<std::uint32_t>(boot_base_address, drive_boot_base);
    rdram_.write<std::uint32_t>(memory_size_address, static_cast<std::uint32_t>(rdram_.size()));
    rdram_.copy_in(disk_identity_address, disk.identity());
    for (std::size_t i = 0; i < disk_region_addresses.size(); ++i)
        rdram_.write<std::uint8_t>(disk_region_addresses[i], static_cast<std::uint8_t>(disk.region_code() >> (24U - 8U * i)));

    cpu_.set_reg(29, signal_memory + 0x1FF0U);
    cpu_.jump(static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(disk.load_address())}));
}

bool Machine::run_to_entry_point() {
    if (!rom_->present()) return starts_disk();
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
