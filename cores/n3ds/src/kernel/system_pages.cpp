#include "kernel/system_pages.hpp"

#include <array>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t mebibyte = 1U << 20U;

template <class T>
void put(std::span<std::uint8_t> page, std::size_t offset, T value) {
    std::memcpy(page.data() + offset, &value, sizeof(T));
}

constexpr std::uint32_t version(std::uint32_t major, std::uint32_t minor) noexcept { return major << 24U | minor << 16U; }

// Numéro de la répartition de la mémoire, d'après la part des applications.
std::uint32_t memory_layout(std::uint32_t application_memory) noexcept {
    switch (application_memory / mebibyte) {
    case 96: return 2;
    case 80: return 3;
    case 72: return 4;
    case 32: return 5;
    default: return 0;
    }
}

// Heure de référence n° `count`, en millisecondes depuis 1900 ; les suivantes s'en
// déduisent par l'horloge du processeur. Le programme lit l'une des deux places,
// selon la parité de leur compte.
void put_time(std::span<std::uint8_t> shared, std::uint32_t count, std::int64_t local_time, Ticks now) {
    constexpr std::int64_t seconds_from_1900_to_1970 = 2'208'988'800;
    const auto place = std::size_t{0x20} + count % 2U * 0x20U;
    put(shared, place, (local_time + seconds_from_1900_to_1970) * 1000);
    put(shared, place + 0x08, now);
    put(shared, place + 0x10, clock_frequency);
    put(shared, 0x00, count);
}

} // namespace

// Champs d'après libctru (os.h).
void map_system_pages(ProcessMemory& memory, std::int64_t local_time) {
    const auto pages = memory.allocate_system(2 * page_size);
    const auto kernel = memory.physical().range(pages, page_size);
    const auto shared = memory.physical().range(pages + page_size, page_size);

    constexpr std::uint32_t base_memory = 20 * mebibyte;
    put(kernel, 0x00, version(2, 55));                              // noyau
    put(kernel, 0x10, 2U);                                          // système normal
    put(kernel, 0x15, std::uint8_t{1});                             // console du commerce
    put(kernel, 0x30, memory_layout(memory.limit()));
    put(kernel, 0x40, memory.limit());                              // applications
    put(kernel, 0x44, fcram_size - memory.limit() - base_memory);   // système
    put(kernel, 0x48, base_memory);
    put(kernel, 0x60, version(2, 55));                              // microprogramme
    put(kernel, 0x64, 2U);

    put(shared, 0x04, std::uint8_t{1});                             // vraie console
    put_time(shared, 0, local_time, 0);
    put(shared, 0x67, std::uint8_t{7});                             // pas de réseau
    put(shared, 0x80, 0.0F);                                        // relief coupé
    put(shared, 0x85, static_cast<std::uint8_t>(5U << 2U | 1U));    // batterie pleine, sur secteur

    memory.map_system(kernel_page, pages, page_size, PageState::fixed, Access::read);
    memory.map_system(shared_page, pages + page_size, page_size, PageState::fixed, Access::read);
}

void set_time(ProcessMemory& memory, std::int64_t local_time, Ticks now) {
    const auto pages = memory.pages(shared_page, page_size);
    if (pages.empty()) return;
    const auto shared = memory.physical().range(pages.front(), page_size);
    std::uint32_t count = 0;
    std::memcpy(&count, shared.data(), sizeof(count));
    put_time(shared, count + 1U, local_time, now);
}

} // namespace ravenemu::n3ds
