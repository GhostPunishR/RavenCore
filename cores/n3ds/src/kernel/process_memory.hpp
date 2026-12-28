#pragma once

#include "cartridge/program.hpp"
#include "kernel/object.hpp"
#include "kernel/result.hpp"
#include "memory/address_space.hpp"
#include "memory/page_allocator.hpp"
#include "memory/physical_memory.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Mémoire du programme : quelles pages physiques il a, où, et avec quels droits.
namespace ravenemu::n3ds {

// Zones de la mémoire virtuelle.
inline constexpr std::uint32_t heap_begin = 0x0800'0000;
inline constexpr std::uint32_t heap_end = 0x1000'0000;         // et haut de la pile du fil principal
inline constexpr std::uint32_t shared_area_begin = 0x1000'0000;
inline constexpr std::uint32_t shared_area_end = 0x1400'0000;
inline constexpr std::uint32_t old_linear_begin = 0x1400'0000;  // programmes d'avant le système 8.0
inline constexpr std::uint32_t new_linear_begin = 0x3000'0000;
inline constexpr std::uint32_t virtual_vram_begin = 0x1f00'0000;
inline constexpr std::uint32_t kernel_page = 0x1ff8'0000;       // réglages du noyau
inline constexpr std::uint32_t shared_page = 0x1ff8'1000;       // heure et état de la console
inline constexpr std::uint32_t local_storage_begin = 0x1ff8'2000;

// Usage d'une page, avec les valeurs des appels système.
enum class PageState : std::uint8_t {
    free = 0,
    reserved = 1,
    io = 2,
    fixed = 3,
    code = 4,
    exclusive = 5,
    shared = 6,
    continuous = 7,
    aliased = 8,
    alias = 9,
    locked = 11,
};

// Mémoire partagée : ses pages, que le programme place où il veut.
class MemoryBlock final : public Object {
public:
    std::vector<std::uint32_t> pages;  // adresses physiques
    std::uint32_t home{};              // place d'une mémoire du système, pour un programme qui n'en choisit pas

    template <class Archive>
    void serialize(Archive& archive) {
        archive.dynamic(pages, fcram_size / page_size);
        archive(home);
        archive.require(std::ranges::all_of(pages, is_physical_page));
        archive.require(home % page_size == 0 && home <= AddressSpace::end && pages.size() <= (AddressSpace::end - home) / page_size);
    }
};

class ProcessMemory {
public:
    struct Region {
        std::uint32_t begin;
        std::uint32_t size;
        PageState state;
        Access access;
    };

    ProcessMemory(PhysicalMemory& physical, AddressSpace& space);

    // Place le programme et sa pile. La mémoire des applications va jusqu'à
    // `program.application_memory` ; le reste est au système.
    void load(const Program& program);

    // Les opérations de svcControlMemory. `address` à 0 laisse le système choisir
    // la place dans la mémoire linéaire ; elle rend celle retenue.
    Result allocate(std::uint32_t address, std::uint32_t size, Access access);
    Result allocate_linear(std::uint32_t& address, std::uint32_t size, Access access);
    Result release(std::uint32_t address, std::uint32_t size);
    // Montre aussi à `address` les pages de `source`, qui n'est plus accessible d'ici
    // `unmirror` (3dbrew, « Memory Management »).
    Result mirror(std::uint32_t address, std::uint32_t source, std::uint32_t size, Access access);
    Result unmirror(std::uint32_t address, std::uint32_t source, std::uint32_t size);
    Result protect(std::uint32_t address, std::uint32_t size, Access access);

    // Mémoire partagée.
    Result map_block(const MemoryBlock& block, std::uint32_t address, Access access);
    Result unmap_block(const MemoryBlock& block, std::uint32_t address);
    [[nodiscard]] std::vector<std::uint32_t> pages(std::uint32_t address, std::uint32_t size) const;

    // Pages du système, à zéro : mémoire partagée des services, mémoire locale des fils.
    std::uint32_t allocate_system(std::uint32_t size);
    // Adresse où le programme voit celle-ci, dans sa mémoire linéaire ou la mémoire vidéo ; 0 ailleurs.
    [[nodiscard]] std::uint32_t linear_address(std::uint32_t physical) const noexcept {
        if (physical - fcram_begin < fcram_size) return linear_begin_ + (physical - fcram_begin);
        return physical - vram_begin < vram_size ? virtual_vram_begin + (physical - vram_begin) : 0;
    }
    void map_system(std::uint32_t address, std::uint32_t physical, std::uint32_t size, PageState state, Access access);

    // La mémoire physique a changé de place chez l'hôte : les pages la suivent.
    void follow_physical() noexcept;

    [[nodiscard]] Region query(std::uint32_t address) const noexcept;
    // Adresse physique d'une adresse du programme, ou 0.
    [[nodiscard]] std::uint32_t physical_address(std::uint32_t address) const noexcept;
    // Lire et écrire sans égard aux droits du programme, comme le font les codes de
    // triche. Vrai si toute la plage est à lui ; sinon, seul son début est copié.
    bool peek(std::uint32_t address, std::span<std::uint8_t> output) const noexcept;
    bool poke(std::uint32_t address, std::span<const std::uint8_t> input) noexcept;
    // Le programme peut exécuter cette page mais n'a aucun moyen de l'écrire, même
    // par une autre adresse : son code peut être recompilé.
    [[nodiscard]] bool fixed_code(std::uint32_t address) const noexcept;
    // Change dès qu'une page exécutable apparaît, disparaît ou devient inscriptible,
    // et quand `poke` en change le contenu.
    [[nodiscard]] std::uint32_t code_version() const noexcept { return code_version_; }
    [[nodiscard]] std::uint32_t used() const noexcept { return limit_ - application_.available(); }
    [[nodiscard]] std::uint32_t limit() const noexcept { return limit_; }
    [[nodiscard]] std::uint32_t linear_begin() const noexcept { return linear_begin_; }
    [[nodiscard]] AddressSpace& space() noexcept { return space_; }
    [[nodiscard]] const AddressSpace& space() const noexcept { return space_; }
    [[nodiscard]] PhysicalMemory& physical() noexcept { return physical_; }

    // Les pages du programme et celles qui restent, sans leur contenu. Les limites
    // viennent du programme, qui doit être le même.
    template <class Archive>
    void serialize(Archive& archive) {
        archive(application_, system_);
        archive.require(application_.within(fcram_begin, limit_) && system_.within(fcram_begin + limit_, fcram_size - limit_));
        for (std::uint32_t begin = 0; begin < pages_.size();) {
            PageRun run;
            if constexpr (!Archive::loading) run = run_at(begin);
            archive(run);
            archive.require(run.count != 0 && run.count <= pages_.size() - begin && valid(run));
            if constexpr (Archive::loading) place(begin, run);
            begin += run.count;
        }
    }

private:
    struct Page {
        std::uint32_t physical{};
        PageState state{PageState::free};
        Access access{Access::none};
        bool operator==(const Page&) const = default;
    };

    // Suite de pages voisines, en mémoire physique aussi, et de même usage.
    struct PageRun {
        template <class Archive>
        void serialize(Archive& archive) {
            archive(count, first.physical);
            archive.choice(first.state, PageState::locked);
            archive.choice(first.access, Access::read_execute);
        }
        // Page de rang `index` ; une page libre n'a pas d'adresse.
        [[nodiscard]] Page page(std::uint32_t index) const noexcept {
            return {first.physical == 0 ? 0 : first.physical + index * page_size, first.state, first.access};
        }
        std::uint32_t count{};
        Page first;
    };
    [[nodiscard]] PageRun run_at(std::uint32_t begin) const noexcept;
    [[nodiscard]] bool valid(const PageRun& run) const noexcept;
    void place(std::uint32_t begin, const PageRun& run);

    [[nodiscard]] Page& page(std::uint32_t address) noexcept { return pages_[address / page_size]; }
    [[nodiscard]] const Page& page(std::uint32_t address) const noexcept { return pages_[address / page_size]; }
    // Toute la plage est dans l'état demandé.
    [[nodiscard]] bool all(std::uint32_t address, std::uint32_t size, PageState state) const noexcept;
    [[nodiscard]] static bool inside(std::uint32_t address, std::uint32_t size, std::uint32_t begin, std::uint32_t end) noexcept {
        return address >= begin && address < end && size <= end - address;
    }
    void set(std::uint32_t address, Page value);
    // Les octets de l'hôte à cette adresse, `wanted` au plus, jusqu'au bout de la page.
    [[nodiscard]] std::span<std::uint8_t> bytes_at(std::uint32_t address, std::size_t wanted) const noexcept;
    // Compte une page de plus ou de moins parmi celles de même adresse physique.
    void count(const Page& value, bool present) noexcept;
    struct Uses {
        std::uint16_t writable{};
        std::uint16_t executable{};
    };
    [[nodiscard]] static std::size_t use_index(std::uint32_t physical) noexcept;
    void map(std::uint32_t address, std::uint32_t physical, std::uint32_t size, PageState state, Access access);
    void clear(std::uint32_t physical, std::uint32_t size) noexcept;
    void place(const Segment& segment, Access access);
    // Place demandée pour une mémoire partagée, ou la sienne ; faux si elle est interdite.
    [[nodiscard]] static bool choose_place(const MemoryBlock& block, std::uint32_t& address) noexcept;

    PhysicalMemory& physical_;
    AddressSpace& space_;
    PageAllocator application_{fcram_begin, 0};
    PageAllocator system_{fcram_begin, 0};
    std::vector<Page> pages_ = std::vector<Page>(AddressSpace::end / page_size);
    // Par page physique : FCRAM, mémoire vidéo, puis mémoire du son.
    std::vector<Uses> uses_ = std::vector<Uses>((fcram_size + vram_size + dsp_memory_size) / page_size);
    std::uint32_t code_version_{};
    std::uint32_t limit_{};
    std::uint32_t linear_begin_{new_linear_begin};
};

} // namespace ravenemu::n3ds
