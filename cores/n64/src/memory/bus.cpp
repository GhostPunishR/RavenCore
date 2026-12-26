#include "memory/bus.hpp"

namespace ravenemu::n64 {
namespace {

constexpr std::uint32_t peripheral_start = 0x05000000;
constexpr std::uint32_t chip_rom_start = 0x1FC00000;
constexpr std::uint32_t chip_ram_start = 0x1FC007C0;
constexpr std::uint32_t chip_end = 0x1FC00800;

} // namespace

std::uint32_t Bus::read_word(std::uint32_t address) noexcept {
    if (address >= peripheral_start) {
        if (address < chip_rom_start || address >= chip_end) return address < 0x80000000U ? peripheral_.read_bus(address) : 0U;
        return address >= chip_ram_start ? serial_.read_chip(address) : 0U; // la ROM de la PIF se ferme au démarrage
    }
    switch (address >> 20U) {
    case 0x03F: return rdram_interface_.read_chip(address);
    case 0x040: return address < 0x04040000U ? signal_.read_memory(address) : signal_.read(address);
    case 0x041: return display_.read(address);
    case 0x042: return display_.read_span(address);
    case 0x043: return mips_.read(address);
    case 0x044: return video_.read(address);
    case 0x045: return audio_.read(address);
    case 0x046: return peripheral_.read(address);
    case 0x047: return rdram_interface_.read(address);
    case 0x048: return serial_.read(address);
    default: return 0;
    }
}

void Bus::write_word(std::uint32_t address, std::uint32_t value) noexcept {
    if (address >= peripheral_start) {
        if (address < chip_rom_start || address >= chip_end) {
            if (address < 0x80000000U) peripheral_.write_bus(address, value);
        } else if (address >= chip_ram_start) {
            serial_.write_chip(address, value);
        }
        return;
    }
    switch (address >> 20U) {
    case 0x03F: rdram_interface_.write_chip(address, value); break;
    case 0x040: address < 0x04040000U ? signal_.write_memory(address, value) : signal_.write(address, value); break;
    case 0x041: display_.write(address, value); break;
    case 0x042: display_.write_span(address, value); break;
    case 0x043: mips_.write(address, value); break;
    case 0x044: video_.write(address, value); break;
    case 0x045: audio_.write(address, value); break;
    case 0x046: peripheral_.write(address, value); break;
    case 0x047: rdram_interface_.write(address, value); break;
    case 0x048: serial_.write(address, value); break;
    default: break;
    }
}

} // namespace ravenemu::n64
