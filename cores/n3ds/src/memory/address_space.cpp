#include "memory/address_space.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ravenemu::n3ds {

namespace {

std::string describe(std::uint32_t address, Access access) {
    std::array<char, 80> text{};
    const auto* action = access == Access::write ? "Écriture" : access == Access::execute ? "Exécution" : "Lecture";
    std::snprintf(text.data(), text.size(), "%s interdite à l'adresse 0x%08x.", action, static_cast<unsigned>(address));
    return text.data();
}

// Découpe une suite d'octets par page : `copy(adresse, début, taille)`.
template <class Copy>
void by_page(std::uint32_t address, std::size_t size, Copy copy) {
    for (std::size_t done = 0; done < size;) {
        const auto count = std::min<std::size_t>(size - done, page_size - address % page_size);
        copy(address, done, count);
        address += static_cast<std::uint32_t>(count);
        done += count;
    }
}

} // namespace

MemoryFault::MemoryFault(std::uint32_t fault_address, Access fault_access)
    : std::runtime_error(describe(fault_address, fault_access)), address(fault_address), access(fault_access) {}

void AddressSpace::map(std::uint32_t address, std::span<std::uint8_t> memory, Access access) noexcept {
    for (std::size_t offset = 0; offset < memory.size(); offset += page_size) {
        const auto page = (address + offset) / page_size;
        auto* bytes = memory.data() + offset;
        pages_->read[page] = allows(access, Access::read) ? bytes : nullptr;
        pages_->write[page] = allows(access, Access::write) ? bytes : nullptr;
        pages_->execute[page] = allows(access, Access::execute) ? bytes : nullptr;
    }
}

void AddressSpace::unmap(std::uint32_t address, std::uint32_t size) noexcept {
    for (std::uint32_t page = address / page_size; page < (address + size) / page_size; ++page)
        pages_->read[page] = pages_->write[page] = pages_->execute[page] = nullptr;
}

void AddressSpace::copy_out(const Table& table, std::uint32_t address, std::span<std::uint8_t> output, Access wanted) {
    by_page(address, output.size(), [&](std::uint32_t at, std::size_t done, std::size_t count) {
        const auto* page = find(table, at);
        if (page == nullptr) throw MemoryFault(at, wanted);
        std::memcpy(output.data() + done, page + at % page_size, count);
    });
}

void AddressSpace::read_bytes(std::uint32_t address, std::span<std::uint8_t> output) const {
    copy_out(pages_->read, address, output, Access::read);
}

void AddressSpace::write_bytes(std::uint32_t address, std::span<const std::uint8_t> input) {
    by_page(address, input.size(), [&](std::uint32_t at, std::size_t done, std::size_t count) {
        auto* page = find(pages_->write, at);
        if (page == nullptr) throw MemoryFault(at, Access::write);
        std::memcpy(page + at % page_size, input.data() + done, count);
    });
}

bool AddressSpace::covers(const Table& table, std::uint32_t address, std::uint32_t size) noexcept {
    if (size == 0) return true;
    if (address >= end || size > end - address) return false;
    for (std::uint32_t page = address / page_size; page <= (address + size - 1U) / page_size; ++page)
        if (table[page] == nullptr) return false;
    return true;
}

bool AddressSpace::readable(std::uint32_t address, std::uint32_t size) const noexcept {
    return covers(pages_->read, address, size);
}
bool AddressSpace::writable(std::uint32_t address, std::uint32_t size) const noexcept {
    return covers(pages_->write, address, size);
}

} // namespace ravenemu::n3ds
