#include "cpu/recompiler/float_cache.hpp"

#include "cpu/recompiler/host_registers.hpp"

#include <algorithm>
#include <bit>

namespace ravenemu::n3ds::recompiler {
namespace {

constexpr std::uint32_t mask_of(unsigned first, unsigned count) noexcept {
    return (count == 32 ? ~0U : (1U << count) - 1U) << first;
}

} // namespace

Host FloatCache::take(unsigned index) {
    if (host_[index] != absent) {
        used_[host_[index] - first_host] = ++clock_;
        return host_[index];
    }
    // Une place vide a la plus vieille date : elle passe avant les autres.
    const auto oldest = static_cast<unsigned>(std::ranges::min_element(used_) - used_.begin());
    if (used_[oldest] != 0) {
        const auto evicted = owner_[oldest];
        write_back(evicted, 1);
        host_[evicted] = absent;
    }
    used_[oldest] = ++clock_;
    owner_[oldest] = static_cast<std::uint8_t>(index);
    host_[index] = static_cast<std::uint8_t>(first_host + oldest);
    return host_[index];
}

Host FloatCache::read(unsigned index) {
    const auto known = host_[index] != absent;
    const auto host = take(index);
    if (!known) code_.load_float(host, host::state, memory_ + index * 4U);
    return host;
}

Host FloatCache::define(unsigned index) {
    const auto host = take(index);
    dirty_ |= 1U << index;
    return host;
}

void FloatCache::write_back(unsigned first, unsigned count) {
    const auto mask = dirty_ & mask_of(first, count);
    store(pending(), mask);
    dirty_ &= ~mask;
}

void FloatCache::forget(unsigned first, unsigned count) noexcept {
    for (auto index = first; index < first + count; ++index) {
        if (host_[index] == absent) continue;
        used_[host_[index] - first_host] = 0;
        host_[index] = absent;
    }
    dirty_ &= ~mask_of(first, count);
}

void FloatCache::store(const Pending& pending, std::uint32_t mask) {
    for (; mask != 0; mask &= mask - 1U) {
        const auto index = static_cast<unsigned>(std::countr_zero(mask));
        const auto place = memory_ + index * 4U;
        if ((mask & (2U << index)) != 0 && index != register_count - 1U && place <= 252) {
            code_.store_float_pair(pending.host[index], pending.host[index + 1U], host::state, static_cast<int>(place));
            mask &= mask - 1U;
        } else {
            code_.store_float(pending.host[index], host::state, place);
        }
    }
}

} // namespace ravenemu::n3ds::recompiler
