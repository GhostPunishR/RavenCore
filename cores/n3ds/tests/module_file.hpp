#pragma once

#include "modules/module_image.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Fabrique un module de code (« CRO0 ») à partir de ce qu'il contient, exporte et importe.
namespace ravenemu::n3ds::testing {

struct ModuleFile {
    enum Segment : std::uint32_t { code = 0, read_only = 1, data = 2, zeroed = 3 };
    // Une place dans un module : segment, et distance au début du segment.
    [[nodiscard]] static constexpr std::uint32_t at(Segment segment, std::uint32_t offset) noexcept { return offset << 4U | segment; }

    struct Patch {
        std::uint32_t place;
        RelocationType type;
        std::uint32_t addend{};
    };
    struct Inside {  // correction vers le module lui-même
        std::uint32_t place;
        RelocationType type;
        Segment target;
        std::uint32_t addend{};
    };
    struct Imports {  // chez un module nommé
        std::vector<std::pair<std::uint32_t, std::vector<Patch>>> by_number, by_place;
    };

    std::string name;
    std::vector<std::uint32_t> code_words, read_only_words, data_words;
    std::uint32_t zeroed_size{};
    std::uint32_t on_unresolved = ModuleImage::nowhere;
    std::vector<std::pair<std::string, std::uint32_t>> exports;
    std::vector<std::uint32_t> numbered_exports;
    std::vector<std::pair<std::string, std::vector<Patch>>> imports;
    std::map<std::string, Imports> module_imports;
    std::vector<Inside> inside;
    std::vector<std::pair<std::uint32_t, std::vector<Patch>>> based;
    // Le programme principal est déjà en place : son fichier ne fait que le situer.
    bool describes_program{};
    // Ce qu'un vrai fichier de programme donne : l'adresse de chaque partie, et une partie
    // de code vide à la fin.
    std::vector<std::uint32_t> program_segments;

    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        using Field = ModuleImage::Field;
        std::vector<std::uint8_t> file(ModuleImage::header_size);
        const auto put = [&file](std::size_t place, std::uint32_t value) {
            if (file.size() < place + 4U) file.resize(place + 4U);
            std::memcpy(file.data() + place, &value, 4);
        };
        const auto append = [&](std::uint32_t value) { put(file.size(), value); };
        const auto here = [&file] { return static_cast<std::uint32_t>(file.size()); };
        const auto append_text = [&](const std::string& text) {
            const auto place = here();
            file.insert(file.end(), text.begin(), text.end());
            file.push_back(0);
            return place;
        };
        const auto align = [&file] { file.resize((file.size() + 15U) / 16U * 16U); };
        // La taille d'une table : son nombre d'entrées, ou d'octets pour un texte.
        const auto table = [&](Field field, std::uint32_t begin, std::size_t count) {
            put(field, begin);
            put(field + 4U, static_cast<std::uint32_t>(count));
        };
        const auto words = [&](const std::vector<std::uint32_t>& values) {
            align();
            const auto begin = here();
            for (const auto value : values) append(value);
            return begin;
        };

        put(Field::magic, ModuleImage::file_magic);
        const auto code_begin = words(code_words), read_only_begin = words(read_only_words);
        const auto code_size = static_cast<std::uint32_t>(code_words.size() * 4U);
        const auto read_only_size = static_cast<std::uint32_t>(read_only_words.size() * 4U);
        const auto data_size = static_cast<std::uint32_t>(data_words.size() * 4U);
        put(Field::on_unresolved, on_unresolved);
        const auto name_begin = append_text(name);
        table(Field::module_name, name_begin, name.size() + 1U);
        put(Field::name_offset, name_begin);

        const auto text_begin = here();
        std::vector<std::uint32_t> export_names, import_names, module_names;
        for (const auto& [text, place] : exports) export_names.push_back(append_text(text));
        table(Field::export_strings, text_begin, here() - text_begin);
        const auto import_text_begin = here();
        for (const auto& [text, patches] : imports) import_names.push_back(append_text(text));
        for (const auto& [text, wanted] : module_imports) module_names.push_back(append_text(text));
        table(Field::import_strings, import_text_begin, here() - import_text_begin);

        align();
        table(Field::named_exports, here(), exports.size());
        for (std::size_t index = 0; index < exports.size(); ++index) append(export_names[index]), append(exports[index].second);
        table(Field::indexed_exports, here(), numbered_exports.size());
        for (const auto place : numbered_exports) append(place);

        // Les corrections des imports se suivent ; chaque import en garde la première.
        const auto list_begin = here();
        const auto patch_list = [&](const std::vector<Patch>& patches) {
            const auto begin = here();
            for (std::size_t index = 0; index < patches.size(); ++index) {
                append(patches[index].place);
                append(static_cast<std::uint32_t>(patches[index].type) | (index + 1U == patches.size() ? 0x100U : 0U));
                append(patches[index].addend);
            }
            return begin;
        };
        std::vector<std::uint32_t> named_lists;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> numbered, placed;
        for (const auto& [text, patches] : imports) named_lists.push_back(patch_list(patches));
        for (const auto& [text, wanted] : module_imports) {
            for (const auto& [number, patches] : wanted.by_number) numbered.emplace_back(number, patch_list(patches));
            for (const auto& [place, patches] : wanted.by_place) placed.emplace_back(place, patch_list(patches));
        }
        table(Field::import_relocations, list_begin, (here() - list_begin) / 12U);
        table(Field::named_imports, here(), imports.size());
        for (std::size_t index = 0; index < imports.size(); ++index) append(import_names[index]), append(named_lists[index]);
        const auto numbered_begin = here();
        table(Field::indexed_imports, numbered_begin, numbered.size());
        for (const auto& [number, list] : numbered) append(number), append(list);
        const auto placed_begin = here();
        table(Field::anonymous_imports, placed_begin, placed.size());
        for (const auto& [place, list] : placed) append(place), append(list);
        table(Field::import_modules, here(), module_imports.size());
        std::uint32_t number_index = 0, place_index = 0, module_index = 0;
        for (const auto& [text, wanted] : module_imports) {
            append(module_names[module_index++]);
            append(numbered_begin + 8U * number_index);
            append(static_cast<std::uint32_t>(wanted.by_number.size()));
            append(placed_begin + 8U * place_index);
            append(static_cast<std::uint32_t>(wanted.by_place.size()));
            number_index += static_cast<std::uint32_t>(wanted.by_number.size());
            place_index += static_cast<std::uint32_t>(wanted.by_place.size());
        }

        table(Field::internal_relocations, here(), inside.size());
        for (const auto& [place, type, target, addend] : inside) {
            append(place);
            append(static_cast<std::uint32_t>(type) | static_cast<std::uint32_t>(target) << 8U);
            append(addend);
        }
        std::vector<std::uint32_t> based_lists;
        const auto based_begin = here();
        for (const auto& [base, patches] : based) based_lists.push_back(patch_list(patches));
        table(Field::based_relocation_list, based_begin, (here() - based_begin) / 12U);
        table(Field::based_relocations, here(), based.size());
        for (std::size_t index = 0; index < based.size(); ++index) append(based_lists[index]), append(based[index].first);

        const auto data_begin = words(data_words);
        align();
        table(Field::segments, here(), program_segments.empty() ? 4U : 5U);
        const auto segment = [&](std::uint32_t begin, std::uint32_t size, Segment type) {
            append(!describes_program ? begin : type < program_segments.size() ? program_segments[type] : 0U), append(size), append(type);
        };
        segment(code_begin, code_size, code);
        segment(read_only_begin, read_only_size, read_only);
        segment(data_begin, data_size, data);
        segment(0, zeroed_size, zeroed);
        if (!program_segments.empty()) append(0), append(0), append(code);
        put(Field::code, code_begin), put(Field::code + 4U, code_size);
        put(Field::data, data_begin), put(Field::data + 4U, data_size);

        file.resize((file.size() + page_size - 1U) / page_size * page_size, 0xcc);
        put(Field::file_size, static_cast<std::uint32_t>(file.size()));
        return file;
    }
};

} // namespace ravenemu::n3ds::testing
