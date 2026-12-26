#include "ppu/video_interface.hpp"

#include <algorithm>

namespace ravenemu::n64 {
namespace {

// Horloges vidéo des trois normes, en hertz.
constexpr std::uint32_t ntsc_clock = 48'681'812;
constexpr std::uint32_t pal_clock = 49'656'530;
constexpr std::uint32_t mpal_clock = 48'628'316;

constexpr std::uint32_t clock_of(TvType tv) noexcept {
    switch (tv) {
    case TvType::pal: return pal_clock;
    case TvType::mpal: return mpal_clock;
    default: return ntsc_clock;
    }
}

constexpr std::array<std::uint32_t, 14> write_masks{
    0x0001FFFF, 0x00FFFFFF, 0x00000FFF, 0x000003FF, 0x00000000, 0x3FFFFFFF, 0x000003FF,
    0x001FFFFF, 0x0FFFFFFF, 0x03FF03FF, 0x03FF03FF, 0x03FF03FF, 0x0FFF0FFF, 0x0FFF0FFF,
};

constexpr std::size_t maximum_width = 640;
constexpr std::size_t maximum_field_height = 288;

constexpr std::uint32_t expand5(std::uint32_t value) noexcept { return (value << 3U) | (value >> 2U); }

} // namespace

VideoInterface::VideoInterface(TvType tv, const Rdram& rdram, MipsInterface& interrupts, Scheduler& scheduler) noexcept
    : rdram_(rdram), interrupts_(interrupts), scheduler_(scheduler), clock_(clock_of(tv)) {
    // Un jeu qui n'a encore rien réglé a déjà des trames, à la cadence usuelle.
    registers_[vertical_sync] = tv == TvType::pal ? 625 : 525;
    registers_[horizontal_sync] = tv == TvType::pal ? 3177 : 3093;
    registers_[interrupt_line] = 0x3FF;
    schedule();
}

std::uint32_t VideoInterface::half_lines() const noexcept {
    // Un réglage nul ou absurde figerait la console : la norme NTSC sert alors.
    const auto count = registers_[vertical_sync] + 1U;
    return count < 32 ? 526 : count;
}

Cycles VideoInterface::half_line_date(std::uint32_t half_line) const noexcept {
    auto line_clocks = (registers_[horizontal_sync] & 0xFFFU) + 1U;
    if (line_clocks < 256) line_clocks = 3094;
    return field_start_ + static_cast<Cycles>(half_line) * line_clocks * cpu_frequency / (2ULL * clock_);
}

double VideoInterface::field_rate() const noexcept {
    return static_cast<double>(cpu_frequency) / static_cast<double>(half_line_date(half_lines()) - field_start_);
}

std::uint32_t VideoInterface::image_end() const noexcept { return std::min(registers_[vertical_video] & 0x3FFU, half_lines()); }

void VideoInterface::schedule() noexcept {
    scheduler_.at(Event::video_field, half_line_date(image_shown_ ? half_lines() : image_end()));
    const auto line = registers_[interrupt_line] & ~1U;
    const auto date = half_line_date(line);
    if (line < half_lines() && date > scheduler_.now) scheduler_.at(Event::video_interrupt, date);
    else scheduler_.cancel(Event::video_interrupt);
}

std::uint32_t VideoInterface::read(std::uint32_t address) const noexcept {
    const auto index = (address >> 2U) & 15U;
    if (index >= register_count) return 0;
    if (index != current_line) return registers_[index];
    const auto span = half_line_date(half_lines()) - field_start_;
    const auto elapsed = std::min(scheduler_.now - field_start_, span - 1);
    const auto half_line = static_cast<std::uint32_t>(elapsed * half_lines() / span);
    return (half_line & ~1U) | field_;
}

void VideoInterface::write(std::uint32_t address, std::uint32_t value) noexcept {
    const auto index = (address >> 2U) & 15U;
    if (index >= register_count) return;
    if (index == current_line) {
        interrupts_.clear(RcpInterrupt::video);
        return;
    }
    const auto masked = value & write_masks[index];
    if (registers_[index] == masked) return;
    registers_[index] = masked;
    if (index == interrupt_line || index == vertical_sync || index == horizontal_sync || index == vertical_video) schedule();
}

bool VideoInterface::advance() {
    if (!image_shown_) {
        scan_out();
        image_shown_ = true;
        schedule();
        return false;
    }
    image_shown_ = false;
    field_start_ = half_line_date(half_lines());
    field_ = interlaced() ? field_ ^ 1U : 0U;
    schedule();
    if ((registers_[interrupt_line] & ~1U) == 0) reach_interrupt_line();
    return true;
}

// Relève l'image à sa propre résolution, point pour point : agrandir ces points
// à la taille de l'écran, ce que fait la console, est laissé à l'affichage. Les
// filtres du VI (anticrénelage, tramage) ne sont pas encore appliqués.
void VideoInterface::scan_out() {
    const auto dots = [](std::uint32_t window) {
        const auto start = (window >> 16U) & 0x3FFU;
        const auto end = window & 0x3FFU;
        return end > start ? end - start : 0U;
    };
    const auto type = registers_[control] & 3U;
    const std::size_t columns = std::min<std::size_t>((dots(registers_[horizontal_video]) * (registers_[x_scale] & 0xFFFU)) >> 10U, maximum_width);
    const std::size_t rows = std::min<std::size_t>(((dots(registers_[vertical_video]) / 2U) * (registers_[y_scale] & 0xFFFU)) >> 10U, maximum_field_height * 2U);
    if (type < 2 || columns == 0 || rows == 0) {
        std::fill(frame_.pixels.begin(), frame_.pixels.end(), 0U);
        return;
    }

    // En entrelacé, chaque trame porte une ligne sur deux de l'image.
    const std::size_t step = interlaced() && rows <= maximum_field_height ? 2 : 1;
    if (frame_.width != columns || frame_.height != rows * step) {
        frame_.width = columns;
        frame_.height = rows * step;
        frame_.pixels.assign(columns * rows * step, 0U);
    }
    const std::uint32_t point_size = type == 3 ? 4 : 2;
    const std::uint32_t stride = registers_[width] * point_size;
    const std::uint32_t first_row = (registers_[y_scale] >> 26U) & 3U;
    for (std::size_t row = 0; row < rows; ++row) {
        const auto address = registers_[origin] + (static_cast<std::uint32_t>(row) + first_row) * stride;
        const auto line = row * step + (step == 2 ? field_ : 0U);
        read_row(address & ~(point_size - 1U), frame_.pixels.data() + line * columns, columns);
    }
}

void VideoInterface::read_row(std::uint32_t address, std::uint32_t* target, std::size_t count) const noexcept {
    if ((registers_[control] & 3U) == 3U) {
        for (std::size_t x = 0; x < count; ++x) {
            target[x] = rdram_.read<std::uint32_t>(address + static_cast<std::uint32_t>(x) * 4U) >> 8U;
        }
        return;
    }
    for (std::size_t x = 0; x < count; ++x) {
        const std::uint32_t point = rdram_.read<std::uint16_t>(address + static_cast<std::uint32_t>(x) * 2U);
        target[x] = (expand5((point >> 11U) & 31U) << 16U) | (expand5((point >> 6U) & 31U) << 8U) | expand5((point >> 1U) & 31U);
    }
}

} // namespace ravenemu::n64
