#pragma once

#include "memory/page.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <span>

// Mémoires d'une Nintendo 3DS vues par leurs adresses physiques, celles que le
// processeur graphique emploie (GBATEK, « 3DS Memory and I/O Map »).
namespace ravenemu::n3ds {

inline constexpr std::uint32_t vram_begin = 0x1800'0000;
inline constexpr std::uint32_t vram_size = 6U << 20U;
inline constexpr std::uint32_t dsp_memory_begin = 0x1ff0'0000;
inline constexpr std::uint32_t dsp_memory_size = 512U << 10U;
inline constexpr std::uint32_t fcram_begin = 0x2000'0000;
inline constexpr std::uint32_t fcram_size = 128U << 20U;

// Adresse d'une page entière de l'une de ces mémoires.
[[nodiscard]] constexpr bool is_physical_page(std::uint32_t address) noexcept {
    return address % page_size == 0 &&
           (address - fcram_begin < fcram_size || address - vram_begin < vram_size || address - dsp_memory_begin < dsp_memory_size);
}

class PhysicalMemory {
public:
    // Par groupes de huit pages : un bit pour chacune, puis celles qui ne sont pas à zéro.
    template <class Archive>
    void serialize(Archive& archive) {
        constexpr std::uint32_t group = 8 * page_size;
        for (const auto memory : {fcram(), vram(), dsp()})
            for (std::size_t begin = 0; begin < memory.size(); begin += group) {
                const auto page = [&](unsigned index) { return memory.subspan(begin + index * std::size_t{page_size}, page_size); };
                std::uint8_t written = 0;
                if constexpr (!Archive::loading)
                    for (unsigned index = 0; index < 8; ++index) written = static_cast<std::uint8_t>(written | (blank(page(index)) ? 0U : 1U << index));
                archive(written);
                for (unsigned index = 0; index < 8; ++index) {
                    if ((std::uint32_t{written} >> index & 1U) != 0) archive.bytes(page(index));
                    else if constexpr (Archive::loading) erase(page(index));
                }
            }
    }
    // Octets d'une plage, ou une plage vide si elle sort d'une même mémoire.
    [[nodiscard]] std::span<std::uint8_t> range(std::uint32_t address, std::uint32_t size) noexcept {
        for (const auto& [begin, whole, bytes] : {Area{vram_begin, vram_size, vram_.get()},
                                                  Area{fcram_begin, fcram_size, fcram_.get()},
                                                  Area{dsp_memory_begin, dsp_memory_size, dsp_.get()}})
            if (address >= begin && address - begin <= whole && size <= whole - (address - begin))
                return {bytes + (address - begin), size};
        return {};
    }

    // Notre FCRAM passe, avec son contenu, dans les octets de celle de `previous`,
    // dont l'adresse chez l'hôte se garde ainsi. `previous` perd son contenu.
    void take_fcram_of(PhysicalMemory& previous) noexcept {
        for (std::size_t begin = 0; begin < fcram_size; begin += page_size) {
            const auto page = fcram().subspan(begin, page_size);
            const auto target = previous.fcram().subspan(begin, page_size);
            if (blank(page)) erase(target);
            else std::memcpy(target.data(), page.data(), page_size);
        }
        fcram_.swap(previous.fcram_);
    }

    [[nodiscard]] std::span<std::uint8_t> fcram() noexcept { return {fcram_.get(), fcram_size}; }
    [[nodiscard]] std::span<std::uint8_t> vram() noexcept { return {vram_.get(), vram_size}; }
    [[nodiscard]] std::span<std::uint8_t> dsp() noexcept { return {dsp_.get(), dsp_memory_size}; }

private:
    [[nodiscard]] static bool blank(std::span<const std::uint8_t> page) noexcept {
        return page[0] == 0 && std::memcmp(page.data(), page.data() + 1, page.size() - 1) == 0;
    }
    // Écrire dans une page déjà à zéro la prendrait à l'hôte pour rien.
    static void erase(std::span<std::uint8_t> page) noexcept {
        if (!blank(page)) std::memset(page.data(), 0, page.size());
    }
    struct Area {
        std::uint32_t begin;
        std::uint32_t size;
        std::uint8_t* bytes;
    };
    struct Free {
        void operator()(std::uint8_t* bytes) const noexcept { std::free(bytes); }
    };
    using Bytes = std::unique_ptr<std::uint8_t[], Free>;
    // À zéro sans la parcourir : l'hôte ne donne ses pages qu'au premier accès.
    static Bytes zeroed(std::size_t size) {
        auto* bytes = static_cast<std::uint8_t*>(std::calloc(size, 1));
        if (bytes == nullptr) throw std::bad_alloc();
        return Bytes{bytes};
    }

    Bytes fcram_ = zeroed(fcram_size);
    Bytes vram_ = zeroed(vram_size);
    Bytes dsp_ = zeroed(dsp_memory_size);
};

} // namespace ravenemu::n3ds
