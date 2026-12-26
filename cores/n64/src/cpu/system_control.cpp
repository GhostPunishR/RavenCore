#include "cpu/system_control.hpp"

namespace ravenemu::n64 {
namespace {

constexpr std::uint32_t status_mask = 0xFFF7FFFF; // le bit 19 n'existe pas
constexpr std::uint32_t entry_low_mask = 0x3FFFFFFF;
constexpr std::uint64_t entry_high_mask = 0xC00000FFFFFFE0FFULL;
constexpr std::uint32_t page_mask_bits = 0x01FFE000;
constexpr std::uint64_t context_mask = 0xFFFFFFFFFF800000ULL;
constexpr std::uint64_t extended_context_mask = 0xFFFFFFFE00000000ULL;
constexpr std::uint32_t config_mask = 0x0F00800F;
constexpr std::uint32_t cause_branch_delay = 0x80000000;

} // namespace

std::uint32_t SystemControl::counter() const noexcept {
    return static_cast<std::uint32_t>((scheduler_.now - count_origin_) / 2U);
}

// Random descend d'un cran par instruction, de 31 à Wired. Avec Wired au-delà
// de 31, il parcourt ses 64 valeurs.
std::uint32_t SystemControl::random_index() const noexcept {
    const auto steps = (scheduler_.now - random_origin_) / instruction_cycles;
    if (wired_ > 31) return static_cast<std::uint32_t>(31U - steps) & 63U;
    return 31U - static_cast<std::uint32_t>(steps % (32U - wired_));
}

std::uint64_t SystemControl::read(unsigned number) const noexcept {
    switch (number) {
    case index: return index_;
    case random: return random_index();
    case entry_low0: return entry_low0_;
    case entry_low1: return entry_low1_;
    case context: return context_;
    case page_mask: return page_mask_;
    case wired: return wired_;
    case bad_address: return bad_address_;
    case count: return counter();
    case entry_high: return entry_high_;
    case compare: return compare_;
    case status: return status_;
    case cause: return cause_ | (static_cast<std::uint32_t>(pins_.pending) << 8U);
    case exception_pc: return exception_pc_;
    case revision: return 0x00000B22;
    case config: return config_;
    case load_linked: return load_linked_;
    case watch_low: return watch_low_;
    case watch_high: return watch_high_;
    case extended_context: return extended_context_;
    case parity: return parity_;
    case tag_low: return tag_low_;
    case cache_error:
    case tag_high: return 0;
    case error_pc: return error_pc_;
    default: return last_written_;
    }
}

void SystemControl::write(unsigned number, std::uint64_t value) noexcept {
    const auto low = static_cast<std::uint32_t>(value);
    last_written_ = value;
    switch (number) {
    case index: index_ = low & 0x8000003FU; break;
    case entry_low0: entry_low0_ = low & entry_low_mask; break;
    case entry_low1: entry_low1_ = low & entry_low_mask; break;
    case context: context_ = (value & context_mask) | (context_ & ~context_mask); break;
    case page_mask: page_mask_ = low & page_mask_bits; break;
    case wired:
        wired_ = low & 63U;
        random_origin_ = scheduler_.now + instruction_cycles;
        break;
    case count:
        count_origin_ = scheduler_.now - static_cast<Cycles>(low) * 2U;
        schedule_compare();
        break;
    case entry_high:
        entry_high_ = value & entry_high_mask;
        ++translation_version_;
        break;
    case compare:
        compare_ = low;
        pins_.set(InterruptPins::timer, false);
        schedule_compare();
        break;
    case status:
        status_ = low & status_mask;
        refresh();
        break;
    case cause: {
        constexpr std::uint32_t writable = InterruptPins::software;
        pins_.pending = static_cast<std::uint8_t>((pins_.pending & ~writable) | ((low >> 8U) & writable));
        break;
    }
    case exception_pc: exception_pc_ = value; break;
    case config: config_ = (low & config_mask) | (config_ & ~config_mask); break;
    case load_linked: load_linked_ = low; break;
    case watch_low: watch_low_ = low & 0xFFFFFFFBU; break;
    case watch_high: watch_high_ = low & 0x0FU; break;
    case extended_context: extended_context_ = (value & extended_context_mask) | (extended_context_ & ~extended_context_mask); break;
    case parity: parity_ = low & 0xFFU; break;
    case tag_low: tag_low_ = low; break;
    case error_pc: error_pc_ = value; break;
    default: break; // Random, BadVAddr, PRId, CacheErr, TagHi : lecture seule
    }
}

// Ce que le processeur consulte à chaque instruction, tiré de Status.
void SystemControl::refresh() noexcept {
    const auto field = (status_ >> 3U) & 3U;
    if ((status_ & (exception_level | error_level)) != 0 || field == 0) mode_ = Mode::kernel;
    else mode_ = field == 1 ? Mode::supervisor : Mode::user;
    const std::uint32_t wide_bit = mode_ == Mode::kernel ? 0x80U : mode_ == Mode::supervisor ? 0x40U : 0x20U;
    wide_addresses_ = (status_ & wide_bit) != 0;
    const bool accepts = (status_ & (interrupt_enable | exception_level | error_level)) == interrupt_enable;
    accepted_pins_ = accepts ? static_cast<std::uint8_t>(status_ >> 8U) : std::uint8_t{0};
    ++translation_version_;
}

void SystemControl::schedule_compare() noexcept {
    const std::uint32_t distance = compare_ - counter();
    const Cycles steps = distance == 0 ? Cycles{1} << 32U : distance;
    const Cycles phase = (scheduler_.now - count_origin_) & 1U;
    scheduler_.at(Event::timer, scheduler_.now + steps * 2U - phase);
}

void SystemControl::reach_compare() noexcept {
    pins_.set(InterruptPins::timer, true);
    schedule_compare();
}

void SystemControl::record_address(std::uint64_t address, bool translation) noexcept {
    bad_address_ = address;
    context_ = (context_ & context_mask) | ((address >> 9U) & 0x007FFFF0U);
    extended_context_ = (extended_context_ & extended_context_mask) | ((address >> 31U) & 0x180000000ULL) | ((address >> 9U) & 0x7FFFFFF0U);
    if (translation) {
        entry_high_ = (address & 0xC00000FFFFFFE000ULL) | (entry_high_ & 0xFFU);
        ++translation_version_;
    }
}

std::uint64_t SystemControl::enter(Exception code, std::uint64_t pc, bool delay_slot, bool refill, unsigned coprocessor) noexcept {
    const bool nested = (status_ & exception_level) != 0;
    const bool wide = wide_addresses_;
    cause_ = (static_cast<std::uint32_t>(code) << 2U) | (coprocessor << 28U) | (cause_ & cause_branch_delay);
    if (!nested) {
        exception_pc_ = delay_slot ? pc - 4U : pc;
        cause_ = delay_slot ? cause_ | cause_branch_delay : cause_ & ~cause_branch_delay;
    }
    status_ |= exception_level;
    refresh();
    const std::uint64_t base = (status_ & boot_vectors) != 0 ? 0xFFFFFFFFBFC00200ULL : 0xFFFFFFFF80000000ULL;
    if (refill && !nested) return base + (wide ? 0x080U : 0x000U);
    return base + 0x180U;
}

std::uint64_t SystemControl::leave() noexcept {
    const bool error = (status_ & error_level) != 0;
    status_ &= error ? ~error_level : ~exception_level;
    refresh();
    return error ? error_pc_ : exception_pc_;
}

void SystemControl::tlb_read() noexcept {
    const auto& entry = tlb_.entry(index_);
    page_mask_ = entry.page_mask;
    entry_high_ = entry.high;
    entry_low0_ = entry.low[0];
    entry_low1_ = entry.low[1];
    ++translation_version_;
}

void SystemControl::tlb_write(bool random_entry) noexcept {
    tlb_.write(random_entry ? random_index() : index_, page_mask_, entry_high_, entry_low0_, entry_low1_);
    ++translation_version_;
}

} // namespace ravenemu::n64
