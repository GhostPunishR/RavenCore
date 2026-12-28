#include "kernel/process_memory.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

ProcessMemory::ProcessMemory(PhysicalMemory& physical, AddressSpace& space) : physical_(physical), space_(space) {}

void ProcessMemory::load(const Program& program) {
    limit_ = program.application_memory;
    application_ = PageAllocator{fcram_begin, limit_};
    system_ = PageAllocator{fcram_begin + limit_, fcram_size - limit_};
    linear_begin_ = program.old_linear_memory ? old_linear_begin : new_linear_begin;

    const auto stack_size = static_cast<std::uint32_t>(page_aligned(program.stack_size));
    if (std::uint64_t{program.code.size} + program.read_only.size + program.data.size + stack_size > limit_)
        throw FileError("Programme 3DS trop grand pour la mémoire de la console.");
    place(program.code, Access::read_execute);
    place(program.read_only, Access::read);
    place(program.data, Access::read_write);
    auto address = heap_end;
    for (const auto& range : application_.allocate_scattered(stack_size)) {
        address -= range.size;
        clear(range.begin, range.size);
        map(address, range.begin, range.size, PageState::fixed, Access::read_write);
    }
    map(virtual_vram_begin, vram_begin, vram_size, PageState::fixed, Access::read_write);
    map(dsp_memory_begin, dsp_memory_begin, dsp_memory_size, PageState::fixed, Access::read_write);
}

void ProcessMemory::place(const Segment& segment, Access access) {
    auto address = segment.address;
    for (const auto& range : application_.allocate_scattered(segment.size)) {
        const auto memory = physical_.range(range.begin, range.size);
        std::ranges::fill(memory, std::uint8_t{0});
        const auto done = std::min<std::size_t>(address - segment.address, segment.bytes.size());
        const auto count = std::min<std::size_t>(range.size, segment.bytes.size() - done);
        std::copy_n(segment.bytes.begin() + static_cast<std::ptrdiff_t>(done), count, memory.begin());
        map(address, range.begin, range.size, PageState::code, access);
        address += range.size;
    }
}

std::size_t ProcessMemory::use_index(std::uint32_t physical) noexcept {
    if (physical - fcram_begin < fcram_size) return (physical - fcram_begin) / page_size;
    if (physical - vram_begin < vram_size) return (fcram_size + (physical - vram_begin)) / page_size;
    return (fcram_size + vram_size + (physical - dsp_memory_begin)) / page_size;
}

void ProcessMemory::count(const Page& value, bool present) noexcept {
    if (value.physical == 0) return;
    auto& uses = uses_[use_index(value.physical)];
    const auto step = [present](std::uint16_t& total) { total = static_cast<std::uint16_t>(present ? total + 1 : total - 1); };
    const auto writable = allows(value.access, Access::write);
    const auto executable = allows(value.access, Access::execute);
    if (writable) step(uses.writable);
    if (executable) step(uses.executable);
    if (executable || (writable && uses.executable != 0)) ++code_version_;
}

bool ProcessMemory::fixed_code(std::uint32_t address) const noexcept {
    if (address >= AddressSpace::end) return false;
    const auto& wanted = page(address);
    return wanted.physical != 0 && allows(wanted.access, Access::execute) && uses_[use_index(wanted.physical)].writable == 0;
}

void ProcessMemory::set(std::uint32_t address, Page value) {
    count(page(address), false);
    count(value, true);
    page(address) = value;
    if (value.physical == 0) space_.unmap(address, page_size);
    else space_.map(address, physical_.range(value.physical, page_size), value.access);
}

void ProcessMemory::follow_physical() noexcept {
    for (std::uint32_t address = 0; address < AddressSpace::end; address += page_size)
        if (const auto& value = page(address); value.physical != 0)
            space_.map(address, physical_.range(value.physical, page_size), value.access);
}

void ProcessMemory::map(std::uint32_t address, std::uint32_t physical, std::uint32_t size, PageState state, Access access) {
    for (std::uint32_t offset = 0; offset < size; offset += page_size) set(address + offset, {physical + offset, state, access});
}

ProcessMemory::PageRun ProcessMemory::run_at(std::uint32_t begin) const noexcept {
    PageRun run{0, pages_[begin]};
    while (begin + run.count < pages_.size() && pages_[begin + run.count] == run.page(run.count)) ++run.count;
    return run;
}

// Une page libre n'a ni adresse ni droits ; les autres sont dans une même mémoire.
bool ProcessMemory::valid(const PageRun& run) const noexcept {
    const auto& first = run.first;
    if (first.physical == 0) return first == Page{};
    return first.state != PageState::free && is_physical_page(first.physical) &&
           !physical_.range(first.physical, run.count * page_size).empty();
}

void ProcessMemory::place(std::uint32_t begin, const PageRun& run) {
    for (std::uint32_t index = 0; index < run.count; ++index)
        if (const auto value = run.page(index); value != pages_[begin + index]) set((begin + index) * page_size, value);
}

void ProcessMemory::clear(std::uint32_t physical, std::uint32_t size) noexcept {
    std::ranges::fill(physical_.range(physical, size), std::uint8_t{0});
}

bool ProcessMemory::all(std::uint32_t address, std::uint32_t size, PageState state) const noexcept {
    for (std::uint32_t offset = 0; offset < size; offset += page_size)
        if (page(address + offset).state != state) return false;
    return true;
}

Result ProcessMemory::allocate(std::uint32_t address, std::uint32_t size, Access access) {
    if (!inside(address, size, heap_begin, heap_end)) return result::invalid_address;
    if (!all(address, size, PageState::free)) return result::invalid_address_state;
    const auto ranges = application_.allocate_scattered(size);
    if (ranges.empty() && size != 0) return result::out_of_memory;
    for (const auto& range : ranges) {
        clear(range.begin, range.size);
        map(address, range.begin, range.size, PageState::exclusive, access);
        address += range.size;
    }
    return result::success;
}

Result ProcessMemory::allocate_linear(std::uint32_t& address, std::uint32_t size, Access access) {
    // Une adresse linéaire est une adresse physique décalée : la place choisie
    // dans l'une fixe l'autre.
    if (address == 0) {
        const auto physical = application_.allocate(size);
        if (!physical) return result::out_of_memory;
        address = linear_begin_ + (*physical - fcram_begin);
    } else {
        if (!inside(address, size, linear_begin_, linear_begin_ + limit_)) return result::invalid_address;
        if (!application_.reserve(fcram_begin + (address - linear_begin_), size)) return result::invalid_address_state;
    }
    const auto physical = fcram_begin + (address - linear_begin_);
    clear(physical, size);
    map(address, physical, size, PageState::continuous, access);
    return result::success;
}

Result ProcessMemory::release(std::uint32_t address, std::uint32_t size) {
    const bool linear = inside(address, size, linear_begin_, linear_begin_ + limit_);
    if (!linear && !inside(address, size, heap_begin, heap_end)) return result::invalid_address;
    if (!all(address, size, linear ? PageState::continuous : PageState::exclusive)) return result::invalid_address_state;
    for (std::uint32_t offset = 0; offset < size; offset += page_size) {
        application_.release(page(address + offset).physical, page_size);
        set(address + offset, {});
    }
    return result::success;
}

Result ProcessMemory::mirror(std::uint32_t address, std::uint32_t source, std::uint32_t size, Access access) {
    if (!inside(address, size, code_area_begin, shared_area_end) || !inside(source, size, heap_begin, heap_end))
        return result::invalid_address;
    if (!all(address, size, PageState::free) || !all(source, size, PageState::exclusive)) return result::invalid_address_state;
    for (std::uint32_t offset = 0; offset < size; offset += page_size) {
        const auto physical = page(source + offset).physical;
        set(source + offset, {physical, PageState::aliased, Access::none});
        set(address + offset, {physical, PageState::alias, access});
    }
    return result::success;
}

Result ProcessMemory::unmirror(std::uint32_t address, std::uint32_t source, std::uint32_t size) {
    if (!inside(address, size, code_area_begin, shared_area_end) || !inside(source, size, heap_begin, heap_end))
        return result::invalid_address;
    if (!all(address, size, PageState::alias) || !all(source, size, PageState::aliased)) return result::invalid_address_state;
    for (std::uint32_t offset = 0; offset < size; offset += page_size)
        if (page(address + offset).physical != page(source + offset).physical) return result::invalid_address_state;
    for (std::uint32_t offset = 0; offset < size; offset += page_size) {
        set(source + offset, {page(source + offset).physical, PageState::exclusive, Access::read_write});
        set(address + offset, {});
    }
    return result::success;
}

Result ProcessMemory::protect(std::uint32_t address, std::uint32_t size, Access access) {
    if (!inside(address, size, code_area_begin, AddressSpace::end)) return result::invalid_address;
    for (std::uint32_t offset = 0; offset < size; offset += page_size)
        if (page(address + offset).physical == 0) return result::invalid_address_state;
    for (std::uint32_t offset = 0; offset < size; offset += page_size) {
        auto value = page(address + offset);
        value.access = access;
        set(address + offset, value);
    }
    return result::success;
}

bool ProcessMemory::choose_place(const MemoryBlock& block, std::uint32_t& address) noexcept {
    if (address == 0) address = block.home;
    return (address != 0 && address == block.home) ||
           inside(address, static_cast<std::uint32_t>(block.pages.size()) * page_size, heap_begin, shared_area_end);
}

Result ProcessMemory::map_block(const MemoryBlock& block, std::uint32_t address, Access access) {
    const auto size = static_cast<std::uint32_t>(block.pages.size()) * page_size;
    if (!choose_place(block, address)) return result::invalid_address;
    if (!all(address, size, PageState::free)) return result::invalid_address_state;
    for (std::uint32_t index = 0; index < block.pages.size(); ++index)
        set(address + index * page_size, {block.pages[index], PageState::shared, access});
    return result::success;
}

Result ProcessMemory::unmap_block(const MemoryBlock& block, std::uint32_t address) {
    const auto size = static_cast<std::uint32_t>(block.pages.size()) * page_size;
    if (!choose_place(block, address)) return result::invalid_address;
    for (std::uint32_t index = 0; index < block.pages.size(); ++index)
        if (const auto& mapped = page(address + index * page_size);
            mapped.state != PageState::shared || mapped.physical != block.pages[index])
            return result::invalid_address_state;
    for (std::uint32_t offset = 0; offset < size; offset += page_size) set(address + offset, {});
    return result::success;
}

std::vector<std::uint32_t> ProcessMemory::pages(std::uint32_t address, std::uint32_t size) const {
    std::vector<std::uint32_t> found;
    if (!inside(address, size, 0, AddressSpace::end)) return found;
    for (std::uint32_t offset = 0; offset < size; offset += page_size) {
        const auto physical = page(address + offset).physical;
        if (physical == 0) return {};
        found.push_back(physical);
    }
    return found;
}

std::uint32_t ProcessMemory::allocate_system(std::uint32_t size) {
    const auto physical = system_.allocate(size);
    if (!physical) throw std::runtime_error("Mémoire du système de la 3DS épuisée.");
    clear(*physical, size);
    return *physical;
}

void ProcessMemory::map_system(std::uint32_t address, std::uint32_t physical, std::uint32_t size, PageState state, Access access) {
    map(address, physical, size, state, access);
}

ProcessMemory::Region ProcessMemory::query(std::uint32_t address) const noexcept {
    if (address >= AddressSpace::end) return {AddressSpace::end, 0U - AddressSpace::end, PageState::reserved, Access::none};
    const auto same = [this, wanted = page(address)](std::uint32_t at) {
        return page(at).state == wanted.state && page(at).access == wanted.access;
    };
    auto begin = address / page_size * page_size;
    auto end = begin + page_size;
    while (begin != 0 && same(begin - page_size)) begin -= page_size;
    while (end != AddressSpace::end && same(end)) end += page_size;
    return {begin, end - begin, page(address).state, page(address).access};
}

std::uint32_t ProcessMemory::physical_address(std::uint32_t address) const noexcept {
    if (address >= AddressSpace::end || page(address).physical == 0) return 0;
    return page(address).physical + address % page_size;
}

std::span<std::uint8_t> ProcessMemory::bytes_at(std::uint32_t address, std::size_t wanted) const noexcept {
    const auto size = std::min<std::size_t>(wanted, page_size - address % page_size);
    return physical_.range(physical_address(address), static_cast<std::uint32_t>(size));
}

bool ProcessMemory::peek(std::uint32_t address, std::span<std::uint8_t> output) const noexcept {
    while (!output.empty()) {
        const auto source = bytes_at(address, output.size());
        if (source.empty()) return false;
        std::ranges::copy(source, output.begin());
        output = output.subspan(source.size());
        address += static_cast<std::uint32_t>(source.size());
    }
    return true;
}

bool ProcessMemory::poke(std::uint32_t address, std::span<const std::uint8_t> input) noexcept {
    while (!input.empty()) {
        const auto target = bytes_at(address, input.size());
        if (target.empty()) return false;
        const auto part = input.first(target.size());
        // Un code de triche réécrit la même valeur à chaque image : le code recompilé
        // n'est à refaire que la première fois.
        if (!std::ranges::equal(target, part)) {
            std::ranges::copy(part, target.begin());
            if (uses_[use_index(physical_address(address))].executable != 0) ++code_version_;
        }
        input = input.subspan(part.size());
        address += static_cast<std::uint32_t>(part.size());
    }
    return true;
}

} // namespace ravenemu::n3ds
