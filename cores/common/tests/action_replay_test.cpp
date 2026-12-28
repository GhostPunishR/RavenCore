#include "ravenemu/action_replay.hpp"

#include "check.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

/**
 * Codes Action Replay DS (GBATEK, « DS Cart Cheat Action Replay DS ») : leur
 * lecture, puis chaque type de code sur une mémoire de test. Puis ce qui en
 * distingue les codes de la 3DS.
 */
namespace {

using namespace ravenemu;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

// 64 Kio à partir de 0x02000000, remplis de `fill` ; ailleurs, rien. Une
// adresse non alignée est arrondie en dessous.
class TestMemory final : public ActionReplayMemory {
public:
    static constexpr std::uint32_t base = 0x0200'0000U;
    explicit TestMemory(std::uint8_t fill = 0) : bytes(0x10000, fill) {}
    std::uint32_t read(std::uint32_t address, unsigned width) override {
        const auto at = (address & ~(width - 1U)) - base;
        if (at > bytes.size() - width) return 0;
        std::uint32_t value = 0;
        std::memcpy(&value, &bytes[at], width);
        return value;
    }
    void write(std::uint32_t address, std::uint32_t value, unsigned width) override {
        ++writes;
        const auto at = (address & ~(width - 1U)) - base;
        if (at <= bytes.size() - width) std::memcpy(&bytes[at], &value, width);
    }
    [[nodiscard]] std::uint32_t word(std::uint32_t address) { return read(address, 4); }
    void set(std::uint32_t address, std::uint32_t value, unsigned width = 4) {
        const auto before = writes;
        write(address, value, width);
        writes = before;
    }

    std::vector<std::uint8_t> bytes;
    unsigned writes = 0;
};

// Un code 3DS.
void run_3ds(TestMemory& memory, const std::string& text, std::uint32_t buttons = 0) {
    auto code = parse_action_replay(text, ActionReplayFormat::n3ds);
    std::uint32_t steps = 1U << 20U;
    run_action_replay(code, memory, steps, buttons);
}

// Une exécution de `text`, sans limite d'étapes qui compte ; rend les étapes faites.
std::uint32_t run(TestMemory& memory, const std::string& text) {
    auto code = parse_action_replay(text);
    std::uint32_t steps = 1U << 20U;
    run_action_replay(code, memory, steps);
    return (1U << 20U) - steps;
}

void parse_test() {
    const auto one = parse_action_replay("02000000 12345678");
    check(one.lines.size() == 1 && one.lines[0][0] == 0x0200'0000U && one.lines[0][1] == 0x1234'5678U, "une ligne");
    const auto joined = parse_action_replay("0200000012345678");
    check(joined.lines.size() == 1 && joined.lines[0][1] == 0x1234'5678U, "ligne sans espace");
    const auto list = parse_action_replay("ADAF-8B7C9E35\n02000000 0000abcd+12000004 0000FFFF ; 22000006,000000aa\r\n");
    check(list.lines.size() == 3 && list.lines[0][1] == 0xabcdU && list.lines[2][0] == 0x2200'0006U,
          "identifiant du jeu ignoré ; séparateurs, minuscules");
    check(parse_action_replay("E2000000 00000008 DF000000 C4000000").lines.size() == 2,
          "les octets d'un code E ne sont pas des codes");
    check(parse_action_replay("C0000000 00000001 C5000000 00010001 C6000000 02000000 DC000000 00000004").lines.size() == 4,
          "C0, C5, C6 et DC acceptés");

    const auto refused = [](const char* text, const char* why) {
        expect_failure<ActionReplayError>([&] { static_cast<void>(parse_action_replay(text)); }, why);
    };
    refused("", "aucune ligne");
    refused(" + \n", "séparateurs seuls");
    refused("0200000 12345678", "mot de 7 chiffres");
    refused("02000000 1234567G", "chiffre non hexadécimal");
    refused("02000000", "ligne d'un seul mot");
    refused("02000000 12345678 22000000", "dernière ligne incomplète");
    refused("C1000000 00000000", "code C1 inconnu");
    refused("C7000000 00000000", "code C7 inconnu");
    refused("DD000000 00000000", "code DD inconnu");
    refused("C4000000 00000000", "code C4 refusé");
    try {
        static_cast<void>(parse_action_replay("02000000 00000000 C4000000 00000000"));
        check(false, "code C4 refusé");
    } catch (const ActionReplayError& error) {
        check(std::string_view{error.what()}.starts_with("ligne 2 : le code C4"), "code C4 : sa raison, et sa ligne");
    }
    refused("E2000000 00000009 11111111 22222222", "code E : octets manquants");
    refused("E2000000 00000001", "code E sans ligne d'octets");
    refused("E2000000 FFFFFFFF 11111111 22222222", "code E de 4 Gio : octets manquants, sans dépassement");
    std::string long_text;
    for (std::size_t line = 0; line <= action_replay_max_lines; ++line) long_text += "02000000 00000000\n";
    refused(long_text.c_str(), "trop de lignes");
    long_text.resize(long_text.size() - 18);
    check(parse_action_replay(long_text).lines.size() == action_replay_max_lines, "4096 lignes acceptées");
}

// Codes 0, 1 et 2 : mot, demi-mot, octet, à l'adresse plus offset (D3).
void write_test() {
    TestMemory memory{0xee};
    run(memory, "D3000000 02000100 00000010 11223344 10000014 5566AABB 20000016 778899CC");
    check(memory.word(0x0200'0110U) == 0x1122'3344U, "code 0 : un mot");
    check(memory.word(0x0200'0114U) == 0xeecc'aabbU, "code 1 : un demi-mot ; code 2 : un octet");
    check(memory.word(0x0200'0118U) == 0xeeee'eeeeU, "rien d'autre");
    run(memory, "02000200 01020304");
    check(memory.word(0x0200'0200U) == 0x0102'0304U, "sans offset, l'adresse du code");
}

// Codes 3 à A, ENDIF ; une adresse nulle désigne [offset] (v1.54).
void condition_test() {
    TestMemory memory;
    memory.set(0x0200'0000U, 0x0034'1205U);
    const auto writes_if = [&](const std::string& condition) {
        memory.set(0x0200'0100U, 0);
        run(memory, condition + " 02000100 00000001 D0000000 00000000");
        return memory.word(0x0200'0100U) == 1;
    };
    check(writes_if("32000000 00341206") && !writes_if("32000000 00341205"), "3 : Y > mot");
    check(writes_if("42000000 00341204") && !writes_if("42000000 00341205"), "4 : Y < mot");
    check(writes_if("52000000 00341205") && !writes_if("52000000 00341204"), "5 : Y = mot");
    check(writes_if("62000000 00341204") && !writes_if("62000000 00341205"), "6 : Y <> mot");
    check(writes_if("92000000 FF000005") && !writes_if("92000000 00000005"), "9 : masque ZZZZ inversé");
    check(writes_if("72000000 FF000006") && !writes_if("72000000 FF000005"), "7 : YYYY > demi-mot masqué");
    check(writes_if("82000000 FF000004") && !writes_if("82000000 FF000005"), "8 : YYYY < demi-mot masqué");
    check(writes_if("A2000000 FF000004") && !writes_if("A2000000 FF000005"), "A : YYYY <> demi-mot masqué");
    check(writes_if("92000002 00000034") && !writes_if("92000002 00001205"), "demi-mot du haut");
    check(writes_if("D3000000 02000000 50000000 00341205 D3000000 00000000") &&
              !writes_if("D3000000 02000004 50000000 00341205 D3000000 00000000"),
          "adresse nulle : le mot à l'offset");

    // Une condition fausse englobe la vraie : la fin de la vraie ne rouvre
    // pas le bloc, et la fin de la fausse le rouvre.
    memory.set(0x0200'0200U, 0);
    memory.set(0x0200'0204U, 0);
    memory.set(0x0200'0208U, 0);
    run(memory, "52000000 00000000 52000000 00341205 02000200 00000001 D0000000 00000000 02000204 00000001 "
                "D0000000 00000000 02000208 00000001");
    check(memory.word(0x0200'0200U) == 0 && memory.word(0x0200'0204U) == 0 && memory.word(0x0200'0208U) == 1,
          "IF imbriqués sous une condition fausse");
    memory.set(0x0200'0208U, 0);
    run(memory, "52000000 00000000 02000208 00000001");
    check(memory.word(0x0200'0208U) == 0, "sans ENDIF, la condition dure jusqu'au bout du code");
}

// B (pointeur), C6, D3 à DC.
void register_test() {
    TestMemory memory{0xee};
    memory.set(0x0200'0020U, 0x0200'0100U);
    run(memory, "B2000020 00000000 00000004 DEADBEEF");
    check(memory.word(0x0200'0104U) == 0xdead'beefU, "B : offset lu à l'adresse du code");
    memory.set(0x0200'0030U, 0x0200'0180U);
    run(memory, "D3000000 00000010 B2000020 00000000 00000008 CAFEF00D");
    check(memory.word(0x0200'0188U) == 0xcafe'f00dU, "B : offset lu à l'adresse plus offset");

    run(memory, "D5000000 11223344 D3000000 02000200 D6000000 00000000 D7000000 00000000 D8000000 00000000 "
                "C6000000 02000300");
    check(memory.word(0x0200'0200U) == 0x1122'3344U, "D6 : datareg écrit sur un mot");
    check(memory.word(0x0200'0204U) == 0xee44'3344U, "D7 puis D8 : demi-mot et octet, l'offset avançant");
    check(memory.word(0x0200'0300U) == 0x0200'0207U, "C6 : l'offset, avancé de 4, 2 et 1");

    run(memory, "D5000000 00000001 D4000000 00000002 D3000000 00000010 DC000000 00000004 D6000000 02000400");
    check(memory.word(0x0200'0414U) == 3, "D4 ajoute à datareg, DC à l'offset");

    memory.set(0x0200'0500U, 0xa1b2'c3d4U);
    run(memory, "D9000000 02000500 D6000000 02000600");
    run(memory, "DA000000 02000502 D6000000 02000604");
    run(memory, "DB000000 02000501 D6000000 02000608");
    check(memory.word(0x0200'0600U) == 0xa1b2'c3d4U && memory.word(0x0200'0604U) == 0xa1b2U &&
              memory.word(0x0200'0608U) == 0xc3U,
          "D9, DA, DB : mot, demi-mot, octet lus dans datareg");
    run(memory, "D3000000 00000010 DB000000 020004F1 D6000000 02000700");
    check(memory.word(0x0200'0710U) == 0xc3U, "DB lit à l'adresse plus offset, sans avancer l'offset (v1.54)");
}

// C0 (FOR), D1 (NEXT), D2 (NEXT et remise à zéro), limite d'étapes.
void loop_test() {
    TestMemory memory{0xff};
    run(memory, "D5000000 00000010 C0000000 00000003 D6000000 02000700 D4000000 00000001 D2000000 00000000 "
                "D6000000 02000800");
    check(memory.word(0x0200'0700U) == 0x10 && memory.word(0x0200'0704U) == 0x11 && memory.word(0x0200'0708U) == 0x12 &&
              memory.word(0x0200'070cU) == 0x13 && memory.word(0x0200'0710U) == 0xffff'ffffU,
          "FOR 3 : quatre passages");
    check(memory.word(0x0200'0800U) == 0, "D2 : offset et datareg remis à zéro");
    run(memory, "D5000000 00000010 C0000000 00000003 D6000000 02000900 D4000000 00000001 D1000000 00000000 "
                "D6000000 02000900");
    check(memory.word(0x0200'0910U) == 0x14, "D1 garde offset et datareg");

    // NEXT reprend les conditions d'avant le FOR : pas besoin d'ENDIF dans la boucle.
    memory.set(0x0200'0a00U, 0);
    run(memory, "C0000000 00000001 52000000 00000099 D1000000 00000000 02000A00 00000001");
    check(memory.word(0x0200'0a00U) == 1, "NEXT reprend les conditions du FOR");
    memory.set(0x0200'0a00U, 0);
    run(memory, "52000000 00000099 C0000000 00000001 D2000000 00000000 02000A00 00000001");
    check(memory.word(0x0200'0a00U) == 1, "D2 sans boucle : les conditions remises à zéro");
    memory.set(0x0200'0a00U, 0);
    run(memory, "52000000 00000099 C0000000 00000005 D0000000 00000000 D4000000 00000001 D1000000 00000000 "
                "D6000000 02000A00");
    check(memory.word(0x0200'0a00U) == 1, "un FOR sous une condition fausse ne boucle pas");

    auto code = parse_action_replay("C0000000 FFFFFFFF D1000000 00000000");
    std::uint32_t steps = 1000;
    run_action_replay(code, memory, steps);
    check(steps == 0, "une boucle trop longue s'arrête à la limite d'étapes");
    steps = 0;
    const auto before = memory.writes;
    auto write = parse_action_replay("02000000 00000001");
    run_action_replay(write, memory, steps);
    check(memory.writes == before, "sans étape, rien ne s'exécute");
}

// C5 : le compteur passe d'une exécution à l'autre, et avance même sous une
// condition fausse.
void counter_test() {
    TestMemory memory;
    auto code = parse_action_replay("C5000000 00000001 02000B00 00000001 D0000000 00000000");
    const auto pass = [&] {
        memory.set(0x0200'0b00U, 0);
        std::uint32_t steps = 100;
        run_action_replay(code, memory, steps);
        return memory.word(0x0200'0b00U) == 1;
    };
    check(!pass() && pass() && !pass() && pass(), "C5 : une image sur deux");
    check(code.counter == 4, "C5 : le compteur");
    auto skipped = parse_action_replay("52000000 00000099 C5000000 00000000 D0000000 00000000 D0000000 00000000");
    std::uint32_t steps = 100;
    run_action_replay(skipped, memory, steps);
    run_action_replay(skipped, memory, steps);
    check(skipped.counter == 2, "C5 sous une condition fausse : le compteur avance");
}

// E (octets du code) et F (copie depuis l'offset).
void copy_test() {
    TestMemory memory{0xee};
    const auto steps = run(memory, "D3000000 00000100 E2000B00 0000000A 44332211 88776655 0000AA99 00000000");
    check(memory.word(0x0200'0c00U) == 0x4433'2211U && memory.word(0x0200'0c04U) == 0x8877'6655U &&
              memory.word(0x0200'0c08U) == 0xeeee'aa99U,
          "E : dix octets, à l'adresse plus offset");
    check(steps == 6, "E : une étape par ligne, par mot et par octet copiés");

    memory.set(0x0200'0d00U, 0);
    run(memory, "E2000B00 00000008 02000D00 00000001");
    check(memory.word(0x0200'0b00U) == 0x0200'0d00U && memory.word(0x0200'0d00U) == 0,
          "les octets d'un code E ne s'exécutent pas");
    memory.set(0x0200'0d00U, 0);
    memory.set(0x0200'0d04U, 0);
    run(memory, "52000000 00000099 E2000B00 00000008 D0000000 00000000 02000D00 00000001 D0000000 00000000 "
                "02000D04 00000001");
    check(memory.word(0x0200'0d00U) == 0 && memory.word(0x0200'0d04U) == 1,
          "sous une condition fausse, ses octets sont sautés aussi");

    memory.set(0x0200'0e00U, 0x0403'0201U);
    memory.set(0x0200'0e04U, 0x0807'0605U);
    run(memory, "D3000000 02000E00 F2000E10 00000006");
    check(memory.word(0x0200'0e10U) == 0x0403'0201U && memory.word(0x0200'0e14U) == 0xeeee'0605U,
          "F : six octets depuis l'offset");
}

// Les codes de la 3DS : ce qui les distingue de ceux de la DS.
void n3ds_test() {
    TestMemory memory;
    memory.set(0x0200'0010U, 5);
    memory.set(0x0200'0014U, 6);
    run_3ds(memory, "D3000000 00000004 52000010 00000006 02000020 00000001 D0000000 00000000 "
                    "D3000000 02000010 50000000 00000005 00000020 00000002 D0000000 00000000");
    check(memory.word(0x0200'0024U) == 1 && memory.word(0x0200'0030U) == 2, "une condition lit à l'adresse plus l'offset");

    run_3ds(memory, "D3000000 02000100 D5000000 00000001 C0000000 00000003 D6000000 00000000 D4000000 00000001 "
                    "D2000000 00000000 D6000000 02000200");
    check(memory.word(0x0200'0100U) == 1 && memory.word(0x0200'0108U) == 3 && memory.word(0x0200'010cU) == 0,
          "C0 3 : trois passages");
    check(memory.word(0x0200'0200U) == 0, "D2 : offset et datareg remis à zéro");
    run_3ds(memory, "C0000000 00000000 D5000000 00000009 D6000000 02000300 D1000000 00000000");
    check(memory.word(0x0200'0300U) == 9 && memory.word(0x0200'0304U) == 0, "C0 0 : un passage");

    constexpr std::string_view keys = "DD000000 00000300 02000400 00000001 D0000000 00000000 02000404 00000001";
    run_3ds(memory, std::string{keys}, 0x100);
    check(memory.word(0x0200'0400U) == 0 && memory.word(0x0200'0404U) == 1, "DD : il manque un bouton");
    run_3ds(memory, std::string{keys}, 0x301);
    check(memory.word(0x0200'0400U) == 1, "DD : tous les boutons, et un autre");
    memory.set(0x0200'0404U, 0);
    run_3ds(memory, "DD000000 00000001 DD000000 00000002 D0000000 00000000 02000404 00000001 D0000000 00000000", 2);
    check(memory.word(0x0200'0404U) == 0, "DD sous une condition fausse compte comme un niveau");

    const auto refused = [](const char* text, std::string_view why) {
        try {
            static_cast<void>(parse_action_replay(text, ActionReplayFormat::n3ds));
        } catch (const ActionReplayError& error) {
            check(std::string_view{error.what()} == why, error.what());
            return;
        }
        check(false, text);
    };
    refused("C4000000 00000000", "ligne 1 : type de code inconnu (C4)");
    refused("C5000000 00000000", "ligne 1 : type de code inconnu (C5)");
    refused("C6000000 00000000", "ligne 1 : type de code inconnu (C6)");
    refused("D0000000 00000000 DE000000 00000000", "ligne 2 : type de code inconnu (DE)");
    refused("F1000000 00000000", "ligne 1 : type de code inconnu (F)");
    refused("D4000001 00000000", "ligne 1 : variante du type D4 que RavenCore ne gère pas");
    refused("D2000000 00000001", "ligne 1 : variante du type D2 que RavenCore ne gère pas");
    refused("E2000000 00000009 11111111 22222222", "ligne 1 : il manque des octets après le code E");
    check(parse_action_replay("E2000000 00000008 D4000001 F1000000", ActionReplayFormat::n3ds).lines.size() == 2,
          "les octets d'un code E ne sont pas des codes");
}

} // namespace

int main() {
    parse_test();
    write_test();
    condition_test();
    register_test();
    loop_test();
    counter_test();
    copy_test();
    n3ds_test();
    return 0;
}
