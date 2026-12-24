#include "memory/bus9.hpp"

#include <algorithm>

// Bus de l'ARM9 : la carte mémoire complète, pour les accès qui n'ont pas de
// chemin direct (bus9.hpp).
namespace ravenemu::nds {

// Octet visé par l'accès, ou nullptr pour les E/S, le slot GBA, la VRAM et
// les zones vides. La DTCM ne sert pas au code ; la DMA ne voit pas les TCM.
std::uint8_t* Bus9::locate(std::uint32_t address, bool write, bool code, Region& region) noexcept {
    auto& cp = hw_.cp15;
    if (!dma_) {
        if (write ? cp.in_itcm(address) : cp.reads_itcm(address)) {
            region = Region::tcm;
            return cp.itcm(address);
        }
        if (!code && (write ? cp.in_dtcm(address) : cp.reads_dtcm(address))) {
            region = Region::tcm;
            return cp.dtcm(address);
        }
    }
    switch (address >> 24U) {
    case 0x02: region = Region::main_ram; return hw_.memory.main(address);
    case 0x03: region = Region::wram; return hw_.memory.wram9(address);
    case 0x04: region = Region::io; return nullptr;
    case 0x05: region = Region::palette; return &hw_.memory.palette[address & 0x7ffU];
    case 0x06: region = Region::vram; return nullptr;
    case 0x07: region = Region::oam; return &hw_.memory.oam[address & 0x7ffU];
    case 0x08:
    case 0x09: region = Region::gba_rom; return nullptr;
    case 0x0a: region = Region::gba_ram; return nullptr;
    case 0xff:
        if (address >= 0xffff'0000U) {
            region = Region::bios;
            return write ? nullptr : &bios_[address & (arm9_bios_size - 1)];
        }
        [[fallthrough]];
    default: region = Region::none; return nullptr;
    }
}

Bus9::CodeCosts Bus9::code_costs(Region region) const noexcept {
    const auto cached = (hw_.cp15.control() & Cp15::instruction_cache) != 0 && (region == Region::main_ram || region == Region::bios);
    const auto word = cached ? 1 : arm9_code_cost(region);
    return {static_cast<Cycles>(word), static_cast<Cycles>((word + 1) / 2)};
}

// Ouvre le bloc aligné qui contient `address`, d'une taille où la carte ne
// change pas : 4 Kio en général, une copie entière de la RAM principale ou de
// l'ITCM. La fin de l'ITCM est une puissance de deux, d'au moins 4 Kio : elle
// ne coupe aucun de ces blocs. Sans mémoire directe (VRAM, slot GBA), le bloc
// reste fermé.
void Bus9::open_code(std::uint32_t address) noexcept {
    code_.close();
    Region region{};
    const auto* at = locate(address, false, true, region);
    if (at == nullptr) return;
    auto size = std::uint32_t{0x1000};
    if (region == Region::main_ram) size = Memory::main_ram_size;
    else if (region == Region::tcm) size = std::min<std::uint32_t>(hw_.cp15.itcm_read_end(), Cp15::itcm_size);
    const auto offset = address & (size - 1U);
    code_ = {at - offset, address - offset, size, region, code_costs(region)};
}

std::uint32_t Bus9::fetch_elsewhere(std::uint32_t address, unsigned width) {
    open_code(address);
    Region region{};
    const auto* at = locate(address, false, true, region);
    const auto costs = code_costs(region);
    hw_.arm9_cycles += width == 4 ? costs.word : costs.half;
    return at != nullptr ? load(at, width) : other_read(address, width, region);
}

void Bus9::refill_elsewhere(std::uint32_t address, bool thumb) {
    open_code(address);
    Region region{};
    static_cast<void>(locate(address, false, true, region));
    hw_.arm9_cycles += code_costs(region).word * (thumb ? 1 : 2);
}

std::uint32_t Bus9::peek(std::uint32_t address, unsigned width) {
    Region region{};
    const auto* at = locate(address, false, false, region);
    return at != nullptr ? load(at, width) : 0U;
}

std::uint32_t Bus9::read_elsewhere(std::uint32_t address, unsigned width) {
    Region region{};
    const auto* at = locate(address, false, false, region);
    charge_data(region, address, width, false);
    return at != nullptr ? load(at, width) : other_read(address, width, region);
}

void Bus9::write_elsewhere(std::uint32_t address, std::uint32_t value, unsigned width) {
    // Les commandes 3D, écrites par milliers à chaque image.
    if (width == 4 && address - geometry_ports < geometry_ports_size && !hw_.cp15.in_itcm(address)) {
        charge_data(Region::io, address, 4, true);
        return write_geometry(address - geometry_ports, value, 0xffff'ffffU);
    }
    Region region{};
    auto* at = locate(address, true, false, region);
    charge_data(region, address, width, true);
    // Palettes, VRAM et OAM ignorent les écritures de 8 bits (GBATEK).
    if (width == 1 && (region == Region::palette || region == Region::vram || region == Region::oam)) return;
    if (region == Region::palette || region == Region::oam) {
        hw_.line_thread.finish();
        ++hw_.memory.screen_revision;
    }
    if (at != nullptr) store(at, value, width);
    else if (region == Region::io) io_write(address, value, width);
    else if (region == Region::vram) vram_write(address, value, width);
}

} // namespace ravenemu::nds
