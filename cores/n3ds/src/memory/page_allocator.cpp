#include "memory/page_allocator.hpp"

#include "memory/page.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

std::optional<std::uint32_t> PageAllocator::allocate(std::uint32_t size) {
    for (const auto& [begin, free] : free_) {
        if (free < size) continue;
        const auto found = begin;
        reserve(found, size);
        return found;
    }
    return std::nullopt;
}

bool PageAllocator::reserve(std::uint32_t begin, std::uint32_t size) {
    auto place = free_.upper_bound(begin);
    if (place == free_.begin()) return false;
    --place;
    const auto [free_begin, free_size] = *place;
    const auto before = begin - free_begin;
    if (before > free_size || size > free_size - before) return false;
    free_.erase(place);
    if (before != 0) free_[free_begin] = before;
    if (const auto after = free_size - before - size; after != 0) free_[begin + size] = after;
    return true;
}

std::vector<PageAllocator::Range> PageAllocator::allocate_scattered(std::uint32_t size) {
    std::vector<Range> result;
    if (size > available()) return result;
    while (size != 0) {
        const auto last = std::prev(free_.end());
        const auto taken = std::min(size, last->second);
        const auto begin = last->first + last->second - taken;
        last->second -= taken;
        if (last->second == 0) free_.erase(last);
        result.push_back({begin, taken});
        size -= taken;
    }
    return result;
}

void PageAllocator::release(std::uint32_t begin, std::uint32_t size) {
    if (size == 0) return;
    const auto next = free_.lower_bound(begin);
    if (next != free_.end() && begin + size == next->first) {
        size += next->second;
        free_.erase(next);
    }
    const auto after = free_.lower_bound(begin);
    if (after != free_.begin()) {
        if (const auto previous = std::prev(after); previous->first + previous->second == begin) {
            previous->second += size;
            return;
        }
    }
    free_[begin] = size;
}

bool PageAllocator::within(std::uint32_t begin, std::uint32_t size) const noexcept {
    auto left = size;
    for (const auto& [place, count] : free_) {
        const auto skipped = place - begin;  // immense si la plage commence trop tôt
        if (place % page_size != 0 || count % page_size != 0 || skipped > left || count > left - skipped) return false;
        begin = place + count;
        left -= skipped + count;
    }
    return true;
}

std::uint32_t PageAllocator::available() const noexcept {
    std::uint32_t total = 0;
    for (const auto& [begin, size] : free_) total += size;
    return total;
}

} // namespace ravenemu::n3ds
