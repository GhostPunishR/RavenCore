#pragma once

#include <array>
#include <cstdint>

// Puce radio RF9008 du DS d'origine, type 2 du firmware (GBATEK, « DS Wifi RF
// Chip » et « DS Wifi RF9008 Registers ») : 32 registres de 18 bits. Une
// écriture dans le registre 1Fh remet la puce à son état de mise sous
// tension.
namespace ravenemu::nds::wifi {

class RfChip {
public:
    static constexpr std::uint32_t data_mask = 0x3'ffffU;

    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(registers_);
    }

    [[nodiscard]] std::uint32_t read(unsigned index) const noexcept { return registers_[index & 0x1fU]; }
    void write(unsigned index, std::uint32_t value) noexcept {
        index &= 0x1fU;
        if (index == 0x1f) registers_ = power_on;
        else registers_[index] = value & data_mask;
    }

private:
    static constexpr std::array<std::uint32_t, 32> power_on = [] {
        std::array<std::uint32_t, 32> values{};
        values[0x00] = 0x00007;
        values[0x01] = 0x09003;
        values[0x02] = 0x00022;
        values[0x03] = 0x1ff78;
        values[0x04] = 0x09003;
        values[0x05] = 0x01780;
        values[0x07] = 0x14578;
        values[0x08] = 0x1e742;
        values[0x09] = 0x00120;
        values[0x1b] = 0x0000f;
        values[0x1f] = 0x00001;
        return values;
    }();

    std::array<std::uint32_t, 32> registers_ = power_on;
};

} // namespace ravenemu::nds::wifi
