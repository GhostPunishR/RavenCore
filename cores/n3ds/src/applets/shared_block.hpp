#pragma once

#include "kernel/process_memory.hpp"
#include "memory/physical_memory.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

// Mémoire partagée qu'un programme prête à un autre, lue et écrite par sa position.
namespace ravenemu::n3ds {

class SharedBlock {
public:
    SharedBlock(PhysicalMemory& memory, std::shared_ptr<MemoryBlock> block) : memory_(memory), block_(std::move(block)) {}

    [[nodiscard]] std::uint32_t size() const noexcept {
        return block_ ? static_cast<std::uint32_t>(block_->pages.size()) * page_size : 0;
    }
    [[nodiscard]] bool contains(std::uint32_t offset, std::uint32_t count) const noexcept {
        return offset <= size() && count <= size() - offset;
    }
    // La plage doit tenir dans la mémoire partagée.
    void read(std::uint32_t offset, std::span<std::uint8_t> bytes) const {
        each_page(offset, bytes.size(), [&](std::span<std::uint8_t> page, std::size_t done) {
            std::ranges::copy(page, bytes.begin() + static_cast<std::ptrdiff_t>(done));
        });
    }
    void write(std::uint32_t offset, std::span<const std::uint8_t> bytes) const {
        each_page(offset, bytes.size(), [&](std::span<std::uint8_t> page, std::size_t done) {
            std::ranges::copy(bytes.subspan(done, page.size()), page.begin());
        });
    }

private:
    template <class Use>
    void each_page(std::uint32_t offset, std::size_t count, Use use) const {
        for (std::size_t done = 0; done < count;) {
            const auto at = offset + static_cast<std::uint32_t>(done);
            const auto part = static_cast<std::uint32_t>(std::min<std::size_t>(count - done, page_size - at % page_size));
            use(memory_.range(block_->pages[at / page_size] + at % page_size, part), done);
            done += part;
        }
    }

    PhysicalMemory& memory_;
    std::shared_ptr<MemoryBlock> block_;
};

} // namespace ravenemu::n3ds
