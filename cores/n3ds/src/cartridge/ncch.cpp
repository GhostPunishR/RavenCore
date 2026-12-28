#include "cartridge/ncch.hpp"

#include "cartridge/code_compression.hpp"
#include "cartridge/exefs.hpp"
#include "cartridge/romfs.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t magic = 0x4843'434e;  // « NCCH »
constexpr std::uint32_t header_size = 0x200;
constexpr std::uint32_t extended_header_size = 0x400;  // sans la seconde moitié, qui borne la première
constexpr std::uint32_t largest_program = code_area_end - code_area_begin;
constexpr std::uint8_t no_crypto = 1U << 2U;

// Les parties du contenu, d'après son en-tête.
class Container {
public:
    explicit Container(const FileView& file) : file_(file), header_(file.bytes(0, header_size)) {
        if (header_[0x18e] > 8) throw FileError("Contenu 3DS (NCCH) abîmé.");
        exefs_ = region(0x1a0);
        romfs_ = region(0x1b0);
        if (little_endian<std::uint32_t>(header_, 0x180) != 0) extended_ = file.bytes(header_size, extended_header_size);
    }

    [[nodiscard]] std::uint64_t program_id() const { return little_endian<std::uint64_t>(header_, 0x118); }
    [[nodiscard]] const FileView& exefs() const noexcept { return exefs_; }
    [[nodiscard]] const FileView& romfs() const noexcept { return romfs_; }
    // En-tête étendu, ses adresses comptées comme dans GBATEK, depuis 200h.
    [[nodiscard]] bool has_program() const noexcept { return !extended_.empty() && !exefs_.empty(); }
    [[nodiscard]] std::uint8_t extended8(std::size_t address) const { return extended_[address - header_size]; }
    [[nodiscard]] std::uint32_t extended32(std::size_t address) const {
        return little_endian<std::uint32_t>(extended_, address - header_size);
    }

    // Les outils de déchiffrement ne corrigent pas tous l'en-tête : on juge sur le
    // contenu. L'en-tête étendu répète l'identifiant du titre (GBATEK, « Special
    // Cases ») ; l'ExeFS et le RomFS se reconnaissent à leur début.
    [[nodiscard]] bool encrypted() const {
        if ((header_[0x18f] & no_crypto) != 0) return false;
        if (!extended_.empty() && little_endian<std::uint64_t>(extended_, 0x200) != program_id()) return true;
        if (!exefs_.empty() && !is_plausible_exefs(exefs_)) return true;
        return !romfs_.empty() && !is_romfs(romfs_);
    }

private:
    [[nodiscard]] FileView region(std::size_t field) const {
        const auto unit = std::uint64_t{0x200} << header_[0x18e];
        const auto size = little_endian<std::uint32_t>(header_, field + 4) * unit;
        return size == 0 ? FileView{} : file_.part(little_endian<std::uint32_t>(header_, field) * unit, size);
    }

    const FileView& file_;
    std::vector<std::uint8_t> header_;
    std::vector<std::uint8_t> extended_;
    FileView exefs_;
    FileView romfs_;
};

// Mémoire des applications selon le mode demandé (GBATEK, « Flag0 »), en Mio.
std::uint32_t application_memory(unsigned mode) noexcept {
    constexpr std::array<std::uint32_t, 6> megabytes{64, 64, 96, 80, 72, 32};
    return (mode < megabytes.size() ? megabytes[mode] : megabytes[0]) << 20U;
}

// Version du noyau demandée, dans les « descripteurs » 1111110xxxxx (GBATEK, « ARM11
// Kernel Capability Descriptors »), ou 0. La mémoire linéaire a changé
// d'adresse à la version 2.44.
bool uses_old_linear_memory(const Container& container) {
    constexpr std::uint32_t first_new_version = 2U << 8U | 44U;
    for (std::size_t field = 0x570; field < 0x5e0; field += 4)
        if (const auto descriptor = container.extended32(field); descriptor >> 25U == 0b111'1110U)
            return (descriptor & 0xffffU) < first_new_version;
    return false;
}

// Une des trois parties du .code, décrite à `field` : adresse, pages, octets.
// Les pages se suivent dans le fichier ; `position` avance de l'une à l'autre.
Segment read_segment(const Container& container, std::size_t field, std::span<const std::uint8_t> code,
                     std::uint64_t& position, std::uint32_t zeroes) {
    Segment segment;
    segment.address = container.extended32(field);
    const std::uint64_t pages = std::uint64_t{container.extended32(field + 4)} * page_size;
    const std::uint64_t size = container.extended32(field + 8);
    const std::uint64_t whole = page_aligned(size + zeroes);
    if (segment.address % page_size != 0 || size > pages || (size != 0 && position + size > code.size()) ||
        (whole != 0 && (segment.address < code_area_begin || segment.address + whole > code_area_end)))
        throw FileError("Programme 3DS abîmé : ses parties sortent de sa mémoire.");
    segment.size = static_cast<std::uint32_t>(whole);
    if (size != 0) {
        const auto bytes = code.subspan(static_cast<std::size_t>(position), static_cast<std::size_t>(size));
        segment.bytes.assign(bytes.begin(), bytes.end());
    }
    position += pages;
    return segment;
}

bool overlap(const Segment& first, const Segment& second) noexcept {
    return first.address < second.address + second.size && second.address < first.address + first.size;
}

} // namespace

bool is_ncch(const FileView& file) {
    return file.size() >= header_size && little_endian<std::uint32_t>(file.bytes(0x100, 4), 0) == magic;
}

Program read_ncch(const FileView& file) {
    const Container container{file};
    if (container.encrypted()) throw EncryptedFileError();
    if (!container.has_program()) throw FileError("Ce fichier 3DS ne contient pas de programme.");

    const auto code_file = exefs_file(container.exefs(), ".code");
    if (code_file.empty() || code_file.size() > largest_program) throw FileError("Ce fichier 3DS ne contient pas de programme.");
    auto code = code_file.bytes(0, code_file.size());
    if ((container.extended8(0x20d) & 1U) != 0) code = decompress_code(std::move(code), largest_program);

    Program program;
    for (std::size_t index = 0; index < 8 && container.extended8(0x200 + index) != 0; ++index)
        program.title += static_cast<char>(container.extended8(0x200 + index));
    program.id = container.program_id();
    std::uint64_t position = 0;
    program.code = read_segment(container, 0x210, code, position, 0);
    program.read_only = read_segment(container, 0x220, code, position, 0);
    program.data = read_segment(container, 0x230, code, position, container.extended32(0x23c));
    if (program.code.size == 0 || overlap(program.code, program.read_only) || overlap(program.code, program.data) ||
        overlap(program.read_only, program.data))
        throw FileError("Programme 3DS abîmé : ses parties se recouvrent.");

    program.stack_size = container.extended32(0x21c);
    program.save_size = container.extended32(0x3c0);
    program.application_memory = application_memory(container.extended8(0x40e) >> 4U);
    program.old_linear_memory = uses_old_linear_memory(container);
    program.priority = std::min<std::uint8_t>(container.extended8(0x40f), 63);
    if (!container.romfs().empty()) program.romfs = romfs_files(container.romfs());
    program.icon = exefs_file(container.exefs(), "icon");
    return program;
}

} // namespace ravenemu::n3ds
