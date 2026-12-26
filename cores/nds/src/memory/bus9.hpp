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

// Bus de l'ARM9 (GBATEK, « NDS9 Memory Map ») : TCM, RAM principale, WRAM,
// E/S, palettes, VRAM, OAM, slot GBA et BIOS. Il compte en cycles de l'ARM9.
namespace ravenemu::nds {

class Bus9 {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(last_region_, last_address_, last_width_);
        archive.require(last_region_ <= Region::none);
    }
    explicit Bus9(Hardware& hardware) : hw_(hardware), bios_(bios_image(arm9_bios_code, arm9_bios_size)) {}

    std::uint32_t code32(std::uint32_t address) {
        const auto offset = code_.offset(address);
        if (offset >= code_.size) return fetch_elsewhere(address, 4);
        hw_.arm9_cycles += code_.costs.word;
        return load<4>(code_.at + offset);
    }
    std::uint32_t code16(std::uint32_t address) {
        const auto offset = code_.offset(address);
        if (offset >= code_.size) return fetch_elsewhere(address, 2);
        hw_.arm9_cycles += code_.costs.half;
        return load<2>(code_.at + offset);
    }
    std::uint32_t read8(std::uint32_t address) { return read<1>(address); }
    std::uint32_t read16(std::uint32_t address) { return read<2>(address); }
    std::uint32_t read32(std::uint32_t address) { return read<4>(address); }
    void write8(std::uint32_t address, std::uint32_t value) { write<1>(address, value); }
    void write16(std::uint32_t address, std::uint32_t value) { write<2>(address, value); }
    void write32(std::uint32_t address, std::uint32_t value) { write<4>(address, value); }
    // `count` mots consécutifs de la DTCM ou de la RAM principale, leur temps
    // d'accès compté comme mot par mot ; vide ailleurs.
    WordBlock read_block(std::uint32_t address, unsigned count) noexcept {
        auto& cp = hw_.cp15;
        const auto last = address + (count - 1) * 4;
        if (cp.reads_itcm(address) || last < address) return {};
        return block(address, last, count, cp.reads_dtcm(address), cp.reads_dtcm(last), (cp.control() & Cp15::data_cache) != 0);
    }
    WordBlock write_block(std::uint32_t address, unsigned count) noexcept {
        auto& cp = hw_.cp15;
        const auto last = address + (count - 1) * 4;
        if (cp.in_itcm(address) || last < address) return {};
        return block(address, last, count, cp.in_dtcm(address), cp.in_dtcm(last), false);
    }
    void internal(int cycles) noexcept { hw_.arm9_cycles += static_cast<Cycles>(cycles); }

    std::optional<std::uint32_t> coprocessor_read(arm::CoprocessorAccess access) const noexcept {
        if (access.coprocessor != 15) return std::nullopt;
        return hw_.cp15.read(access);
    }
    bool coprocessor_write(arm::CoprocessorAccess access, std::uint32_t value) noexcept {
        if (access.coprocessor != 15) return false;
        if (hw_.cp15.write(access, value)) hw_.halt_arm9();
        cp15_changed = true;
        end_slice();
        code_.close();
        return true;
    }
    bool software_interrupt(std::uint32_t comment, bool thumb) {
        return swi.call != nullptr && swi.call(swi.context, comment, thumb);
    }
    // Rechargement du pipeline : deux mots en ARM ; en Thumb, les deux
    // demi-mots viennent d'une seule lecture de 32 bits.
    void refill(std::uint32_t address, bool thumb) {
        if (code_.offset(address) >= code_.size) refill_elsewhere(address, thumb);
        else hw_.arm9_cycles += thumb ? code_.costs.word : code_.costs.word * 2;
    }
    void end_slice() noexcept { hw_.arm9_limit = 0; }
    // Referme le bloc de code : la carte mémoire a pu changer.
    void close_code() noexcept { code_.close(); }

    // Lecture sans coût ni effet sur les E/S, pour l'hôte (tests, débogage).
    [[nodiscard]] std::uint32_t peek(std::uint32_t address, unsigned width);

    // Accès de la DMA : par le bus, sans les TCM (GBATEK, « DS DMA Transfers »).
    std::uint32_t dma_read16(std::uint32_t address) { return dma_read<2>(address); }
    std::uint32_t dma_read32(std::uint32_t address) { return dma_read<4>(address); }
    void dma_write16(std::uint32_t address, std::uint32_t value) { dma_write<2>(address, value); }
    void dma_write32(std::uint32_t address, std::uint32_t value) { dma_write<4>(address, value); }
    // DMA de géométrie (mode 7) : tant que le FIFO est à moins de la moitié,
    // un canal actif y envoie jusqu'à 112 mots (GBATEK, « GXFIFO Access via
    // DMA »). Les écritures de la DMA n'en relancent pas d'autre.
    void feed_geometry() {
        if (feeding_geometry_) return;
        feeding_geometry_ = true;
        for (unsigned round = 0; round < 8 && hw_.geometry.wants_dma(); ++round) {
            auto fed = false;
            for (unsigned index = 0; index < 4 && !fed; ++index) {
                auto& channel = hw_.dma9[index];
                if (!channel.enabled() || dma_timing(channel.control, true, index) != DmaTiming::geometry_fifo) continue;
                run_dma(*this, channel, index, true, hw_.irq9, 112);
                fed = true;
            }
            if (!fed) break;
        }
        feeding_geometry_ = false;
        hw_.geometry_changed();
    }

    // Lance les canaux actifs qui attendent ce départ.
    void trigger_dma(DmaTiming timing) {
        for (unsigned index = 0; index < 4; ++index) {
            auto& channel = hw_.dma9[index];
            if (channel.enabled() && dma_timing(channel.control, true, index) == timing)
                run_dma(*this, channel, index, true, hw_.irq9);
        }
    }

    SwiHook swi;
    InstructionHook instruction;
    // Levé à chaque écriture dans CP15 : la machine en recopie les réglages
    // (vecteurs, changement d'état par LDR PC) dans le CPU.
    bool cp15_changed{};

private:
    // Temps de lecture du code. Un demi-mot Thumb coûte la moitié du mot lu par
    // l'ARM9.
    struct CodeCosts {
        Cycles word{};
        Cycles half{};
    };

    // GXFIFO et les ports des commandes : la cible habituelle de la DMA de géométrie.
    static constexpr std::uint32_t geometry_ports = 0x0400'0400U;
    static constexpr std::uint32_t geometry_ports_size = 0x200;

    static constexpr bool in_main_ram(std::uint32_t address) noexcept { return (address >> 24U) == 0x02U; }

    std::uint8_t* locate(std::uint32_t address, bool write, bool code, Region& region) noexcept;
    [[nodiscard]] CodeCosts code_costs(Region region) const noexcept;
    void open_code(std::uint32_t address) noexcept;
    std::uint32_t fetch_elsewhere(std::uint32_t address, unsigned width);
    void refill_elsewhere(std::uint32_t address, bool thumb);

    void charge(Region region, std::uint32_t address, unsigned width, int cost) noexcept {
        hw_.arm9_cycles += static_cast<Cycles>(cost);
        last_region_ = region;
        last_address_ = address;
        last_width_ = width;
    }
    void charge_data(Region region, std::uint32_t address, unsigned width, bool write) noexcept {
        // Lecture par le cache : un cycle, sans regarder l'accès précédent.
        if (!write && region == Region::main_ram && (hw_.cp15.control() & Cp15::data_cache) != 0) return charge(region, address, width, 1);
        const auto sequential = region == last_region_ && address == last_address_ + last_width_;
        charge(region, address, width, arm9_data_costs(region).cost(sequential, width));
    }

    // Une DTCM fait au moins 4 Kio : quand elle ne contient ni le premier ni le
    // dernier mot d'un bloc, elle n'en contient aucun.
    WordBlock block(std::uint32_t address, std::uint32_t last, unsigned count, bool starts_in_dtcm, bool ends_in_dtcm,
                    bool cached) noexcept {
        if (starts_in_dtcm != ends_in_dtcm) return {};
        const auto size = starts_in_dtcm ? Cp15::dtcm_size : Memory::main_ram_size;
        auto* const at = starts_in_dtcm ? hw_.cp15.dtcm(address) : hw_.memory.main(address);
        if (starts_in_dtcm) {
            if (((address - hw_.cp15.dtcm_base()) & (size - 1U)) + count * 4 > size) return {};
            charge(Region::tcm, last, 4, static_cast<int>(count));
            return WordBlock{at};
        }
        if (!in_main_ram(address) || (address & (size - 1U)) + count * 4 > size) return {};
        constexpr auto costs = arm9_data_costs(Region::main_ram);
        const auto sequential = last_region_ == Region::main_ram && address == last_address_ + last_width_;
        charge(Region::main_ram, last, 4,
               cached ? static_cast<int>(count) : costs.cost(sequential, 4) + static_cast<int>(count - 1) * costs.cost(true, 4));
        return WordBlock{at};
    }

    // Accès aux données. Presque tous visent la DTCM ou la RAM principale : ils
    // ont ici leur chemin direct, les autres passent par `locate`.
    template <unsigned Width>
    std::uint32_t read(std::uint32_t address) {
        auto& cp = hw_.cp15;
        if (!cp.reads_itcm(address)) {
            if (cp.reads_dtcm(address)) {
                charge(Region::tcm, address, Width, 1);
                return load<Width>(cp.dtcm(address));
            }
            if (in_main_ram(address)) return read_main_ram<Width>(address);
        }
        return read_elsewhere(address, Width);
    }
    template <unsigned Width>
    void write(std::uint32_t address, std::uint32_t value) {
        auto& cp = hw_.cp15;
        if (!cp.in_itcm(address)) {
            if (cp.in_dtcm(address)) {
                charge(Region::tcm, address, Width, 1);
                return store<Width>(cp.dtcm(address), value);
            }
            if (in_main_ram(address)) return write_main_ram<Width>(address, value);
        }
        write_elsewhere(address, value, Width);
    }
    template <unsigned Width>
    std::uint32_t read_main_ram(std::uint32_t address) {
        charge_data(Region::main_ram, address, Width, false);
        return load<Width>(hw_.memory.main(address));
    }
    template <unsigned Width>
    void write_main_ram(std::uint32_t address, std::uint32_t value) {
        charge_data(Region::main_ram, address, Width, true);
        store<Width>(hw_.memory.main(address), value);
    }
    std::uint32_t read_elsewhere(std::uint32_t address, unsigned width);
    void write_elsewhere(std::uint32_t address, std::uint32_t value, unsigned width);

    template <unsigned Width>
    std::uint32_t dma_read(std::uint32_t address) {
        if (in_main_ram(address)) return read_main_ram<Width>(address);
        dma_ = true;
        const auto value = read_elsewhere(address, Width);
        dma_ = false;
        return value;
    }
    template <unsigned Width>
    void dma_write(std::uint32_t address, std::uint32_t value) {
        if (in_main_ram(address)) return write_main_ram<Width>(address, value);
        if (Width == 4 && address - geometry_ports < geometry_ports_size) {
            charge_data(Region::io, address, Width, true);
            return write_geometry(address - geometry_ports, value, 0xffff'ffffU);
        }
        dma_ = true;
        write_elsewhere(address, value, Width);
        dma_ = false;
    }

    std::uint32_t other_read(std::uint32_t address, unsigned width, Region region);
    void vram_write(std::uint32_t address, std::uint32_t value, unsigned width);
    std::uint32_t io_word(std::uint32_t address);
    void io_write(std::uint32_t address, std::uint32_t value, unsigned width);
    void io_write_word(std::uint32_t address, std::uint32_t value, std::uint32_t mask);
    void write_geometry(std::uint32_t offset, std::uint32_t value, std::uint32_t mask);

    Hardware& hw_;
    std::vector<std::uint8_t> bios_;
    CodeWindow<CodeCosts> code_;
    bool dma_{};
    bool feeding_geometry_{};
    Region last_region_{Region::none};
    std::uint32_t last_address_{};
    unsigned last_width_{};
};

} // namespace ravenemu::nds
