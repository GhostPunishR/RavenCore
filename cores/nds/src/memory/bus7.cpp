#include "memory/bus7.hpp"

// Bus de l'ARM7 : la carte mémoire complète, pour les accès qui n'ont pas de
// chemin direct (bus7.hpp).
namespace ravenemu::nds {

// Octet visé par l'accès, ou nullptr pour les E/S, le slot GBA, la VRAM et
// les zones vides.
std::uint8_t* Bus7::locate(std::uint32_t address, bool write, Region& region) noexcept {
    switch (address >> 24U) {
    case 0x00:
        if (address < arm7_bios_size) {
            region = Region::bios;
            return write ? nullptr : &bios_[address];
        }
        break;
    case 0x02: region = Region::main_ram; return hw_.memory.main(address);
    case 0x03: region = Region::wram; return hw_.memory.wram7(address);
    case 0x04: region = Region::io; return nullptr;
    case 0x06: region = Region::vram; return nullptr;
    case 0x08:
    case 0x09: region = Region::gba_rom; return nullptr;
    case 0x0a: region = Region::gba_ram; return nullptr;
    default: break;
    }
    region = Region::none;
    return nullptr;
}

// Ouvre le bloc aligné qui contient `address`, d'une taille où la carte ne
// change pas : les 16 Kio du BIOS ou d'une part de WRAM partagée, une copie
// entière de la RAM principale ou de la WRAM de l'ARM7. Sans mémoire directe
// (VRAM, slot GBA), le bloc reste fermé.
void Bus7::open_code(std::uint32_t address) noexcept {
    window_.close();
    Region region{};
    const auto* at = locate(address, false, region);
    if (at == nullptr) return;
    auto size = std::uint32_t{0x4000};
    if (region == Region::main_ram) size = Memory::main_ram_size;
    else if (address >= 0x0380'0000U) size = Memory::arm7_wram_size;
    const auto offset = address & (size - 1U);
    window_ = {at - offset, address - offset, size, region, arm7_code_costs(region)};
}

std::uint32_t Bus7::fetch_elsewhere(std::uint32_t address, unsigned width) {
    open_code(address);
    Region region{};
    const auto* at = locate(address, false, region);
    charge_code(region, arm7_code_costs(region), address, width);
    return at != nullptr ? load(at, width) : other_read(address, width, region);
}

void Bus7::refill_elsewhere(std::uint32_t address, bool thumb) {
    open_code(address);
    Region region{};
    static_cast<void>(locate(address, false, region));
    charge_refill(region, arm7_code_costs(region), address, thumb ? 2U : 4U);
}

std::uint32_t Bus7::peek(std::uint32_t address, unsigned width) {
    Region region{};
    const auto* at = locate(address, false, region);
    return at != nullptr ? load(at, width) : 0U;
}

void Bus7::poke(std::uint32_t address, std::uint32_t value, unsigned width) {
    Region region{};
    auto* at = locate(address, true, region);
    if (at != nullptr) store(at, value, width);
}

std::uint32_t Bus7::read_elsewhere(std::uint32_t address, unsigned width) {
    Region region{};
    const auto* at = locate(address, false, region);
    charge_data(region, address, width);
    return at != nullptr ? load(at, width) : other_read(address, width, region);
}

void Bus7::write_elsewhere(std::uint32_t address, std::uint32_t value, unsigned width) {
    Region region{};
    auto* at = locate(address, true, region);
    charge_data(region, address, width);
    if (at != nullptr) store(at, value, width);
    else if (region == Region::io) io_write(address, value, width);
    else if (region == Region::vram) hw_.vram.write(Vram::arm7, address & 0x3ffffU, value, width);
}

} // namespace ravenemu::nds
