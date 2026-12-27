#pragma once

#include "cartridge/rom.hpp"
#include "cartridge/save_memory.hpp"
#include "disk/disk_drive.hpp"
#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/rdram.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// PI (0x04600000) : le bus de la cartouche. Le jeu y copie ses données par DMA,
// depuis la ROM ou dans les deux sens avec la puce de sauvegarde et le lecteur
// 64DD. Il peut aussi y lire et y écrire directement, par mots de 32 bits.
namespace ravenemu::n64 {

class PeripheralInterface {
public:
    // `drive` et `firmware`, la mémoire morte du lecteur, sont nuls sans 64DD.
    PeripheralInterface(const Rom& rom, SaveMemory& save, DiskDrive* drive, const Rom* firmware, Rdram& rdram, MipsInterface& interrupts, Scheduler& scheduler) noexcept;

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    // Accès directs du processeur à la cartouche. Le bus ne fait que des
    // transferts de 16 bits, à partir de l'adresse paire demandée.
    [[nodiscard]] std::uint32_t read_bus(std::uint32_t address) noexcept;
    void write_bus(std::uint32_t address, std::uint32_t value) noexcept;

    void finish_dma() noexcept;
    void finish_write() noexcept { write_pending_ = false; }

    template <class Archive>
    void serialize(Archive& archive) {
        for (auto& domain : domains_) {
            archive(domain.latency, domain.pulse, domain.page, domain.release);
            archive.require(domain.page <= 0x0F && domain.release <= 0x03);
        }
        archive(rdram_address_, cartridge_address_, written_word_, dma_busy_, write_pending_);
    }

private:
    // Réglages d'une zone d'adresses, en cycles du RCP, moins un.
    struct Domain {
        std::uint8_t latency = 0xFF;
        std::uint8_t pulse = 0xFF;
        std::uint8_t page = 0x0F;
        std::uint8_t release = 0x03;
    };

    [[nodiscard]] static std::size_t domain_of(std::uint32_t address) noexcept;
    // Remplit `target` de ce que rend l'appareil à cette adresse paire.
    void read_device(std::uint32_t address, std::span<std::uint8_t> target) noexcept;
    [[nodiscard]] bool drive_answers(std::uint32_t address) const noexcept { return drive_ && DiskDrive::answers(address); }
    [[nodiscard]] Cycles duration(std::uint32_t address, std::uint32_t length) const noexcept;
    void copy_to_rdram(std::uint32_t length) noexcept;
    void copy_to_cartridge(std::uint32_t length) noexcept;
    void write_domain(std::uint32_t address, std::uint32_t value) noexcept;

    const Rom& rom_;
    SaveMemory& save_;
    DiskDrive* drive_;
    const Rom* firmware_;
    Rdram& rdram_;
    MipsInterface& interrupts_;
    Scheduler& scheduler_;

    std::array<Domain, 2> domains_{};
    std::uint32_t rdram_address_ = 0;
    std::uint32_t cartridge_address_ = 0;
    std::uint32_t written_word_ = 0;
    bool dma_busy_ = false;
    bool write_pending_ = false;
};

} // namespace ravenemu::n64
