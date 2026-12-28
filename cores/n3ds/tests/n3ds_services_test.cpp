#include "machine/console.hpp"
#include "services/request.hpp"

#include "call_program.hpp"
#include "check.hpp"

#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>

/** Les services du système, interrogés comme le ferait un programme. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t buffer = heap_begin;               // mémoire du programme pour les échanges
constexpr std::uint32_t linear = new_linear_begin;         // et pour les images
constexpr std::uint32_t linear_size = 0x10'0000;

Program idle_program() {
    auto program = make_call_program({{call::sleep(0xffff'ffff), call::sleep(0xffff'ffff)}, {call::sleep(0xffff'ffff)}});
    std::vector<std::uint8_t> files(0x5000);
    for (std::size_t index = 0; index < files.size(); ++index) files[index] = static_cast<std::uint8_t>(index * 7U >> 3U);
    program.romfs = FileView{files};
    return program;
}

// Une console et un fil du programme, au nom duquel le test parle aux services.
class Client {
public:
    explicit Client(Settings settings = {}) : console_(idle_program(), with_log(std::move(settings))) {
        auto& kernel = console_.kernel();
        thread_ = kernel.create_thread(call::entry, call::list(1), heap_end, 0x3f, 0);
        check(kernel.memory.allocate(buffer, 0x1'0000, Access::read_write) == result::success, "mémoire du test");
        auto address = linear;
        check(kernel.memory.allocate_linear(address, linear_size, Access::read_write) == result::success, "mémoire linéaire du test");
        services_ = kernel.ports("srv:");
    }

    // Envoie un message ; rend le code de retour.
    Result send(Service& service, std::uint32_t command, std::initializer_list<std::uint32_t> words = {}) {
        Request request{kernel(), *thread_};
        request.set(0, command << 16U);
        unsigned index = 0;
        for (const auto value : words) request.set(++index, value);
        service.handle(request);
        return word(1);
    }
    [[nodiscard]] std::uint32_t word(unsigned index) { return Request{kernel(), *thread_}.word(index); }
    template <class T>
    [[nodiscard]] std::shared_ptr<T> object(unsigned index) { return Request{kernel(), *thread_}.object<T>(index); }

    // Lien vers un service, par le gestionnaire.
    std::shared_ptr<Service> open(std::string_view name) {
        std::uint32_t text[2]{};
        std::memcpy(text, name.data(), name.size());
        if (send(*services_, 0x5, {text[0], text[1], static_cast<std::uint32_t>(name.size()), 0}) != result::success) return nullptr;
        return object<Session>(3)->service;
    }
    // Tampon où le fil attend une réponse.
    void expect_reply(std::uint32_t address, std::uint32_t size) {
        const auto place = thread_->local_storage + Request::message_offset + 0x100;
        kernel().memory.space().write(place, size << 14U | 2U);
        kernel().memory.space().write(place + 4U, address);
    }
    void write(std::uint32_t address, std::uint32_t value) { kernel().memory.space().write(address, value); }
    [[nodiscard]] std::uint32_t read(std::uint32_t address) { return kernel().memory.space().read<std::uint32_t>(address); }

    [[nodiscard]] Kernel& kernel() { return console_.kernel(); }
    [[nodiscard]] Console& console() { return console_; }
    [[nodiscard]] Service& manager() { return *services_; }
    std::string log;

private:
    Settings with_log(Settings settings) {
        settings.log = [this](std::string_view message) { (log += message) += '\n'; };
        return settings;
    }

    Console console_;
    std::shared_ptr<Thread> thread_;
    std::shared_ptr<Service> services_;
};

void manager_test() {
    Client client;
    for (const auto* name : {"APT:U", "APT:A", "APT:S", "gsp::Gpu", "hid:USER", "fs:USER", "cfg:u", "ptm:u", "ndm:u"})
        check(client.open(name) != nullptr, std::string{"service "} + name);
    check(client.open("dsp::DSP") == nullptr && client.log.find("dsp::DSP") != std::string::npos, "service absent, noté au journal");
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
    Client client{{.language = Language::french, .region = Region::europe, .local_time = 1'000, .log = {}}};
    const auto cfg = client.open("cfg:u");
    client.write(buffer, 0);
    check(client.send(*cfg, 0x1, {1, 0x000a'0002, 1U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == 2, "langue");
    check(client.send(*cfg, 0x1, {4, 0x000b'0000, 4U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) >> 24U == 77, "pays");
    check(result::failed(client.send(*cfg, 0x1, {2, 0x000a'0002, 0, buffer})), "mauvaise taille");
    check(result::failed(client.send(*cfg, 0x1, {1, 0x0123'0000, 0, buffer})), "réglage inconnu");
    check(client.send(*cfg, 0x2) == 0 && client.word(2) == 2, "région");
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
