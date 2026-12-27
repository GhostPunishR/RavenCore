#pragma once

#include "cartridge/rom.hpp"
#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/rdram.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// VI (0x04400000) : lit une image en mémoire et l'envoie au téléviseur, ligne
// après ligne. Il compte des demi-lignes ; une trame en fait 526 en NTSC et 626
// en PAL.
namespace ravenemu::n64 {

struct VideoFrame {
    std::size_t width = 0;
    std::size_t height = 0;
    std::vector<std::uint32_t> pixels; // 0x00RRGGBB

    static constexpr std::size_t maximum_width = 640;
    static constexpr std::size_t maximum_height = 576;
};

class VideoInterface {
public:
    VideoInterface(TvType tv, const Rdram& rdram, MipsInterface& interrupts, Scheduler& scheduler) noexcept;

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    void reach_interrupt_line() noexcept { interrupts_.raise(RcpInterrupt::video); }
    // Event::video_field. Relève l'image quand sa dernière ligne vient de passer
    // à l'écran, avant que le jeu ne redessine par-dessus, puis commence la
    // trame suivante. Rend vrai quand la trame est finie.
    [[nodiscard]] bool advance();

    [[nodiscard]] const VideoFrame& frame() const noexcept { return frame_; }
    // Trames par seconde, selon les registres et l'horloge vidéo de la région.
    [[nodiscard]] double field_rate() const noexcept;
    [[nodiscard]] std::uint32_t clock() const noexcept { return clock_; }

    template <class Archive>
    void serialize(Archive& archive);

private:
    enum Register : std::size_t {
        control, origin, width, interrupt_line, current_line, burst, vertical_sync, horizontal_sync,
        horizontal_sync_leap, horizontal_video, vertical_video, vertical_burst, x_scale, y_scale, register_count
    };

    [[nodiscard]] std::uint32_t half_lines() const noexcept;
    [[nodiscard]] Cycles half_line_date(std::uint32_t half_line) const noexcept;
    [[nodiscard]] std::uint32_t image_end() const noexcept;
    [[nodiscard]] bool interlaced() const noexcept { return (registers_[control] & 0x40U) != 0; }
    void schedule() noexcept;
    template <class Archive>
    void serialize_frame(Archive& archive);
    void scan_out();
    void read_row(std::uint32_t address, std::uint32_t* target, std::size_t count) const noexcept;

    const Rdram& rdram_;
    MipsInterface& interrupts_;
    Scheduler& scheduler_;
    std::uint32_t clock_;
    std::array<std::uint32_t, register_count> registers_{};
    Cycles field_start_ = 0;
    bool image_shown_ = false; // la dernière ligne visible de la trame est passée
    std::uint32_t field_ = 0;  // 0 ou 1, la moitié d'image en cours en entrelacé
    VideoFrame frame_;
};

template <class Archive>
void VideoInterface::serialize(Archive& archive) {
    archive(registers_, field_start_, image_shown_, field_);
    // Sans fin de trame proche, la console ne rendrait jamais la main.
    archive.require(field_start_ <= scheduler_.now && scheduler_.now - field_start_ <= cpu_frequency && field_ <= 1);
    archive.require(scheduler_.date(Event::video_field) - scheduler_.now <= cpu_frequency);
    // En entrelacé, la prochaine trame ne remplace qu'une ligne sur deux de
    // l'image montrée ; sinon, elle la remplace toute.
    if (interlaced()) serialize_frame(archive);
}

template <class Archive>
void VideoInterface::serialize_frame(Archive& archive) {
    auto columns = static_cast<std::uint32_t>(frame_.width);
    auto rows = static_cast<std::uint32_t>(frame_.height);
    archive(columns, rows);
    archive.require(columns <= VideoFrame::maximum_width && rows <= VideoFrame::maximum_height);
    if constexpr (Archive::loading) {
        frame_.width = columns;
        frame_.height = rows;
        frame_.pixels.assign(std::size_t{columns} * rows, 0U);
    }
    for (auto& pixel : frame_.pixels) archive(pixel);
}

} // namespace ravenemu::n64
