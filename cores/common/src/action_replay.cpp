#include "ravenemu/action_replay.hpp"

#include <algorithm>
#include <string>

namespace ravenemu {
namespace {

[[nodiscard]] bool separator(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '+' || c == ',' || c == ';';
}
[[nodiscard]] bool hex(char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
[[nodiscard]] bool all_hex(std::string_view text) noexcept { return std::all_of(text.begin(), text.end(), hex); }
[[nodiscard]] std::uint32_t hex_word(std::string_view digits) noexcept {
    std::uint32_t value = 0;
    for (const char c : digits) {
        const auto digit = c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
        value = value << 4U | static_cast<std::uint32_t>(digit);
    }
    return value;
}
// L'identifiant du jeu en tête d'une liste : code du jeu sur quatre
// caractères, puis CRC32 de l'en-tête (GBATEK).
[[nodiscard]] bool game_id(std::string_view token) noexcept {
    if (token.size() != 13 || token[4] != '-' || !all_hex(token.substr(5))) return false;
    return std::all_of(token.begin(), token.begin() + 4, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    });
}
[[nodiscard]] std::string quoted(std::string_view text) { return "« " + std::string(text) + " »"; }
[[nodiscard]] std::string line_name(std::size_t index) { return "ligne " + std::to_string(index + 1); }
// Le chiffre d'un type, ou les deux d'un type C ou D.
[[nodiscard]] std::string type_name(unsigned type) {
    constexpr std::string_view digits{"0123456789ABCDEF"};
    const std::string last{digits[type & 15U]};
    return type < 0x10 ? last : digits[type >> 4U] + last;
}

// Lignes de paramètres qui suivent un code E de `bytes` octets, sans
// dépassement quand size_t n'a que 32 bits.
[[nodiscard]] std::size_t parameter_lines(std::uint32_t bytes) noexcept {
    return std::size_t{bytes / 8U} + (bytes % 8U != 0 ? 1U : 0U);
}

// Le type d'une ligne : son premier chiffre, ou ses deux premiers pour C et D.
[[nodiscard]] unsigned kind(std::uint32_t word) noexcept {
    const auto high = word >> 28U;
    return high == 0xcU || high == 0xdU ? word >> 24U : high;
}

void check_type(ActionReplayFormat format, unsigned type, const std::string& line) {
    if (type == 0xc4U && format == ActionReplayFormat::ds)
        throw ActionReplayError(line + " : le code C4 donne l'adresse de la liste dans l'appareil, qui n'existe pas ici");
    const auto known = format == ActionReplayFormat::ds
                           ? type <= 0xfU || type == 0xc0U || type == 0xc5U || type == 0xc6U || (type >= 0xd0U && type <= 0xdcU)
                           : type <= 0xeU || type == 0xc0U || (type >= 0xd0U && type <= 0xddU);
    if (!known) throw ActionReplayError(line + " : type de code inconnu (" + type_name(type) + ")");
}
// Sur 3DS, la fin du premier mot d'un code D choisit un second registre, et le
// second mot de D0 et de D2 une autre fin : des ajouts de CTRPluginFramework.
[[nodiscard]] bool extended(unsigned type, std::uint32_t first, std::uint32_t second) noexcept {
    return type >= 0xc0U && ((first & 0xff'ffffU) != 0 || ((type == 0xd0U || type == 0xd2U) && second != 0));
}

void check_lines(const ActionReplayCode& code) {
    const auto& lines = code.lines;
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const auto [first, second] = lines[index];
        const auto type = kind(first);
        check_type(code.format, type, line_name(index));
        if (code.format == ActionReplayFormat::n3ds && extended(type, first, second))
            throw ActionReplayError(line_name(index) + " : variante du type " + type_name(type) + " que RavenCore ne gère pas");
        if (type == 0xeU) {
            const auto needed = parameter_lines(second);
            if (needed > lines.size() - index - 1)
                throw ActionReplayError(line_name(index) + " : il manque des octets après le code E");
            index += needed;
        }
    }
}

// Registres de l'appareil pendant une exécution.
struct Registers {
    std::uint32_t offset{};
    std::uint32_t data{};
    // Une condition fausse par bit, la plus récente au bit 0 : les codes ne
    // s'exécutent que lorsqu'il est nul. 32 niveaux au plus (GBATEK).
    std::uint32_t conditions{};
    bool looping{};
    std::size_t loop_start{};
    std::uint32_t loop_left{};
    std::uint32_t loop_conditions{};

    [[nodiscard]] bool active() const noexcept { return conditions == 0; }
    void push(bool holds) noexcept { conditions = conditions << 1U | (active() && holds ? 0U : 1U); }
    void flush() noexcept { offset = data = conditions = 0; }
};

// Copie de `bytes` octets, par mots puis par octets (GBATEK : LDR et STR, puis
// LDRB et STRB pour la fin).
template <class Read>
void copy(ActionReplayMemory& memory, std::uint32_t to, std::uint32_t bytes, std::uint32_t& steps, Read read) {
    std::uint32_t done = 0;
    for (; bytes - done >= 4 && steps > 0; done += 4, --steps) memory.write(to + done, read(done, 4U), 4);
    for (; done < bytes && steps > 0; ++done, --steps) memory.write(to + done, read(done, 1U), 1);
}

// Octets de paramètres d'un code E : les mots des lignes suivantes, chacun
// petit-boutiste (GBATEK : 44332211 88776655 donne 11 22 33 44 55 66 77 88).
[[nodiscard]] std::uint32_t parameter(const std::vector<std::array<std::uint32_t, 2>>& lines, std::size_t first_line,
                                      std::uint32_t at, unsigned width) noexcept {
    std::uint32_t value = 0;
    for (unsigned byte = 0; byte < width; ++byte) {
        const auto position = at + byte;
        const auto word = lines[first_line + position / 8U][(position / 4U) & 1U];
        value |= (word >> (8U * (position & 3U)) & 0xffU) << (8U * byte);
    }
    return value;
}

// Comparaisons des codes 3 à A.
[[nodiscard]] bool compare(unsigned type, std::uint32_t wanted, std::uint32_t value) noexcept {
    switch (type & 3U) {
    case 3: return wanted > value;   // 3, 7
    case 0: return wanted < value;   // 4, 8
    case 1: return wanted == value;  // 5, 9
    default: return wanted != value; // 6, A
    }
}

// Codes 3 à A : la condition, empilée. DS, v1.54 : une adresse nulle désigne
// [offset], une autre ne s'y ajoute pas.
void condition(Registers& r, ActionReplayMemory& memory, ActionReplayFormat format, unsigned type, std::uint32_t address,
               std::uint32_t second) {
    const auto at = address != 0 && format == ActionReplayFormat::ds ? address : address + r.offset;
    auto holds = false;
    if (r.active()) {
        holds = type <= 0x6 ? compare(type, second, memory.read(at, 4))
                            : compare(type, second & 0xffffU, ~(second >> 16U) & memory.read(at, 2) & 0xffffU);
    }
    r.push(holds);
}

// Codes D3 à DC, sous une condition vraie : offset et datareg.
void data_code(Registers& r, ActionReplayMemory& memory, unsigned type, std::uint32_t second) {
    switch (type) {
    case 0xd3: r.offset = second; break;
    case 0xd4: r.data += second; break;
    case 0xd5: r.data = second; break;
    case 0xd6:
    case 0xd7:
    case 0xd8: {
        const auto width = 4U >> (type - 0xd6U);
        memory.write(second + r.offset, width == 4 ? r.data : r.data & ((1U << (8U * width)) - 1U), width);
        r.offset += width;
        break;
    }
    case 0xd9:
    case 0xda:
    case 0xdb: r.data = memory.read(second + r.offset, 4U >> (type - 0xd9U)); break;
    default: r.offset += second; break;  // DC
    }
}

// NEXT (D1) et NEXT+FLUSH (D2), même sous une condition fausse : ils
// reprennent les conditions du FOR et rendent la ligne suivante, le début de
// la boucle tant qu'elle n'est pas finie. D2 remet ensuite tout à zéro.
[[nodiscard]] std::size_t next_loop(Registers& r, unsigned type, std::size_t next) noexcept {
    if (r.looping) {
        r.conditions = r.loop_conditions;
        if (r.loop_left > 0) {
            --r.loop_left;
            return r.loop_start;
        }
        r.looping = false;
    }
    if (type == 0xd2) r.flush();
    return next;
}

} // namespace

ActionReplayCode parse_action_replay(std::string_view text, ActionReplayFormat format) {
    std::vector<std::uint32_t> words;
    for (std::size_t at = 0; at < text.size();) {
        if (separator(text[at])) {
            ++at;
            continue;
        }
        auto end = at;
        while (end < text.size() && !separator(text[end])) ++end;
        const auto token = text.substr(at, end - at);
        at = end;
        if (game_id(token)) continue;
        if ((token.size() != 8 && token.size() != 16) || !all_hex(token))
            throw ActionReplayError(quoted(token) + " n'est pas un mot de 8 chiffres hexadécimaux");
        words.push_back(hex_word(token.substr(0, 8)));
        if (token.size() == 16) words.push_back(hex_word(token.substr(8)));
        if (words.size() > 2 * action_replay_max_lines)
            throw ActionReplayError("plus de " + std::to_string(action_replay_max_lines) + " lignes");
    }
    if (words.empty()) throw ActionReplayError("aucune ligne");
    if (words.size() % 2 != 0) throw ActionReplayError("la dernière ligne n'a qu'un mot");
    ActionReplayCode code;
    code.format = format;
    code.lines.reserve(words.size() / 2);
    for (std::size_t index = 0; index < words.size(); index += 2) code.lines.push_back({words[index], words[index + 1]});
    check_lines(code);
    return code;
}

void run_action_replay(ActionReplayCode& code, ActionReplayMemory& memory, std::uint32_t& steps, std::uint32_t buttons) {
    const auto& lines = code.lines;
    Registers r;
    for (std::size_t index = 0; index < lines.size() && steps > 0;) {
        --steps;
        const auto [first, second] = lines[index];
        const auto type = kind(first);
        const auto address = first & 0x0fff'ffffU;
        auto next = index + 1;
        if ((first >> 28U) == 0xeU) next += parameter_lines(second);
        // GBATEK : la condition décide de tous les codes, sauf D0, D1 et D2 ;
        // les IF s'empilent même sous une condition fausse.
        if (type >= 0x3 && type <= 0xa) {
            condition(r, memory, code.format, type, address, second);
        } else if (type == 0xc5) {
            // Le compteur avance même quand la condition est fausse (GBATEK).
            ++code.counter;
            r.push((code.counter & second & 0xffffU) == second >> 16U);
        } else if (type == 0xdd) {
            r.push((buttons & second) == second);
        } else if (type == 0xd0) {
            r.conditions >>= 1U;
        } else if (type == 0xd1 || type == 0xd2) {
            next = next_loop(r, type, next);
        } else if (r.active()) {
            switch (type) {
            case 0x0: memory.write(address + r.offset, second, 4); break;
            case 0x1: memory.write(address + r.offset, second & 0xffffU, 2); break;
            case 0x2: memory.write(address + r.offset, second & 0xffU, 1); break;
            case 0xb: r.offset = memory.read(address + r.offset, 4); break;
            case 0xc0:
                // Un FOR met fin à la boucle d'avant ; NEXT reprend ses conditions.
                r.looping = true;
                r.loop_start = next;
                r.loop_left = code.format == ActionReplayFormat::n3ds && second != 0 ? second - 1U : second;
                r.loop_conditions = r.conditions;
                break;
            case 0xc6: memory.write(second, r.offset, 4); break;
            case 0xe:
                copy(memory, address + r.offset, second, steps,
                     [&](std::uint32_t at, unsigned width) { return parameter(lines, index + 1, at, width); });
                break;
            case 0xf: {
                const auto from = r.offset;
                copy(memory, address, second, steps,
                     [&](std::uint32_t at, unsigned width) { return memory.read(from + at, width); });
                break;
            }
            default: data_code(r, memory, type, second); break;  // D3 à DC ; les autres sont refusés
            }
        }
        index = next;
    }
}

void ActionReplayList::set(unsigned index, bool enabled, std::string_view text) {
    if (index >= max_codes)
        throw ActionReplayError("plus de " + std::to_string(max_codes) + " codes");
    if (codes_.size() <= index) codes_.resize(index + 1);
    codes_[index].reset();
    if (enabled) codes_[index] = parse_action_replay(text, format_);
}

bool ActionReplayList::empty() const noexcept {
    return std::none_of(codes_.begin(), codes_.end(), [](const auto& code) { return code.has_value(); });
}

void ActionReplayList::run_on(ActionReplayMemory& memory, std::uint32_t buttons) {
    for (auto& code : codes_) {
        if (!code) continue;
        auto steps = steps_per_code;
        run_action_replay(*code, memory, steps, buttons);
    }
}

} // namespace ravenemu
