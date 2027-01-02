#include "check.hpp"
#include "service_client.hpp"

#include <algorithm>
#include <bit>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

/** Les services du système, interrogés comme le ferait un programme. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

void manager_test() {
    Client client;
    for (const auto* name : {"APT:U", "APT:A", "APT:S", "gsp::Gpu", "hid:USER", "fs:USER", "cfg:u", "ptm:u", "ndm:u", "dsp::DSP", "csnd:SND", "mic:u", "y2r:u"})
        check(client.open(name) != nullptr, std::string{"service "} + name);
    check(client.open("cecd:s") == nullptr && client.log.find("cecd:s") != std::string::npos, "service absent, noté au journal");
    check(client.kernel().ports("autre") == nullptr, "port inconnu");
    check(client.send(client.manager(), 0x2) == 0 && client.object<Semaphore>(3) != nullptr, "annonces");
    check(client.send(client.manager(), 0xe, {0x3a67'6663, 0x75, 5}) == 0 && client.word(2) == 1, "service connu");
    check(result::failed(client.send(client.manager(), 0x777)), "commande inconnue");
}

void applet_test() {
    Client client;
    const auto apt = client.open("APT:U");
    check(client.send(*apt, 0x1) == 0 && client.object<Mutex>(5) != nullptr, "verrou");
    check(client.send(*apt, 0x2, {0x300, 0}) == 0, "inscription");
    const auto notification = client.object<Event>(3);
    const auto parameter = client.object<Event>(4);
    check(notification && parameter && !parameter->signaled, "événements");
    check(result::failed(client.send(*apt, 0xd, {0x300, 0x1000})), "aucun message avant l'activation");
    check(client.send(*apt, 0x3, {0}) == 0 && parameter->signaled, "activation");
    check(client.send(*apt, 0xe, {0x300, 0x1000}) == 0 && client.word(2) == 0x101 && client.word(3) == 1, "réveil par le menu HOME");
    check(client.send(*apt, 0xd, {0x300, 0x1000}) == 0 && result::failed(client.send(*apt, 0xd, {0x300, 0x1000})), "message lu une fois");
}

void graphics_registers_test() {
    Client client;
    const auto gsp = client.open("gsp::Gpu");
    client.write(buffer, 0x0123'4567);
    client.write(buffer + 4, 0x89ab'cdef);
    client.write(buffer + 8, 0x0000'ff00);
    client.write(buffer + 12, 0xffff'0000);
    // Registres 0x1ef00468 et suivant, comptés depuis 0x1eb00000.
    check(client.send(*gsp, 0x1, {0x40'0468, 8, 8 << 14U | 2U, buffer}) == 0, "registres écrits");
    check(client.send(*gsp, 0x2, {0x40'0468, 8, 8 << 14U | 2U, buffer + 4, 8 << 14U | 0x402U, buffer + 8}) == 0, "registres masqués");
    client.expect_reply(buffer + 0x20, 8);
    check(client.send(*gsp, 0x4, {0x40'0468, 8}) == 0, "registres lus");
    check(client.read(buffer + 0x20) == 0x0123'cd67 && client.read(buffer + 0x24) == 0x0000'cdef, "masque appliqué");
    check(result::failed(client.send(*gsp, 0x1, {0x40'0468, 0x84, 0, buffer})), "trop de registres");
    check(result::failed(client.send(*gsp, 0x1, {0x40'0ffc, 8, 0, buffer})), "registres au-delà des derniers");
    check(result::failed(client.send(*gsp, 0x1, {0x40'0469, 4, 0, buffer})), "adresse non alignée");
    // Plusieurs valeurs dans un seul registre : la dernière reste.
    check(client.send(*gsp, 0x3, {0x40'0468, 8, 8 << 14U | 2U, buffer}) == 0 && client.send(*gsp, 0x4, {0x40'0468, 8}) == 0, "écritures répétées");
    check(client.read(buffer + 0x20) == 0x89ab'cdef && client.read(buffer + 0x24) == 0x0000'cdef, "dans un seul registre");
    check(client.send(*gsp, 0x3, {0x40'0468, 0, 0, buffer}) == 0 && client.send(*gsp, 0x4, {0x40'0468, 8}) == 0 &&
              client.read(buffer + 0x20) == 0x89ab'cdef, "aucune valeur");
    check(result::failed(client.send(*gsp, 0x3, {0x40'0468, 0x84, 0, buffer})) && result::failed(client.send(*gsp, 0x3, {0x40'0469, 4, 0, buffer})) &&
              result::failed(client.send(*gsp, 0x3, {0x40'0468, 6, 0, buffer})), "écritures refusées");
    check(client.send(*gsp, 0x1f, {0, buffer, 8, 0xffff'8001U}) == 0 && client.send(*gsp, 0x11, {1}) == 0, "sans effet");
    check(client.send(*gsp, 0x12) == 0 && client.word(2) == 0 && client.word(15) == 0, "durées nulles");
}

void graphics_queue_test() {
    Client client;
    const auto gsp = client.open("gsp::Gpu");
    constexpr std::uint32_t shared = shared_area_begin;
    check(result::failed(client.send(*gsp, 0x13, {1, 0, 0x1234})), "inscription sans événement");
    const auto event = std::make_shared<Event>(Reset::one_shot);
    const auto handle = client.kernel().handles.add(event);
    check(client.send(*gsp, 0x13, {1, 0, handle}) == 0x2a07, "premier inscrit");
    const auto block = client.object<MemoryBlock>(4);
    check(block && client.kernel().memory.map_block(*block, shared, Access::read_write) == result::success, "mémoire partagée");

    // Remplit l'écran du haut par une commande, et le montre au retour du balayage.
    client.write(shared + 0x800, 1U << 8U);
    client.write(shared + 0x820, 2);
    client.write(shared + 0x824, linear);
    client.write(shared + 0x828, 0x0033'6699);
    client.write(shared + 0x82c, linear + 400 * 240 * 3);
    client.write(shared + 0x830, 0);
    client.write(shared + 0x83c, 0x0101);
    check(client.send(*gsp, 0xc) == 0 && (client.read(shared + 0x800) & 0xff00U) == 0, "commande prise");
    check((client.read(shared) & 0xffffU) == 0x0100 && client.read(shared + 0xc) == 0 && event->signaled, "interruption de fin");
    client.write(shared + 0x200, 0x0100);
    for (const auto& [offset, value] : {std::pair{0U, 0U}, {4U, linear}, {8U, 0U}, {12U, 720U}, {16U, 0x21U}, {20U, 0U}})
        client.write(shared + 0x204 + offset, value);
    client.console().run_frame({});
    check((client.read(shared + 0x200) & 0xff00U) == 0, "tampon pris");
    check(std::ranges::count(client.console().picture(Screen::top), 0x33'6699U) == 400 * 240, "écran rempli");
    check((client.read(shared) & 0xffffU) == 0x0300 && client.read(shared + 0xc) == 0x0003'0200, "retour du balayage des deux écrans");

    // Ce que l'écran montre, aux adresses du programme : il en fait une copie avant de
    // lancer un petit programme du système.
    check(client.send(*gsp, 0x18) == 0 && client.word(2) == linear && client.word(3) == linear && client.word(4) == 0x21 && client.word(5) == 720,
          "image à copier");
    check(client.word(6) == 0, "rien sur l'écran du bas");

    // Copie, puis file d'interruptions pleine.
    client.write(shared + 0x800, client.read(shared + 0x800) | 1U << 8U);
    client.write(shared + 0x840, 0);
    client.write(shared + 0x844, linear);
    client.write(shared + 0x848, linear + 0x8'0000);
    client.write(shared + 0x84c, 0x100);
    check(client.send(*gsp, 0xc) == 0 && client.read(linear + 0x8'00fc) == client.read(linear + 0xfc), "copie");
    for (int frame = 0; frame < 40; ++frame) client.console().run_frame({});
    check((client.read(shared) >> 8U & 0xffffU) == 0x0134, "interruption perdue signalée");
    check(client.send(*gsp, 0xb, {1}) == 0 && client.console().picture(Screen::top)[0] == 0, "écrans noircis");
}

void input_test() {
    Client client;
    const auto hid = client.open("hid:USER");
    check(client.send(*hid, 0xa) == 0, "objets des commandes");
    const auto block = client.object<MemoryBlock>(3);
    const auto event = client.object<Event>(4);
    constexpr std::uint32_t shared = shared_area_begin;
    check(block && event && client.kernel().memory.map_block(*block, shared, Access::read) == result::success, "mémoire partagée");
    Controls controls;
    controls.buttons = button::a | button::up;
    controls.stick_x = -100;
    controls.touched = true;
    controls.touch_x = 300;
    controls.touch_y = 20;
    client.console().run_frame({});
    client.console().run_frame(controls);
    check(client.read(shared + 0x10) == 1 && client.read(shared + 0xa8 + 0x10) == 1, "relevé le plus récent");
    constexpr std::uint32_t entry = shared + 0x28 + 0x10;
    check(client.read(entry) == (1U | 1U << 6U | 1U << 29U) && client.read(entry + 4) == client.read(entry), "boutons pressés");
    check(client.read(entry + 12) == 0x0000'ff9c, "stick");
    check(client.read(shared + 0xc8 + 8) == (20U << 16U | 300U) && client.read(shared + 0xc8 + 12) == 1, "stylet");
    client.console().run_frame({});
    check(client.read(entry + 0x10) == 0 && client.read(entry + 0x18) == client.read(entry), "boutons relâchés");
    check(event->signaled, "relevé signalé");
    for (int frame = 0; frame < 6; ++frame) client.console().run_frame({});
    check(client.read(shared + 0x10) == 0 && client.read(shared) > client.read(shared + 8), "retour au premier relevé");

    // Pour chaque axe du gyroscope : le repos, puis un écart dans chaque sens.
    check(client.send(*hid, 0x16) == 0, "réglage du gyroscope");
    const auto value = [&client](unsigned index) { return static_cast<std::int16_t>(client.word(2 + index / 2) >> index % 2 * 16U); };
    for (unsigned axis = 0; axis < 3; ++axis)
        check(value(axis * 3) == 0 && value(axis * 3 + 1) > 0 && value(axis * 3 + 2) == -value(axis * 3 + 1), "axe du gyroscope");
}

void files_test() {
    Client client;
    const auto fs = client.open("fs:USER");
    const auto open = [&](std::uint32_t archive, std::uint32_t kind) {
        client.write(buffer, kind);
        client.write(buffer + 4, 0);
        client.write(buffer + 8, 0);
        return client.send(*fs, 0x803, {0, archive, 1, 1, 2, 12, 1, 0, 0x4802, buffer + 0x100, 12U << 14U | 2U, buffer});
    };
    check(result::failed(open(9, 0)) && result::failed(open(3, 2)), "fichiers absents");
    check(open(3, 0) == 0, "RomFS du programme");
    const auto file = client.object<Session>(3)->service;
    check(client.send(*file, 0x804) == 0 && client.word(2) == 0x5000 && client.word(3) == 0, "taille");
    const auto byte = [](std::uint32_t index) { return static_cast<std::uint8_t>(index * 7U >> 3U); };
    check(client.send(*file, 0x802, {0x10, 0, 0x4800, 0, buffer}) == 0 && client.word(2) == 0x4800, "lecture");
    auto& space = client.kernel().memory.space();
    check(space.read<std::uint8_t>(buffer) == byte(0x10) && space.read<std::uint8_t>(buffer + 0x47ff) == byte(0x480f), "octets lus");
    check(client.send(*file, 0x802, {0x4ffc, 0, 0x100, 0, buffer}) == 0 && client.word(2) == 4, "lecture arrêtée à la fin");
    check(client.send(*file, 0x802, {0, 1, 0x100, 0, buffer}) == 0 && client.word(2) == 0, "lecture après la fin");
    bool refused = false;
    try {
        client.send(*file, 0x802, {0, 0, 0x100, 0, 0x7000'0000});
    } catch (const MemoryFault&) {
        refused = true;
    }
    check(refused, "destination hors du programme");
    check(client.send(*file, 0x801, {0x4000, 0, 0x1000, 0}) == 0, "partie du fichier");
    const auto part = client.object<Session>(3)->service;
    check(client.send(*part, 0x802, {0xfff, 0, 8, 0, buffer}) == 0 && client.word(2) == 1 &&
              space.read<std::uint8_t>(buffer) == byte(0x4fff), "fin de la partie");
    check(result::failed(client.send(*file, 0x801, {0x4000, 0, 0x1001, 0})), "partie trop longue");
    check(result::failed(client.send(*file, 0x801, {0xffff'ffff, 0xffff'ffff, 2, 0})), "partie qui déborde");
    check(result::failed(client.send(*file, 0x803, {0, 0, 4, 0, 0, buffer})), "fichier en lecture seule");
}

void settings_test() {
    Client client{{.language = Language::french, .region = Region::europe, .local_time = 1'000, .storage = {}, .arrival = {}, .log = {}}};
    const auto cfg = client.open("cfg:u");
    client.write(buffer, 0);
    check(client.send(*cfg, 0x1, {1, 0x000a'0002, 1U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == 2, "langue");
    check(client.send(*cfg, 0x1, {4, 0x000b'0000, 4U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) >> 24U == 77, "pays");
    check(client.send(*cfg, 0x1, {0x800, 0x000b'0001, 0x800U << 4U | 0xcU, buffer}) == 0, "nom du pays");
    check(client.read(buffer + 0x780) == ('F' | 'r' << 16) && client.read(buffer + 0x78c) == 0, "dans la dernière langue");
    check(client.send(*cfg, 0x1, {8, 0x0009'0000, 8U << 4U | 0xcU, buffer}) == 0, "identifiant");
    const auto drawn = client.read(buffer + 4) >> 16U;
    check(client.send(*cfg, 0x1, {4, 0x0009'0002, 4U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == drawn, "tirage au hasard");
    check(client.send(*cfg, 0x1, {0xc0, 0x000c'0000, 0xc0U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == 0, "aucune restriction");
    check(client.send(*cfg, 0x1, {0x20, 0x0005'0005, 0x20U << 4U | 0xcU, buffer}) == 0, "réglage du relief");
    const auto measure = [&](std::uint32_t index) { return std::bit_cast<float>(client.read(buffer + index * 4U)); };
    check(measure(0) == 62.0F && measure(1) == 289.0F && measure(2) == 76.8F && measure(7) == 21.57F, "mesures de la console");
    for (const auto& [id, size] : {std::pair{0x0003'0001U, 8U}, {0x0007'0000U, 0x214U}, {0x0007'0002U, 8U}, {0x0016'0000U, 4U}})
        check(client.send(*cfg, 0x1, {size, id, size << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == 0, "réglage neutre");
    check(result::failed(client.send(*cfg, 0x1, {2, 0x000a'0002, 0, buffer})), "mauvaise taille");
    check(result::failed(client.send(*cfg, 0x1, {1, 0x0123'0000, 0, buffer})), "réglage inconnu");
    check(client.send(*cfg, 0x2) == 0 && client.word(2) == 2, "région");
    // Pays : numéro et code, puis les cinq régions renumérotées du Royaume-Uni.
    check(client.send(*cfg, 0x9, {77}) == 0 && client.word(2) == ('F' | 'R' << 8), "code du pays");
    check(client.send(*cfg, 0x9, {186}) == 0 && client.word(2) == ('B' | 'M' << 8), "dernier pays");
    for (const auto absent : {0U, 2U, 187U, 0xffffU}) check(client.send(*cfg, 0x9, {absent}) == 0xd901'03fa, "aucun pays");
    check(client.send(*cfg, 0xa, {'F' | 'R' << 8}) == 0 && client.word(2) == 77, "numéro du pays");
    check(client.send(*cfg, 0xa, {'J' | 'P' << 8}) == 0 && client.word(2) == 1, "premier pays");
    for (const auto absent : {0x2020U, 0U, 0x5151U}) check(client.send(*cfg, 0xa, {absent}) == 0 && client.word(2) == 0xff, "code inconnu");
    const auto translate = [&](std::uint32_t info, std::uint32_t direction) {
        check(client.send(*cfg, 0x8, {info, direction}) == 0, "pays traduit");
        return client.word(2);
    };
    check(translate(0x6e03'0000, 1) == 0x6e04'0000 && translate(0x6e07'0000, 1) == 0x6e03'0000, "vers la seconde version");
    check(translate(0x6e04'0000, 0) == 0x6e03'0000 && translate(0x6e03'0000, 0) == 0x6e07'0000, "vers la première");
    for (const auto same : {0x6e02'0000U, 0x6e08'0000U, 0x4d03'0000U, 0x6e03'0001U}) check(translate(same, 1) == same, "sans changement");
    // Heure de la console, en millisecondes depuis 1900.
    const auto milliseconds = std::uint64_t{client.read(shared_page + 0x24)} << 32U | client.read(shared_page + 0x20);
    check(milliseconds == (2'208'988'800ULL + 1'000ULL) * 1000ULL, "heure de référence");
    check(client.read(kernel_page + 0x40) == 64U << 20U, "mémoire des applications");
    const auto ptm = client.open("ptm:u");
    check(client.send(*ptm, 0x7) == 0 && client.word(2) == 5, "batterie");
    check(client.send(*client.open("ndm:u"), 0x6, {0xf}) == 0, "réseau en veille");
}

void fatal_error_test() {
    Client client;
    std::string reason;
    try {
        client.send(*client.kernel().ports("err:f"), 0x1, {0, 0xdead'beef});
    } catch (const ProgramStopped& stopped) {
        reason = stopped.what();
    }
    check(reason.find("0xdeadbeef") != std::string::npos, "erreur fatale du programme");
}

} // namespace

int main() {
    manager_test();
    applet_test();
    graphics_registers_test();
    graphics_queue_test();
    input_test();
    files_test();
    settings_test();
    fatal_error_test();
    return 0;
}
