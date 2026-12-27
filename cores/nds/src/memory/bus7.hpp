#pragma once

#include "arm/cpu.hpp"
#include "bios/bios_image.hpp"
#include "machine/hardware.hpp"
#include "memory/bus_hooks.hpp"
#include "memory/code_window.hpp"
#include "memory/memory_timing.hpp"

#include <cstdint>
#include <optional>
#include <vector>

// Bus de l'ARM7 (GBATEK, « NDS7 Memory Map ») : BIOS, RAM principale, WRAM
// partagée et propre, E/S dont la Wi-Fi, VRAM qui lui est donnée (banques C
// et D), slot GBA. Il compte en cycles système.
namespace ravenemu::nds {

class Bus7 {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(code_, data_);
    }
    explicit Bus7(Hardware& hardware) : hw_(hardware), bios_(bios_image(arm7_bios_code, arm7_bios_size)) {}

    std::uint32_t code16(std::uint32_t address) { return fetch<2>(address); }
    std::uint32_t code32(std::uint32_t address) { return fetch<4>(address); }
    std::uint32_t read8(std::uint32_t address) { return read<1>(address); }
    std::uint32_t read16(std::uint32_t address) { return read<2>(address); }
    std::uint32_t read32(std::uint32_t address) { return read<4>(address); }
    void write8(std::uint32_t address, std::uint32_t value) { write<1>(address, value); }
    void write16(std::uint32_t address, std::uint32_t value) { write<2>(address, value); }
    void write32(std::uint32_t address, std::uint32_t value) { write<4>(address, value); }
    void internal(int cycles) noexcept { hw_.arm7_cycles += static_cast<Cycles>(cycles); }

    // L'ARM7 n'a pas de coprocesseur : MRC et MCR sont indéfinies.
    static std::optional<std::uint32_t> coprocessor_read(arm::CoprocessorAccess) noexcept { return std::nullopt; }
    static bool coprocessor_write(arm::CoprocessorAccess, std::uint32_t) noexcept { return false; }
    bool software_interrupt(std::uint32_t comment, bool thumb) {
        return swi.call != nullptr && swi.call(swi.context, comment, thumb);
    }
    // Rechargement du pipeline : N à la cible, puis S ; la lecture suivante, à
    // la cible, compte alors comme séquentielle.
    void refill(std::uint32_t address, bool thumb) {
        if (window_.offset(address) >= window_.size) return refill_elsewhere(address, thumb);
        charge_refill(window_.region, window_.costs, address, thumb ? 2U : 4U);
    }
    void end_slice() noexcept { hw_.arm7_limit = 0; }
    // Referme le bloc de code : la carte mémoire a pu changer.
    void close_code() noexcept { window_.close(); }

    [[nodiscard]] std::uint32_t peek(std::uint32_t address, unsigned width);
    // Écriture sans temps d'accès, là où `peek` lit (RAM principale, WRAM) :
    // la capture du son.
    void poke(std::uint32_t address, std::uint32_t value, unsigned width);

    std::uint32_t dma_read16(std::uint32_t address) { return read<2>(address); }
    std::uint32_t dma_read32(std::uint32_t address) { return read<4>(address); }
    void dma_write16(std::uint32_t address, std::uint32_t value) { write<2>(address, value); }
    void dma_write32(std::uint32_t address, std::uint32_t value) { write<4>(address, value); }
    void trigger_dma(DmaTiming timing) {
        for (unsigned index = 0; index < 4; ++index) {
            auto& channel = hw_.dma7[index];
            if (channel.enabled() && dma_timing(channel.control, false, index) == timing)
                run_dma(*this, channel, index, false, hw_.irq7);
        }
    }

    SwiHook swi;
    InstructionHook instruction;

private:
    struct Sequence {
        // État instantané (ravenemu/state_archive.hpp).
        template <class Archive>
        void serialize(Archive& archive) {
            archive(region, address, width);
            archive.require(region <= Region::none);
        }
        Region region{Region::none};
        std::uint32_t address{};
        unsigned width{};

        bool follows(Region next, std::uint32_t at) const noexcept { return next == region && at == address + width; }
    };

    std::uint8_t* locate(std::uint32_t address, bool write, Region& region) noexcept;
    void open_code(std::uint32_t address) noexcept;
    std::uint32_t fetch_elsewhere(std::uint32_t address, unsigned width);
    void refill_elsewhere(std::uint32_t address, bool thumb);
    std::uint32_t read_elsewhere(std::uint32_t address, unsigned width);
    void write_elsewhere(std::uint32_t address, std::uint32_t value, unsigned width);

    void charge_refill(Region region, const AccessCosts& costs, std::uint32_t address, unsigned width) noexcept {
        hw_.arm7_cycles += static_cast<Cycles>(costs.cost(false, width) + costs.cost(true, width));
        code_ = {region, address - width, width};
    }
    void charge_code(Region region, const AccessCosts& costs, std::uint32_t address, unsigned width) noexcept {
        hw_.arm7_cycles += static_cast<Cycles>(costs.cost(code_.follows(region, address), width));
        code_ = {region, address, width};
    }
    void charge_data(Region region, std::uint32_t address, unsigned width) noexcept {
        hw_.arm7_cycles += static_cast<Cycles>(arm7_data_costs(region).cost(data_.follows(region, address), width));
        data_ = {region, address, width};
    }

    template <unsigned Width>
    std::uint32_t fetch(std::uint32_t address) {
        const auto offset = window_.offset(address);
        if (offset >= window_.size) return fetch_elsewhere(address, Width);
        charge_code(window_.region, window_.costs, address, Width);
        return load<Width>(window_.at + offset);
    }
    // Accès aux données. Presque tous visent la WRAM ou la RAM principale : ils
    // ont ici leur chemin direct, les autres passent par `locate`.
    template <unsigned Width>
    std::uint32_t read(std::uint32_t address) {
        if ((address >> 24U) == 0x03U) {
            charge_data(Region::wram, address, Width);
            return load<Width>(hw_.memory.wram7(address));
        }
        if ((address >> 24U) == 0x02U) {
            charge_data(Region::main_ram, address, Width);
            return load<Width>(hw_.memory.main(address));
        }
        return read_elsewhere(address, Width);
    }
    template <unsigned Width>
    void write(std::uint32_t address, std::uint32_t value) {
        if ((address >> 24U) == 0x03U) {
            charge_data(Region::wram, address, Width);
            return store<Width>(hw_.memory.wram7(address), value);
        }
        if ((address >> 24U) == 0x02U) {
            charge_data(Region::main_ram, address, Width);
            return store<Width>(hw_.memory.main(address), value);
        }
        write_elsewhere(address, value, Width);
    }

    std::uint32_t other_read(std::uint32_t address, unsigned width, Region region);
    std::uint32_t io_word(std::uint32_t address);
    void io_write(std::uint32_t address, std::uint32_t value, unsigned width);
    void io_write_word(std::uint32_t address, std::uint32_t value, std::uint32_t mask);
    std::uint32_t wifi_read(std::uint32_t address, unsigned width);
    void wifi_write(std::uint32_t address, std::uint32_t value, unsigned width);

    Hardware& hw_;
    std::vector<std::uint8_t> bios_;
    CodeWindow<AccessCosts> window_;
    Sequence code_;
    Sequence data_;
};

} // namespace ravenemu::nds
