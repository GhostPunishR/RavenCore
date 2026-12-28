#pragma once

#include "memory/page.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>

// Mémoire virtuelle du programme : une table de pages de 4 Kio, comme celle que le
// système de la 3DS règle dans la MMU. Un programme n'atteint que le premier Gio.
namespace ravenemu::n3ds {

// Droits d'une page, avec les valeurs des appels système.
enum class Access : std::uint8_t { none = 0, read = 1, write = 2, read_write = 3, execute = 4, read_execute = 5 };
[[nodiscard]] constexpr bool allows(Access access, Access wanted) noexcept {
    return (static_cast<unsigned>(access) & static_cast<unsigned>(wanted)) == static_cast<unsigned>(wanted);
}

// Accès à une page absente ou interdite : sur la console, le programme s'arrête.
class MemoryFault : public std::runtime_error {
public:
    MemoryFault(std::uint32_t address, Access access);
    std::uint32_t address;
    Access access;
};

class AddressSpace {
public:
    static constexpr std::uint32_t end = 0x4000'0000;

    // `address` et `memory.size()` en pages entières, sous `end`.
    void map(std::uint32_t address, std::span<std::uint8_t> memory, Access access) noexcept;
    void unmap(std::uint32_t address, std::uint32_t size) noexcept;

    template <class T>
    [[nodiscard]] T read(std::uint32_t address) const {
        return access<T>(pages_->read, address, Access::read);
    }
    template <class T>
    [[nodiscard]] T fetch(std::uint32_t address) const {
        return access<T>(pages_->execute, address, Access::execute);
    }
    template <class T>
    void write(std::uint32_t address, T value) {
        static_assert(std::is_unsigned_v<T>);
        const auto offset = address % page_size;
        if (auto* page = find(pages_->write, address); page != nullptr && offset <= page_size - sizeof(T)) [[likely]] {
            std::memcpy(page + offset, &value, sizeof(T));
            return;
        }
        write_bytes(address, {reinterpret_cast<const std::uint8_t*>(&value), sizeof(T)});
    }

    // Suites d'octets, même à cheval sur des pages dispersées.
    void read_bytes(std::uint32_t address, std::span<std::uint8_t> output) const;
    void write_bytes(std::uint32_t address, std::span<const std::uint8_t> input);

    [[nodiscard]] bool readable(std::uint32_t address, std::uint32_t size) const noexcept;
    [[nodiscard]] bool writable(std::uint32_t address, std::uint32_t size) const noexcept;

    // Pour le code recompilé : adresse de chaque page chez l'hôte, nulle si le
    // programme n'y a pas droit.
    [[nodiscard]] const void* readable_pages() const noexcept { return pages_->read.data(); }
    [[nodiscard]] const void* writable_pages() const noexcept { return pages_->write.data(); }

private:
    static_assert(std::endian::native == std::endian::little, "la 3DS et l'hôte rangent les octets dans le même ordre");

    // Une table par droit : un accès permis ne coûte qu'une lecture de pointeur.
    using Table = std::array<std::uint8_t*, end / page_size>;
    struct Pages {
        Table read{};
        Table write{};
        Table execute{};
    };

    [[nodiscard]] static std::uint8_t* find(const Table& table, std::uint32_t address) noexcept {
        return address < end ? table[address / page_size] : nullptr;
    }
    template <class T>
    [[nodiscard]] static T access(const Table& table, std::uint32_t address, Access wanted) {
        static_assert(std::is_unsigned_v<T>);
        T value;
        const auto offset = address % page_size;
        if (const auto* page = find(table, address); page != nullptr && offset <= page_size - sizeof(T)) [[likely]] {
            std::memcpy(&value, page + offset, sizeof(T));
            return value;
        }
        copy_out(table, address, {reinterpret_cast<std::uint8_t*>(&value), sizeof(T)}, wanted);
        return value;
    }
    static void copy_out(const Table& table, std::uint32_t address, std::span<std::uint8_t> output, Access wanted);
    [[nodiscard]] static bool covers(const Table& table, std::uint32_t address, std::uint32_t size) noexcept;

    std::unique_ptr<Pages> pages_ = std::make_unique<Pages>();
};

} // namespace ravenemu::n3ds
