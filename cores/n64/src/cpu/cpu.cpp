#include "cpu/cpu.hpp"

#include "cpu/memory_access.hpp"

namespace ravenemu::n64 {

void Cpu::raise(Exception code, unsigned coprocessor, bool refill) noexcept {
    jump(system_.enter(code, current_pc_, current_delay_slot_, refill, coprocessor));
}

void Cpu::raise_address(Exception code, std::uint64_t address, bool translation, bool refill) noexcept {
    system_.record_address(address, translation);
    raise(code, 0, refill);
}

// Le reste de la carte des adresses virtuelles : zones du TLB, adresses de
// 64 bits et modes sans privilège.
bool Cpu::translate_slow(std::uint64_t address, Access access, std::uint32_t& physical) noexcept {
    const auto mode = system_.mode();
    const auto refuse = [&] {
        raise_address(access == Access::store ? Exception::address_store : Exception::address_load, address, false, false);
        return false;
    };
    if (!system_.wide_addresses()) {
        // Une moitié haute d'adresse n'est contrôlée qu'à partir de 0x80000000.
        const auto low = static_cast<std::uint32_t>(address);
        if (low < 0x80000000U) return translate_mapped(address, access, physical);
        if (address >> 32U != 0xFFFFFFFFU || mode == Mode::user) return refuse();
        const bool supervisor_segment = low >= 0xC0000000U && low < 0xE0000000U;
        if (mode == Mode::supervisor && !supervisor_segment) return refuse();
        if (low < 0xC0000000U) {
            physical = low & 0x1FFFFFFFU;
            return true;
        }
        return translate_mapped(address, access, physical);
    }

    const std::uint64_t offset = address & 0x3FFFFFFFFFFFFFFFULL;
    constexpr std::uint64_t mapped_span = std::uint64_t{1} << 40U;
    switch (address >> 62U) {
    case 0: return offset < mapped_span ? translate_mapped(address, access, physical) : refuse();
    case 1: return mode != Mode::user && offset < mapped_span ? translate_mapped(address, access, physical) : refuse();
    case 2: // huit fenêtres sur toute la mémoire physique
        if (mode != Mode::kernel || (address & 0x07FFFFFF00000000ULL) != 0) return refuse();
        physical = static_cast<std::uint32_t>(address);
        return true;
    default: break;
    }
    if (address >= 0xFFFFFFFF80000000ULL) {
        const auto low = static_cast<std::uint32_t>(address);
        if (mode == Mode::user) return refuse();
        if (mode == Mode::supervisor && (low < 0xC0000000U || low >= 0xE0000000U)) return refuse();
        if (low < 0xC0000000U) {
            physical = low & 0x1FFFFFFFU;
            return true;
        }
        return translate_mapped(address, access, physical);
    }
    return mode == Mode::kernel && offset < mapped_span - 0x80000000ULL ? translate_mapped(address, access, physical) : refuse();
}

bool Cpu::translate_mapped(std::uint64_t address, Access access, std::uint32_t& physical) noexcept {
    const std::uint64_t page = address >> 12U;
    auto& cached = pages_[static_cast<std::size_t>(page % pages_.size())];
    if (cached.page == page && cached.version == system_.translation_version() && (cached.writable || access != Access::store)) {
        physical = cached.physical | (static_cast<std::uint32_t>(address) & 0xFFFU);
        return true;
    }
    const auto found = system_.tlb().translate(address, system_.address_space());
    if (!found.found || !found.valid) {
        raise_address(access == Access::store ? Exception::tlb_store : Exception::tlb_load, address, true, !found.found);
        return false;
    }
    if (access == Access::store && !found.writable) {
        raise_address(Exception::tlb_modification, address, true, false);
        return false;
    }
    physical = found.physical;
    cached = {page, found.physical & ~0xFFFU, system_.translation_version(), found.writable};
    return true;
}

// La même traduction, sans jamais échouer ni rien changer, si elle a déjà servi.
bool Cpu::find_recent_page(std::uint64_t address, bool writing, std::uint32_t& physical) const noexcept {
    const std::uint64_t page = address >> 12U;
    const auto& cached = pages_[static_cast<std::size_t>(page % pages_.size())];
    if (system_.wide_addresses() || static_cast<std::uint32_t>(address) >= 0x80000000U) return false;
    if (cached.page != page || cached.version != system_.translation_version() || (writing && !cached.writable)) return false;
    physical = cached.physical | (static_cast<std::uint32_t>(address) & 0xFFFU);
    return true;
}

} // namespace ravenemu::n64
