#pragma once

#include "kernel/process_memory.hpp"
#include "modules/relocation.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// Un module de code (« CRO ») dans la mémoire du programme, ou la description du
// programme lui-même (« CRS »), au même format (3dbrew, « CRO0 »). Le fichier situe ses
// tables par leur distance à son début ; chargé, il les situe par leur adresse. Il vient
// du jeu : tout ce qui y est lu est borné par la taille du module.
namespace ravenemu::n3ds {

class ModuleImage {
public:
    static constexpr std::uint32_t header_size = 0x138;

    // Mots de l'en-tête. Une table en prend deux : sa place, puis son nombre d'entrées.
    enum Field : std::uint32_t {
        magic = 0x80,
        name_offset = 0x84,
        next_module = 0x88,
        previous_module = 0x8c,
        file_size = 0x90,
        fixed_size = 0x98,
        on_unresolved = 0xac,
        code = 0xb0,
        data = 0xb8,
        module_name = 0xc0,
        segments = 0xc8,
        named_exports = 0xd0,
        indexed_exports = 0xd8,
        export_strings = 0xe0,
        export_tree = 0xe8,
        import_modules = 0xf0,
        import_relocations = 0xf8,
        named_imports = 0x100,
        indexed_imports = 0x108,
        anonymous_imports = 0x110,
        import_strings = 0x118,
        based_relocations = 0x120,
        internal_relocations = 0x128,
        based_relocation_list = 0x130,
    };
    static constexpr std::uint32_t file_magic = 0x304f'5243;   // « CRO0 »
    static constexpr std::uint32_t fixed_magic = 0x4458'4946;  // « FIXD », une fois chargé
    static constexpr std::uint32_t nowhere = 0xffff'ffff;

    struct Table {
        std::uint32_t begin{};
        std::uint32_t count{};
        std::uint32_t entry_size{};
        [[nodiscard]] std::uint32_t at(std::uint32_t index) const noexcept { return begin + index * entry_size; }
    };

    enum class SegmentType : std::uint32_t { code = 0, read_only = 1, data = 2, zeroed = 3 };
    struct Segment {
        std::uint32_t begin{};
        std::uint32_t size{};
        SegmentType type{};
    };
    static constexpr std::uint32_t largest_segment_count = 16;  // le numéro tient sur quatre bits

    ModuleImage(ProcessMemory& memory, std::uint32_t address, std::uint32_t size) noexcept
        : memory_(memory), address_(address), size_(size) {}

    [[nodiscard]] std::uint32_t address() const noexcept { return address_; }
    // Un mot de la mémoire du programme ; 0 là où il n'en a pas.
    [[nodiscard]] std::uint32_t word(std::uint32_t at) const noexcept;
    bool set_word(std::uint32_t at, std::uint32_t value) noexcept;  // faux s'il n'est pas à lui
    [[nodiscard]] std::uint32_t field(Field field) const noexcept { return word(address_ + field); }
    void set_field(Field field, std::uint32_t value) noexcept { set_word(address_ + field, value); }

    // Le fichier, pas encore placé, est entier : ses tables sont dans le module.
    [[nodiscard]] bool well_formed() const;
    // Passe des distances aux adresses, puis l'inverse.
    void place_tables() noexcept { shift_header(address_), shift_tables(address_); }
    void restore_tables() noexcept { shift_tables(0U - address_), shift_header(0U - address_); }

    // Table d'un module placé, bornée à ce que le module peut en contenir.
    [[nodiscard]] Table table(Field field) const noexcept;
    [[nodiscard]] Segment segment(std::uint32_t index) const noexcept;
    void set_segment_begin(std::uint32_t index, std::uint32_t begin) noexcept;
    // Adresse d'une place écrite « segment et distance » (quatre bits, puis 28).
    [[nodiscard]] std::optional<std::uint32_t> resolve(std::uint32_t tag) const noexcept;
    // Texte fini par un zéro, dans le module.
    [[nodiscard]] std::string text(std::uint32_t at) const;

    // Corrige le mot à la place `tag`. Les données initiales, que le module garde, le
    // sont aussi : le jeu peut les recopier lui-même.
    [[nodiscard]] Result relocate_at(std::uint32_t tag, RelocationType type, std::uint32_t symbol, std::uint32_t addend);

    // `offset` : distance au début du module.
    [[nodiscard]] bool contains(std::uint32_t offset, std::uint32_t size) const noexcept { return offset <= size_ && size <= size_ - offset; }

private:
    void shift(std::uint32_t at, std::uint32_t distance) noexcept;
    void shift_header(std::uint32_t distance) noexcept;
    void shift_tables(std::uint32_t distance) noexcept;

    ProcessMemory& memory_;
    std::uint32_t address_;
    std::uint32_t size_;
};

} // namespace ravenemu::n3ds
