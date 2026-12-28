#include "cartridge/threedsx.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t magic = 0x5853'4433;  // « 3DSX »
constexpr std::uint32_t header_size = 0x20;
constexpr std::uint32_t extended_header_size = 0x2c;
constexpr std::uint32_t relocation_header_size = 8;
constexpr std::uint32_t homebrew_memory = 64U << 20U;

// Une table de relocations : « sauter n mots, en ajuster m », répété. Chaque mot
// à ajuster contient une adresse comptée depuis le début du programme ; ses
// quatre bits hauts disent comment l'écrire.
class Relocator {
public:
    Relocator(Program& program, std::uint32_t base) noexcept : program_(program), base_(base) {}

    void apply(Segment& segment, std::span<const std::uint8_t> table, bool relative) const {
        std::size_t position = 0;
        for (std::size_t entry = 0; entry < table.size(); entry += 4) {
            position += std::size_t{little_endian<std::uint16_t>(table, entry)} * 4U;
            const std::size_t end = position + std::size_t{little_endian<std::uint16_t>(table, entry + 2)} * 4U;
            if (end > segment.bytes.size()) throw FileError("Programme .3dsx abîmé : relocation hors du programme.");
            for (; position < end; position += 4) patch(segment, position, relative);
        }
    }

private:
    void patch(Segment& segment, std::size_t position, bool relative) const {
        const auto original = little_endian<std::uint32_t>(segment.bytes, position);
        const auto kind = original >> 28U;
        const auto target = original & 0x0fff'ffffU;
        const auto program_size = std::uint64_t{program_.data.address} + program_.data.size - base_;
        if (target > program_size || kind > (relative ? 1U : 0U))
            throw FileError("Programme .3dsx abîmé : relocation inconnue.");
        auto value = base_ + target;
        if (relative) value -= segment.address + static_cast<std::uint32_t>(position);
        if (kind == 1) value &= 0x7fff'ffffU;  // décalage sur 31 bits des tables d'exceptions
        for (unsigned index = 0; index < 4; ++index)
            segment.bytes[position + index] = static_cast<std::uint8_t>(value >> (8U * index));
    }

    Program& program_;
    std::uint32_t base_;
};

} // namespace

bool is_3dsx(const FileView& file) {
    return file.size() >= header_size && little_endian<std::uint32_t>(file.bytes(0, 4), 0) == magic;
}

Program read_3dsx(const FileView& file, std::uint32_t base) {
    const auto header = file.bytes(0, header_size);
    const std::uint32_t whole_header = little_endian<std::uint16_t>(header, 4);
    if (whole_header < header_size || little_endian<std::uint16_t>(header, 6) != relocation_header_size)
        throw FileError("Version de .3dsx inconnue.");

    Program program;
    program.homebrew = true;
    program.stack_size = 0x8000;
    program.application_memory = homebrew_memory;
    program.priority = 0x30;

    std::uint64_t position = std::uint64_t{whole_header} + 3U * relocation_header_size;
    std::uint64_t address = base;
    const std::uint32_t bss = little_endian<std::uint32_t>(header, 0x1c);
    const std::array segments{&program.code, &program.read_only, &program.data};
    for (std::size_t index = 0; index < segments.size(); ++index) {
        auto& segment = *segments[index];
        const auto size = little_endian<std::uint32_t>(header, 0x10 + index * 4);
        const auto zeroes = index == 2 ? bss : 0U;
        const auto end = address + page_aligned(size);
        if (zeroes > size || end > code_area_end) throw FileError("Programme .3dsx abîmé ou trop grand.");
        segment.address = static_cast<std::uint32_t>(address);
        segment.size = static_cast<std::uint32_t>(end - address);
        segment.bytes = file.bytes(position, size - zeroes);
        position += size - zeroes;
        address = end;
    }

    const auto counts = file.bytes(whole_header, 3U * relocation_header_size);
    const Relocator relocator{program, base};
    for (std::size_t index = 0; index < segments.size(); ++index) {
        for (const bool relative : {false, true}) {
            const std::uint64_t size = std::uint64_t{little_endian<std::uint32_t>(counts, index * 8 + (relative ? 4 : 0))} * 4U;
            relocator.apply(*segments[index], file.bytes(position, size), relative);
            position += size;
        }
    }

    if (whole_header >= extended_header_size) {
        const auto extension = file.bytes(header_size, extended_header_size - header_size);
        const auto icon = little_endian<std::uint32_t>(extension, 0);
        const auto icon_size = little_endian<std::uint32_t>(extension, 4);
        if (icon != 0 && icon_size != 0) program.icon = file.part(icon, icon_size);
        const auto romfs = little_endian<std::uint32_t>(extension, 8);
        if (romfs != 0) program.romfs = file.part(romfs, file.size() - std::min<std::uint64_t>(romfs, file.size()));
    }
    return program;
}

} // namespace ravenemu::n3ds
