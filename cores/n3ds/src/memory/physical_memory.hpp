#pragma once

#include <cstdint>
#include <cstdlib>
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

class PhysicalMemory {
public:
    // Octets d'une plage, ou une plage vide si elle sort d'une même mémoire.
    [[nodiscard]] std::span<std::uint8_t> range(std::uint32_t address, std::uint32_t size) noexcept {
        for (const auto& [begin, whole, bytes] : {Area{vram_begin, vram_size, vram_.get()},
                                                  Area{fcram_begin, fcram_size, fcram_.get()},
                                                  Area{dsp_memory_begin, dsp_memory_size, dsp_.get()}})
            if (address >= begin && address - begin <= whole && size <= whole - (address - begin))
                return {bytes + (address - begin), size};
        return {};
    }

    [[nodiscard]] std::span<std::uint8_t> fcram() noexcept { return {fcram_.get(), fcram_size}; }
    [[nodiscard]] std::span<std::uint8_t> vram() noexcept { return {vram_.get(), vram_size}; }
    [[nodiscard]] std::span<std::uint8_t> dsp() noexcept { return {dsp_.get(), dsp_memory_size}; }

private:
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
