#include "modules/module_image.hpp"

#include <algorithm>
#include <span>

namespace ravenemu::n3ds {
namespace {

using Field = ModuleImage::Field;

struct TableFormat {
    Field field;
    std::uint32_t entry_size;
};
constexpr std::array<TableFormat, 14> tables{{
    {Field::segments, 12},
    {Field::named_exports, 8},
    {Field::indexed_exports, 4},
    {Field::export_strings, 1},
    {Field::export_tree, 8},
    {Field::import_modules, 20},
    {Field::import_relocations, 12},
    {Field::named_imports, 8},
    {Field::indexed_imports, 8},
    {Field::anonymous_imports, 8},
    {Field::import_strings, 1},
    {Field::based_relocations, 8},
    {Field::internal_relocations, 12},
    {Field::based_relocation_list, 12},
}};
// Places de l'en-tête qui ne sont pas des tables.
constexpr std::array<Field, 4> lone_places{Field::name_offset, Field::code, Field::data, Field::module_name};

} // namespace

std::uint32_t ModuleImage::word(std::uint32_t at) const noexcept {
    std::array<std::uint8_t, 4> bytes{};
    if (!memory_.peek(at, bytes)) return 0;
    return bytes[0] | std::uint32_t{bytes[1]} << 8U | std::uint32_t{bytes[2]} << 16U | std::uint32_t{bytes[3]} << 24U;
}

bool ModuleImage::set_word(std::uint32_t at, std::uint32_t value) noexcept {
    const std::array<std::uint8_t, 4> bytes{static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8U),
                                            static_cast<std::uint8_t>(value >> 16U), static_cast<std::uint8_t>(value >> 24U)};
    return memory_.poke(at, bytes);
}

ModuleImage::Table ModuleImage::table(Field field) const noexcept {
    const auto entry_size = std::ranges::find(tables, field, &TableFormat::field)->entry_size;
    const auto begin = word(address_ + field), offset = begin - address_;
    const auto room = offset < size_ ? (size_ - offset) / entry_size : 0U;
    return {begin, std::min(word(address_ + field + 4U), room), entry_size};
}

void ModuleImage::shift(std::uint32_t at, std::uint32_t distance) noexcept {
    // Zéro : rien de situé. Une adresse n'est jamais nulle, l'opération se défait donc.
    if (const auto value = word(at); value != 0) set_word(at, value + distance);
}

void ModuleImage::shift_header(std::uint32_t distance) noexcept {
    for (const auto field : lone_places) shift(address_ + field, distance);
    for (const auto& format : tables) shift(address_ + format.field, distance);
}

// L'en-tête, lui, situe déjà les tables par leur adresse.
void ModuleImage::shift_tables(std::uint32_t distance) noexcept {
    // Dans une entrée, le mot qui situe autre chose.
    struct Place {
        Field table;
        std::uint32_t at;
    };
    constexpr std::array<Place, 9> places{{
        {Field::named_exports, 0},
        {Field::named_imports, 0},
        {Field::named_imports, 4},
        {Field::indexed_imports, 4},
        {Field::anonymous_imports, 4},
        {Field::import_modules, 0},
        {Field::import_modules, 4},
        {Field::import_modules, 12},
        {Field::based_relocations, 0},
    }};
    for (const auto& [field, at] : places) {
        const auto entries = table(field);
        for (std::uint32_t index = 0; index < entries.count; ++index) shift(entries.at(index) + at, distance);
    }
}

bool ModuleImage::well_formed() const {
    if (size_ < header_size || field(Field::magic) != file_magic || field(Field::file_size) > size_) return false;
    for (const auto& [name, entry_size] : tables) {
        const auto begin = field(name), count = word(address_ + name + 4U);
        if (count != 0 && (begin >= size_ || count > (size_ - begin) / entry_size)) return false;
    }
    return word(address_ + Field::segments + 4U) <= largest_segment_count;
}

ModuleImage::Segment ModuleImage::segment(std::uint32_t index) const noexcept {
    const auto entry = table(Field::segments).at(index);
    return {word(entry), word(entry + 4U), static_cast<SegmentType>(word(entry + 8U))};
}

void ModuleImage::set_segment_begin(std::uint32_t index, std::uint32_t begin) noexcept {
    set_word(table(Field::segments).at(index), begin);
}

std::optional<std::uint32_t> ModuleImage::resolve(std::uint32_t tag) const noexcept {
    const auto index = tag & 0xfU;
    if (tag == nowhere || index >= table(Field::segments).count) return std::nullopt;
    return segment(index).begin + (tag >> 4U);
}

std::string ModuleImage::text(std::uint32_t at) const {
    std::string found;
    for (auto room = at - address_ < size_ ? size_ - (at - address_) : 0U; room != 0;) {
        std::array<std::uint8_t, 64> bytes{};
        const auto part = std::span{bytes}.first(std::min<std::size_t>(room, bytes.size()));
        if (!memory_.peek(at, part)) break;
        const auto end = std::ranges::find(part, std::uint8_t{0});
        found.append(part.begin(), end);
        if (end != part.end()) break;
        at += static_cast<std::uint32_t>(part.size());
        room -= static_cast<std::uint32_t>(part.size());
    }
    return found;
}

Result ModuleImage::relocate_at(std::uint32_t tag, RelocationType type, std::uint32_t symbol, std::uint32_t addend) {
    if (type == RelocationType::none) return result::success;
    const auto place = resolve(tag).value_or(0);
    auto value = word(place);
    if (const auto done = relocate({type, place, symbol, addend}, value); result::failed(done)) return done;
    if (!set_word(place, value))
        return result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::ro, result::invalid_address_value);
    if (segment(tag & 0xfU).type == SegmentType::data && (tag >> 4U) < segment(tag & 0xfU).size)
        set_word(field(Field::data) + (tag >> 4U), value);
    return result::success;
}

} // namespace ravenemu::n3ds
