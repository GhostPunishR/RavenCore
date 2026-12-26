#pragma once

#include <array>
#include <cstdint>

// DP (0x04100000 et 0x04200000) : les registres du RDP, le processeur de dessin.
// Le dessin lui-même n'est pas encore émulé : les adresses d'une liste de
// commandes se relisent, mais la liste n'est pas exécutée.
namespace ravenemu::n64 {

class DisplayProcessor {
public:
    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept {
        switch (address & 0x1CU) {
        case 0x00: return start_;
        case 0x04: return end_;
        case 0x08: return current_;
        case 0x0C: return status_ | ready;
        default: return 0;
        }
    }

    void write(std::uint32_t address, std::uint32_t value) noexcept {
        switch (address & 0x1CU) {
        case 0x00: start_ = value & address_mask; break;
        case 0x04: end_ = current_ = value & address_mask; break;
        case 0x0C: write_status(value); break;
        default: break;
        }
    }

    [[nodiscard]] std::uint32_t read_span(std::uint32_t address) const noexcept { return span_[(address >> 2U) & 3U]; }
    void write_span(std::uint32_t address, std::uint32_t value) noexcept { span_[(address >> 2U) & 3U] = value; }

private:
    static constexpr std::uint32_t address_mask = 0x00FFFFF8;
    static constexpr std::uint32_t ready = 0x80;

    void write_status(std::uint32_t value) noexcept {
        // Trois drapeaux, chacun avec un bit pour le baisser et un pour le
        // lever : commandes prises en DMEM, gel, vidage.
        for (unsigned flag = 0; flag < 3; ++flag) {
            if (((value >> (flag * 2U)) & 1U) != 0) status_ &= ~(1U << flag);
            if (((value >> (flag * 2U + 1U)) & 1U) != 0) status_ |= 1U << flag;
        }
    }

    std::uint32_t start_ = 0;
    std::uint32_t end_ = 0;
    std::uint32_t current_ = 0;
    std::uint32_t status_ = 0;
    std::array<std::uint32_t, 4> span_{};
};

} // namespace ravenemu::n64
