#pragma once

#include "disk/buffer_manager.hpp"
#include "disk/disk.hpp"
#include "disk/drive_clock.hpp"
#include "interrupts/interrupt_pins.hpp"
#include "machine/scheduler.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

// Le lecteur 64DD (0x05000000), un disque dedans. Ses registres n'ont que leur
// moitié haute ; elle est gardée ici sur 16 bits. Un jeu y pose une commande,
// attend l'interruption qui en annonce la fin, puis confie la lecture ou
// l'écriture de la piste au Buffer Manager.
//
// Le moteur ne s'arrête que sur commande : le repos automatique, que les jeux
// règlent en secondes, ne changerait que l'attente.
namespace ravenemu::n64 {

class DiskDrive {
public:
    DiskDrive(std::shared_ptr<Disk> disk, InterruptPins& pins, Scheduler& scheduler, const WallClock& clock);

    [[nodiscard]] static constexpr bool answers(std::uint32_t address) noexcept { return address >= base && address < base + mapped_size; }
    // Accès du processeur, par mots de 32 bits.
    [[nodiscard]] std::uint32_t read_word(std::uint32_t address) noexcept;
    void write_word(std::uint32_t address, std::uint32_t value) noexcept;
    // Accès par DMA, aux tampons surtout.
    void read(std::uint32_t address, std::span<std::uint8_t> target) noexcept;
    void write(std::uint32_t address, std::span<const std::uint8_t> source) noexcept;

    void finish_command() noexcept;
    void reach_sector() noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(pending_, busy_, command_, data_, position_.head, position_.track, track_locked_, seeking_to_write_, disk_type_);
        archive(command_interrupt_, reset_state_, disk_changed_, motor_stopped_, head_retracted_, write_protected_, failures_);
        archive(sequencer_, sequencer_memory_, transfer_, clock_);
        archive.require(position_.head < DiskGeometry::head_count && position_.track < DiskGeometry::track_count);
        archive.require(busy_ == scheduler_.pending(Event::disk_command));
    }

private:
    static constexpr std::uint32_t base = 0x05000000;
    static constexpr std::uint32_t sector_buffer = 0x400;
    static constexpr std::uint32_t registers = 0x500;
    static constexpr std::uint32_t sequencer_memory = 0x580;
    static constexpr std::uint32_t mapped_size = 0x5C0;

    [[nodiscard]] std::uint16_t read_register(std::uint32_t offset) const noexcept;
    void write_register(std::uint32_t offset, std::uint16_t value) noexcept;
    [[nodiscard]] std::uint16_t status() const noexcept;
    void update_interrupt() noexcept;

    void power_on() noexcept;
    void begin_command(std::uint16_t command) noexcept;
    [[nodiscard]] Cycles command_time() const noexcept;
    void execute() noexcept;
    void seek(bool to_write) noexcept;
    void set_mechanism(bool motor, bool head) noexcept;

    std::shared_ptr<Disk> disk_;
    InterruptPins& pins_;
    Scheduler& scheduler_;
    BufferManager transfer_;
    DriveClock clock_;

    bool pending_ = false; // une commande, et non une remise à zéro, est en cours
    bool busy_ = false;
    std::uint16_t command_ = 0;
    std::uint16_t data_ = 0;
    TrackPosition position_;
    bool track_locked_ = false;
    bool seeking_to_write_ = false; // la tête est en place pour écrire
    std::uint8_t disk_type_ = 0;    // celui que le jeu a déclaré
    bool command_interrupt_ = false;
    bool reset_state_ = true;
    bool disk_changed_ = true;
    bool motor_stopped_ = true;
    bool head_retracted_ = true;
    bool write_protected_ = false;
    std::uint16_t failures_ = 0; // causes d'échec, comme les rend la commande 0x0C
    std::uint16_t sequencer_ = 0;
    // Le programme du séquenceur, que le jeu dépose avant chaque transfert. Le
    // Buffer Manager émulé n'en a pas besoin.
    std::array<std::uint8_t, mapped_size - sequencer_memory> sequencer_memory_{};
};

} // namespace ravenemu::n64
