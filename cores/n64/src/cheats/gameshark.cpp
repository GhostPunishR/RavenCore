#include "cheats/gameshark.hpp"

#include <algorithm>
#include <string>

namespace ravenemu::n64 {
namespace {

constexpr std::uint8_t repeat = 0x50;
constexpr std::uint8_t write_mask = 0xFE; // le bit 0 d'un type donne sa largeur
constexpr std::uint8_t button_bit = 0x08;
constexpr std::uint8_t different_bit = 0x02;

[[nodiscard]] bool is_button_write(std::uint8_t type) noexcept { return (type & write_mask) == 0x88; }
[[nodiscard]] bool is_write(std::uint8_t type) noexcept {
    const auto kind = type & write_mask;
    return kind == 0x80 || kind == 0xA0 || is_button_write(type);
}
[[nodiscard]] bool is_condition(std::uint8_t type) noexcept { return (type & 0xF4U) == 0xD0; }
[[nodiscard]] bool is_boot_write(std::uint8_t type) noexcept { return (type & write_mask) == 0xF0; }
constexpr std::uint8_t disable_expansion_pak = 0xEE;
// Ces lignes règlent l'appareil : son accroche, son point d'entrée, sa mémoire.
[[nodiscard]] bool is_device_setting(std::uint8_t type) noexcept { return type == 0x20 || type == 0xCC || type == 0xDE || type == 0xFF; }

[[nodiscard]] bool separator(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '+' || c == ',' || c == ';';
}
[[nodiscard]] int digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    const int letter = c | 0x20;
    return letter >= 'a' && letter <= 'f' ? letter - 'a' + 10 : -1;
}
[[nodiscard]] std::uint32_t number(std::string_view digits) {
    std::uint32_t value = 0;
    for (const char c : digits) {
        if (digit(c) < 0) throw GameSharkError("« " + std::string{digits} + " » n'est pas un nombre hexadécimal");
        value = (value << 4U) | static_cast<std::uint32_t>(digit(c));
    }
    return value;
}

// Le prochain mot du texte, retiré de celui-ci ; vide à la fin.
[[nodiscard]] std::string_view next_word(std::string_view& text) noexcept {
    const auto begin = std::ranges::find_if_not(text, separator);
    const auto end = std::find_if(begin, text.end(), separator);
    const auto start = static_cast<std::size_t>(begin - text.begin());
    const auto word = text.substr(start, static_cast<std::size_t>(end - begin));
    text.remove_prefix(start + word.size());
    return word;
}

void check_line(const GameSharkCode& code, std::size_t index) {
    const auto type = code[index].type;
    const auto where = "ligne " + std::to_string(index + 1) + " : ";
    if (type == repeat) {
        if (index + 1 == code.size() || !is_write(code[index + 1].type)) throw GameSharkError(where + "un code 50 répète l'écriture de la ligne suivante, absente ici");
        return;
    }
    if (is_condition(type) && index + 1 == code.size()) throw GameSharkError(where + "une condition sans rien après elle");
    if (is_write(type) || is_condition(type) || is_boot_write(type) || is_device_setting(type) || type == disable_expansion_pak) return;
    constexpr std::string_view digits{"0123456789ABCDEF"};
    throw GameSharkError(where + "type de code inconnu, " + std::string{digits[type >> 4U], digits[type & 15U]});
}

[[nodiscard]] std::uint16_t read(const Rdram& memory, std::uint32_t address, bool wide) noexcept {
    return wide ? memory.read<std::uint16_t>(address & ~1U) : memory.read<std::uint8_t>(address);
}
void write(Rdram& memory, std::uint32_t address, std::uint16_t value, bool wide) noexcept {
    if (wide) memory.write<std::uint16_t>(address & ~1U, value);
    else memory.write<std::uint8_t>(address, static_cast<std::uint8_t>(value));
}

[[nodiscard]] bool holds(const GameSharkLine& line, const Rdram& memory, bool button) noexcept {
    if ((line.type & button_bit) != 0 && !button) return false;
    const bool wide = (line.type & 1U) != 0;
    const auto expected = wide ? line.value : static_cast<std::uint16_t>(line.value & 0xFFU);
    return (read(memory, line.address, wide) == expected) == ((line.type & different_bit) == 0);
}

void run_code(const GameSharkCode& code, Rdram& memory, bool button) noexcept {
    bool allowed = true; // les conditions rencontrées depuis la dernière écriture
    std::uint32_t count = 1, address_step = 0;
    std::uint16_t value_step = 0;
    for (const auto& line : code) {
        if (is_condition(line.type)) {
            allowed = allowed && holds(line, memory, button);
        } else if (line.type == repeat) {
            count = (line.address >> 8U) & 0xFFU;
            address_step = line.address & 0xFFU;
            value_step = line.value;
        } else {
            if (allowed && is_write(line.type) && (button || !is_button_write(line.type))) {
                for (std::uint32_t i = 0; i < count; ++i)
                    write(memory, line.address + i * address_step, static_cast<std::uint16_t>(line.value + i * value_step), (line.type & 1U) != 0);
            }
            allowed = true;
            count = 1;
            address_step = 0;
            value_step = 0;
        }
    }
}

} // namespace

GameSharkCode parse_gameshark(std::string_view text) {
    GameSharkCode code;
    for (auto word = next_word(text); !word.empty(); word = next_word(text)) {
        auto value = std::string_view{};
        if (word.size() == 12) {
            value = word.substr(8);
            word = word.substr(0, 8);
        } else {
            value = next_word(text);
        }
        if (word.size() != 8 || value.size() != 4) throw GameSharkError("ligne " + std::to_string(code.size() + 1) + " : il faut 8 puis 4 chiffres hexadécimaux");
        if (code.size() == gameshark_max_lines) throw GameSharkError("trop de lignes");
        const auto first = number(word);
        code.push_back({static_cast<std::uint8_t>(first >> 24U), first & 0xFFFFFFU, static_cast<std::uint16_t>(number(value))});
    }
    if (code.empty()) throw GameSharkError("aucune ligne");
    for (std::size_t index = 0; index < code.size(); ++index) check_line(code, index);
    return code;
}

void GameShark::set(std::size_t index, bool enabled, std::string_view text) {
    codes_.erase(index);
    if (enabled) codes_.emplace(index, parse_gameshark(text));
}

bool GameShark::patches_boot() const noexcept {
    return std::ranges::any_of(codes_, [](const auto& entry) {
        return std::ranges::any_of(entry.second, [](const GameSharkLine& line) { return is_boot_write(line.type) || line.type == disable_expansion_pak; });
    });
}

void GameShark::patch_boot(Rdram& memory) const noexcept {
    // La taille de la mémoire, là où le système des jeux la lit.
    constexpr std::uint32_t memory_size_address = 0x318;
    for (const auto& [index, code] : codes_) {
        for (const auto& line : code) {
            if (is_boot_write(line.type)) write(memory, line.address, line.value, (line.type & 1U) != 0);
            if (line.type == disable_expansion_pak) memory.write<std::uint32_t>(memory_size_address, Rdram::standard_size);
        }
    }
}

void GameShark::run(Rdram& memory, bool button) const noexcept {
    for (const auto& [index, code] : codes_) run_code(code, memory, button);
}

} // namespace ravenemu::n64
