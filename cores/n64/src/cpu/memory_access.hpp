#pragma once

#include "cpu/cpu.hpp"

// Accès mémoire du VR4300, inclus par les fichiers qui en font. Le chemin
// direct sert presque tout : le noyau dans les zones KSEG0 et KSEG1, qui
// montrent les 512 premiers Mio sans passer par le TLB.
namespace ravenemu::n64 {

inline bool Cpu::translate(std::uint64_t address, Access access, std::uint32_t& physical) noexcept {
    const std::uint64_t offset = address - 0xFFFFFFFF80000000ULL;
    if (offset < 0x40000000U && system_.mode() == Mode::kernel) [[likely]] {
        physical = static_cast<std::uint32_t>(offset) & 0x1FFFFFFFU;
        return true;
    }
    return translate_slow(address, access, physical);
}

template <class T>
bool Cpu::load(std::uint64_t address, T& value) noexcept {
    if ((address & (sizeof(T) - 1U)) != 0) [[unlikely]] {
        raise_address(Exception::address_load, address, false, false);
        return false;
    }
    std::uint32_t physical = 0;
    if (!translate(address, Access::load, physical)) return false;
    value = bus_.read<T>(physical);
    return true;
}

template <class T>
bool Cpu::store(std::uint64_t address, std::uint64_t value) noexcept {
    if ((address & (sizeof(T) - 1U)) != 0) [[unlikely]] {
        raise_address(Exception::address_store, address, false, false);
        return false;
    }
    std::uint32_t physical = 0;
    if (!translate(address, Access::store, physical)) return false;
    bus_.write<T>(physical, value);
    return true;
}

} // namespace ravenemu::n64
