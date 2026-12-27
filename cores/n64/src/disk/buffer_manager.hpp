#pragma once

#include "disk/disk.hpp"
#include "machine/scheduler.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Le « Buffer Manager » du lecteur 64DD : il fait passer les secteurs, un par
// un, entre le disque et un petit tampon que le jeu lit ou remplit par DMA. Une
// interruption annonce chacun ; le jeu lance un transfert d'un ou deux blocs de
// la piste, qui s'arrête de lui-même.
namespace ravenemu::n64 {

struct TrackPosition {
    std::uint8_t head = 0;
    std::uint16_t track = 0;
};

class BufferManager {
public:
    // Bits de commande (moitié haute de BM_CTL). L'octet bas est le premier secteur.
    static constexpr std::uint16_t start = 0x8000;
    static constexpr std::uint16_t read_mode = 0x4000;
    static constexpr std::uint16_t mask_interrupt = 0x2000;
    static constexpr std::uint16_t reset = 0x1000;
    static constexpr std::uint16_t two_blocks = 0x0200;

    static constexpr std::size_t c2_buffer_size = 0x400;     // les quatre secteurs de correction
    static constexpr std::size_t sector_buffer_size = 0x100;

    static constexpr std::size_t sectors_per_block = 90; // données, correction, et un secteur vide
    // La vitesse du disque n'est pas publiée ; à 25 tours par seconde, la piste la
    // plus longue passe au débit annoncé, un million d'octets par seconde.
    static constexpr Cycles sector_time = cpu_frequency / 25 / (sectors_per_block * DiskGeometry::blocks_per_track);

    BufferManager(Disk& disk, Scheduler& scheduler) noexcept : disk_(disk), scheduler_(scheduler) {}

    // `writable` : la tête est venue pour écrire, et le lecteur l'a accepté.
    void control(std::uint16_t value, TrackPosition position, bool writable) noexcept;
    void stop() noexcept;
    // La tête arrive au secteur suivant.
    void reach_sector() noexcept;

    [[nodiscard]] std::uint16_t status() const noexcept;
    [[nodiscard]] std::uint8_t current_sector() const noexcept;
    [[nodiscard]] bool interrupt() const noexcept { return interrupt_; }
    [[nodiscard]] bool interrupt_visible() const noexcept { return interrupt_ && (control_ & mask_interrupt) == 0; }
    void acknowledge() noexcept { interrupt_ = false; }
    [[nodiscard]] bool data_request() const noexcept { return data_request_; }
    [[nodiscard]] bool c2_request() const noexcept { return c2_request_; }

    // Taille des secteurs qu'attend le jeu, moins un.
    void set_sector_byte(std::uint8_t last) noexcept { last_byte_ = last; }
    [[nodiscard]] std::uint8_t sector_byte() const noexcept { return last_byte_; }

    // Les tampons, vus du bus : lire ou remplir un tampon répond à la demande.
    void read_sector_buffer(std::size_t offset, std::span<std::uint8_t> target) noexcept;
    void write_sector_buffer(std::size_t offset, std::span<const std::uint8_t> source) noexcept;
    // Un bloc lu sans erreur a une correction nulle.
    void read_c2_buffer(std::span<std::uint8_t> target) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(control_, position_.head, position_.track, reading_, writable_, running_, half_, last_half_, sector_);
        archive(interrupt_, data_request_, c2_request_, sector_error_, last_byte_, buffer_);
        archive.require(position_.head < DiskGeometry::head_count && position_.track < DiskGeometry::track_count && half_ < 2 && sector_ < sectors_per_block);
        archive.require(running_ == scheduler_.pending(Event::disk_sector));
    }

private:
    static constexpr std::size_t c2_sectors = 4;

    void begin() noexcept;
    void read_next() noexcept;
    void write_next() noexcept;
    void load_sector() noexcept;
    void store_sector(std::size_t index) noexcept;
    void next_block() noexcept;

    Disk& disk_;
    Scheduler& scheduler_;
    std::uint16_t control_ = 0;
    TrackPosition position_;
    bool reading_ = true;
    bool writable_ = false;
    bool running_ = false;
    std::uint8_t half_ = 0; // le bloc de la piste
    bool last_half_ = true;
    std::uint8_t sector_ = 0; // le prochain, dans ce bloc
    bool interrupt_ = false;
    bool data_request_ = false;
    bool c2_request_ = false;
    bool sector_error_ = false;
    std::uint8_t last_byte_ = 0;
    std::array<std::uint8_t, sector_buffer_size> buffer_{};
};

} // namespace ravenemu::n64
