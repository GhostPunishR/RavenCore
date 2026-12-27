#include "ppu/display_processor.hpp"

#include <algorithm>

namespace ravenemu::n64 {

namespace {

// Ce que le RDP exécute d'avance avant de rendre la main, pour que CURRENT et
// l'interruption de fin arrivent à peu près quand la console les donnerait.
constexpr Cycles slice = rcp_cycles(20'000);
static_assert(CommandQueue::capacity >= longest_command, "une commande tient entière dans la file");

} // namespace

std::uint32_t DisplayProcessor::read(std::uint32_t address) const noexcept {
    switch (address & 0x1CU) {
    case 0x00: return start_;
    case 0x04: return end_;
    case 0x08: return current_;
    case 0x0C: {
        std::uint32_t status = status_ | ready;
        if (current_ < end_) status |= reading;
        if (syncing_ || busy_until_ > scheduler_.now) status |= command_busy;
        return status;
    }
    default: return 0; // compteurs de mesure
    }
}

void DisplayProcessor::write(std::uint32_t address, std::uint32_t value) noexcept {
    switch (address & 0x1CU) {
    case 0x00:
        // Un second START est ignoré tant que le premier n'a pas servi.
        if ((status_ & start_valid) == 0) start_ = value & address_mask;
        status_ |= start_valid;
        break;
    case 0x04: set_end(value & address_mask); break;
    case 0x0C: write_status(value); break;
    default: break;
    }
}

void DisplayProcessor::write_status(std::uint32_t value) noexcept {
    // Trois drapeaux, chacun avec un bit pour le baisser et un pour le lever :
    // commandes prises en DMEM, gel, vidage.
    for (unsigned flag = 0; flag < 3; ++flag) {
        if (((value >> (flag * 2U)) & 1U) != 0) status_ &= ~(1U << flag);
        if (((value >> (flag * 2U + 1U)) & 1U) != 0) status_ |= 1U << flag;
    }
    run();
}

void DisplayProcessor::set_end(std::uint32_t address) noexcept {
    if ((status_ & start_valid) == 0) {
        end_ = address;
    } else {
        waiting_end_ = address;
        status_ |= end_valid;
    }
    run();
}

void DisplayProcessor::read_ahead() noexcept {
    while (!queue_.full()) {
        if (current_ >= end_) take_waiting_list();
        if (current_ >= end_) return;
        queue_.push(fetch());
    }
}

void DisplayProcessor::take_waiting_list() noexcept {
    if ((status_ & end_valid) == 0) return;
    status_ &= ~static_cast<std::uint32_t>(start_valid | end_valid);
    status_ |= pipe_busy | clock_running;
    current_ = start_;
    end_ = waiting_end_;
}

std::uint64_t DisplayProcessor::fetch() noexcept {
    const std::uint32_t address = current_;
    current_ = (current_ + 8U) & address_mask;
    if ((status_ & from_signal_memory) != 0) return load_big_endian<std::uint64_t>(signal_memory_.data() + (address & 0xFF8U));
    return ram_.read<std::uint64_t>(address);
}

void DisplayProcessor::run() noexcept {
    read_ahead();
    if (syncing_ || (status_ & frozen) != 0) return;
    busy_until_ = std::max(busy_until_, scheduler_.now);
    execute_waiting();
    drawing_.publish();
}

void DisplayProcessor::execute_waiting() noexcept {
    while (busy_until_ < scheduler_.now + slice && !syncing_) {
        // Une commande peut arriver en plusieurs fois.
        if (queue_.size() == 0) return;
        const std::size_t length = command_length(queue_.front(1)[0]);
        if (queue_.size() < length) return;
        const auto command = queue_.front(length);
        status_ |= pipe_busy | clock_running;
        syncing_ = is_full_sync(command[0]);
        busy_until_ += rcp_cycles(forecast_.follow(command));
        const DrawingRank rank = drawing_.push(command, partition_.follow(forecast_));
        for (const MemoryArea& area : forecast_.areas()) ram_.claims().claim(area.address, area.bytes, area.written, rank);
        queue_.pop(length);
        read_ahead();
    }
    scheduler_.at(Event::display_processor, busy_until_);
}

void DisplayProcessor::advance() noexcept {
    if (syncing_) {
        syncing_ = false;
        status_ &= ~static_cast<std::uint32_t>(pipe_busy | clock_running);
        mips_.raise(RcpInterrupt::display_processor);
    }
    run();
}

} // namespace ravenemu::n64
