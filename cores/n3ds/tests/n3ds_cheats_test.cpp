#include "cheats/action_replay.hpp"

#include "service_client.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

/**
 * Codes Action Replay 3DS sur une console démarrée : la mémoire du programme, son
 * code, les boutons. Les types de code ont leurs tests dans la partie commune.
 */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::ActionReplayError;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

constexpr std::uint32_t code_begin = 0x0010'0000;
constexpr std::uint32_t data_begin = 0x0011'0000;
constexpr std::uint32_t patched = code_begin + 4;  // l'instruction que les codes retouchent

// Ajoute sans fin r5 au premier mot de ses données, environ une fois par milliseconde.
Program counting_program() {
    constexpr std::array<std::uint32_t, 10> code{
        0xe3a0'4811U,  // mov r4, #0x110000
        0xe3a0'5001U,  // mov r5, #1
        0xe594'6000U,  // ldr r6, [r4]
        0xe086'6005U,  // add r6, r6, r5
        0xe584'6000U,  // str r6, [r4]
        0xe584'5004U,  // str r5, [r4, #4]
        0xe3a0'0601U,  // mov r0, #0x100000
        0xe3a0'1000U,  // mov r1, #0
        0xef00'000aU,  // svc SleepThread
        0xeaff'fff6U,  // b, à la deuxième instruction
    };
    Program program;
    program.code = {code_begin, page_size, std::vector<std::uint8_t>(sizeof code)};
    std::memcpy(program.code.bytes.data(), code.data(), sizeof code);
    program.read_only = {code_begin + page_size, page_size, {1, 2, 3, 4}};
    program.data = {data_begin, 2 * page_size, {}};
    program.stack_size = page_size;
    program.application_memory = 64U << 20U;
    program.priority = 0x30;
    return program;
}

std::uint32_t word(Console& console, std::uint32_t address) { return console.kernel().memory.space().read<std::uint32_t>(address); }

ActionReplay with(const char* text) {
    ActionReplay cheats;
    cheats.set(0, true, text);
    return cheats;
}

// Une adresse n'a pas à être alignée, ni à tenir dans une page ; les pages que le
// programme ne peut que lire s'écrivent aussi ; ailleurs, rien.
void memory_test() {
    Console console{counting_program(), {}};
    auto& memory = console.kernel().memory;
    with("00110FFE 44332211 00101000 55667788 1010100A 0000AABB").run(console, {});
    check(word(console, data_begin + 0xffc) == 0x2211'0000U && word(console, data_begin + 0x1000) == 0x4433U,
          "mot à cheval sur deux pages");
    check(word(console, code_begin + page_size) == 0x5566'7788U, "page en lecture seule");
    check(word(console, code_begin + page_size + 8) == 0xaabb'0000U, "demi-mot du haut");
    const auto same = memory.code_version();
    with("01000000 12345678 D3000000 F0000000 00000000 00000001 0FFFFFFE 00000001").run(console, {});
    check(memory.code_version() == same, "hors de la mémoire du programme : rien");
    with("B1000000 00000000 00110010 00000007").run(console, {});
    check(word(console, data_begin + 0x10) == 7, "un pointeur sans mémoire vaut 0");

    // La mémoire linéaire et la mémoire vidéo sont à lui aussi.
    auto linear_place = linear;
    check(memory.allocate_linear(linear_place, page_size, Access::read_write) == result::success, "mémoire linéaire");
    with("D3000000 30000000 00000020 0000BEEF D3000000 1F000000 00000020 0000CAFE").run(console, {});
    check(word(console, linear + 0x20) == 0xbeefU && word(console, virtual_vram_begin + 0x20) == 0xcafeU,
          "mémoire linéaire et mémoire vidéo, par l'offset");
}

// Un code qui retouche le programme : son effet se voit à l'image, que le code
// soit recompilé ou interprété, et ne se refait pas à chaque image.
void code_patch_test(bool recompile) {
    Settings settings;
    settings.recompile = recompile;
    Console console{counting_program(), settings};
    console.run_frame({});
    check(word(console, data_begin) > 5 && word(console, data_begin + 4) == 1, "programme d'essai");
    auto cheats = with("00100004 E3A05002");  // mov r5, #2
    cheats.run(console, {});
    const auto version = console.kernel().memory.code_version();
    console.run_frame({});
    check(word(console, data_begin + 4) == 2, "instruction remplacée");
    cheats.run(console, {});
    check(console.kernel().memory.code_version() == version, "la même valeur ne fait rien recompiler");
    with("00100004 E3A05003").run(console, {});
    check(console.kernel().memory.code_version() != version, "une autre, si");
    console.run_frame({});
    check(word(console, data_begin + 4) == 3, "instruction encore remplacée");

    // Un état instantané garde ce que le code a écrit.
    Console copy{counting_program(), settings};
    copy.load_state(console.save_state());
    copy.run_frame({});
    check(word(copy, patched) == 0xe3a0'5003U && word(copy, data_begin + 4) == 3, "état instantané");
}

void buttons_test() {
    Console console{counting_program(), {}};
    const auto holds = [&](const char* wanted, const Controls& controls) {
        with("00110020 00000000").run(console, {});
        with((std::string{"DD000000 "} + wanted + " 00110020 00000001 D0000000 00000000").c_str()).run(console, controls);
        return word(console, data_begin + 0x20) == 1;
    };
    Controls l_and_up;
    l_and_up.buttons = button::l | button::up;
    check(holds("00000200", l_and_up) && holds("00000240", l_and_up), "L, puis L et haut");
    check(!holds("00000100", l_and_up) && !holds("00000300", l_and_up), "R, puis L et R : non");
    Controls stick;
    stick.stick_x = 100;
    stick.stick_y = -100;
    check(holds("90000000", stick) && !holds("20000000", stick) && !holds("40000000", stick), "stick à droite et en bas");
    Controls touch;
    touch.touched = true;
    check(holds("00100000", touch) && !holds("00100000", {}), "écran tactile");
}

// Les codes de la 3DS seulement.
void list_test() {
    ActionReplay cheats;
    check(cheats.empty(), "aucun code");
    expect_failure<ActionReplayError>([&] { cheats.set(0, true, "C5000000 00010001"); }, "code de la DS");
    check(cheats.empty(), "un code refusé laisse sa place vide");
    cheats.set(1, true, "DD000000 00000001");
    check(!cheats.empty(), "code de la 3DS");
}

} // namespace

int main() {
    memory_test();
    code_patch_test(true);
    code_patch_test(false);
    buttons_test();
    list_test();
    return 0;
}
