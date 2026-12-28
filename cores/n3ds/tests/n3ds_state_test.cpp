#include "service_client.hpp"

#include "kernel/synchronization.hpp"
#include "services/file_session.hpp"
#include "services/folder_session.hpp"
#include "services/open_file.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/** États instantanés : une console relue continue comme celle qui l'a écrit. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::SaveStateError;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

using State = std::vector<std::uint8_t>;

// Console neuve du même programme, avec ses propres sauvegardes.
struct Copy {
    explicit Copy(const Program& program, const State& state) : console(program, settings()) { console.load_state(state); }
    Settings settings() const {
        Settings settings;
        settings.storage = storage;
        return settings;
    }
    std::shared_ptr<Storage> storage = std::make_shared<Storage>();
    Console console;
};

void run(Console& console, int frames) {
    for (int frame = 0; frame < frames; ++frame) console.run_frame({});
}
// Ce que les deux consoles ont à cet instant, jusqu'au dernier octet.
void check_same(Console& console, Console& copy, const char* message) { check(console.save_state() == copy.save_state(), message); }

// --- Noyau ---

// Trois fils se tiennent un mutex, un sémaphore et un arbitre ; un quatrième attend un minuteur.
void kernel_test() {
    using call::print;
    const auto sleep = [](std::uint32_t milliseconds) { return call::sleep(milliseconds * 1'000'000); };
    const auto program = make_call_program({
        {{0x13, {0, 0}}, {0x14, {0}}, sleep(30), print('A'), sleep(30), print('B'), sleep(30)},
        {sleep(1), print('C'), sleep(40), print('D')},
        {sleep(20), print('E'), sleep(20), print('F'), sleep(20), print('G')},
        {{0x25, {0xffff'ffff, call::scratch, 2, 0, 0x7fff'ffff}}},
    });
    std::string first, second;
    Settings settings;
    settings.log = [&first](std::string_view text) { first += text; };
    Console console{program, settings};
    auto& kernel = console.kernel();
    const auto left = kernel.create_thread(call::entry, call::list(1), heap_end, 0x20, 0);
    const auto right = kernel.create_thread(call::entry, call::list(2), heap_end - 0x1000, 0x3f, 1);
    auto mutex = std::make_shared<Mutex>();
    mutex->acquire(*left);
    mutex->acquire(*left);
    auto other = std::make_shared<Mutex>();
    other->acquire(*left);
    static_cast<void>(kernel.handles.add(mutex));
    static_cast<void>(kernel.handles.add(other));
    static_cast<void>(kernel.handles.add(std::make_shared<Semaphore>(2, 5)));
    static_cast<void>(kernel.handles.add(right));
    static_cast<void>(kernel.handles.add(std::make_shared<AddressArbiter>()));
    auto timer = std::make_shared<Timer>(Reset::one_shot);
    kernel.set_timer(timer, 50'000'000, 7'000'000);
    static_cast<void>(kernel.create_thread(call::entry, call::list(3), heap_end - 0x2000, 0x20, 0));
    kernel.memory.space().write(call::scratch, kernel.handles.add(std::make_shared<Event>(Reset::one_shot)));
    kernel.memory.space().write(call::scratch + 4, kernel.handles.add(timer));
    run(console, 1);

    const auto state = console.save_state();
    const auto written = first.size();
    settings.log = [&second](std::string_view text) { second += text; };
    Console copy{program, settings};
    copy.load_state(state);
    check_same(console, copy, "état relu puis réécrit");
    for (int frame = 0; frame < 6; ++frame) {
        run(console, 1);
        run(copy, 1);
        check_same(console, copy, "même suite, image par image");
    }
    check(!second.empty() && first.substr(written) == second, "même journal des deux programmes");
    check(returned(copy.kernel(), 3, 0, 0) == 0 && returned(copy.kernel(), 3, 0, 1) == 1, "le deuxième objet attendu a réveillé le fil");
    const auto event = std::make_shared<Event>(Reset::one_shot);
    check(kernel.handles.add(event) == copy.kernel().handles.add(event), "même numéro pour la poignée suivante");
    check(mutex->owner == nullptr && other->owner == nullptr, "un fil terminé rend ses mutex");
}

// --- Services ---

// Un programme et ses sauvegardes.
struct Player {
    Player() : client(settings()) {}
    Settings settings() const {
        Settings settings;
        settings.storage = storage;
        return settings;
    }
    std::shared_ptr<Storage> storage = std::make_shared<Storage>();
    Client client;
};

// Fichier ouvert, puis ôté de la carte : il reste lisible dans la console relue.
void files_test() {
    Player player;
    auto& card = player.storage->card();
    check(card.create_folder({u"jeu"}) == FileTree::Status::done && card.create_file({u"jeu", u"partie"}, 6) == FileTree::Status::done, "fichier");
    const auto node = card.find({u"jeu", u"partie"});
    std::ranges::copy(std::array<std::uint8_t, 6>{1, 2, 3, 4, 5, 6}, node->bytes.begin());
    player.storage->set_save(Storage::make_area({4, 4, true}, 0x8000));
    check(player.storage->set_secure_value({1, 2}, 0x1234'5678'9abc'def0), "valeur");
    check(player.storage->add_extra(77, Storage::make_area({2, 2, false}, 0x4000)), "données supplémentaires");

    const auto file = std::make_shared<FileSession>(std::make_shared<StoredFile>(player.storage->shared_card(), node, StoredFile::Access{true, true}));
    const auto part = std::make_shared<FileSession>(std::make_shared<StoredFile>(player.storage->shared_card(), node, StoredFile::Access{}), FileSession::Part{2, 3});
    auto& handles = player.client.kernel().handles;
    static_cast<void>(handles.add(std::make_shared<Session>(file)));
    const auto link = handles.add(std::make_shared<Session>(part));
    static_cast<void>(handles.add(std::make_shared<Session>(std::make_shared<FolderSession>(*card.find({u"jeu"})))));
    const auto game = handles.add(std::make_shared<Session>(std::make_shared<FileSession>(std::make_shared<GameFile>(idle_program().romfs))));
    check(card.remove({u"jeu"}, true, true) == FileTree::Status::done && node->removed, "dossier ôté pendant que ses fichiers sont ouverts");
    check(card.create_file({u"autre"}, 0x1000) == FileTree::Status::done, "autre fichier");

    Copy copy{idle_program(), player.client.console().save_state()};
    check_same(player.client.console(), copy.console, "état relu puis réécrit");
    check(copy.storage->card().find({u"autre"}) != nullptr && copy.storage->card().find({u"jeu"}) == nullptr, "carte relue");
    check(copy.storage->card().free_bytes() == card.free_bytes(), "place libre recomptée");
    check(copy.storage->save_bytes() == player.storage->save_bytes(), "sauvegarde relue");

    // Les liens relus servent encore.
    auto& kernel = copy.console.kernel();
    const auto thread = kernel.create_thread(call::entry, call::list(1), heap_end, 0x3f, 0);
    const auto read = [&](std::uint32_t handle, std::uint32_t offset) {
        Request request{kernel, *thread};
        request.set(0, 0x802U << 16U);
        request.set(1, offset);
        request.set(2, 0);
        request.set(3, 4);
        request.set(5, buffer);
        std::dynamic_pointer_cast<Session>(kernel.handles.find(handle))->service->handle(request);
        return std::pair{request.word(2), kernel.memory.space().read<std::uint32_t>(buffer)};
    };
    check(read(link, 0) == std::pair{3U, 0x0005'0403U}, "partie d'un fichier ôté");
    const auto expected = kernel.memory.space().read<std::uint32_t>(buffer);
    check(read(game, 0x100).first == 4 && kernel.memory.space().read<std::uint32_t>(buffer) != expected, "fichier du programme");
}

// Clavier ouvert, au milieu d'un mot.
void applet_test() {
    Player player;
    auto& client = player.client;
    const auto apt = client.open("APT:U");
    const auto block = std::make_shared<MemoryBlock>();
    block->pages = client.kernel().memory.pages(buffer, 0x2000);
    constexpr std::uint32_t configuration = linear + 0x1000, keyboard = 0x401;
    client.write(configuration + 0x4, 1);      // deux boutons
    client.write(configuration + 0x20, 16);    // lettres au plus
    client.write(configuration + 0x120, ~0U);  // pas de texte de départ
    check(client.send(*apt, 0x18, {keyboard}) == 0, "clavier préparé");
    check(client.send(*apt, 0x1e, {keyboard, 0x400, 0, client.kernel().handles.add(block), 0x400U << 14U | 2U, configuration}) == 0, "clavier lancé");

    Copy still{idle_program(), client.console().save_state()};
    const auto press = [](Console& console, std::uint32_t buttons) {
        Controls controls;
        controls.buttons = buttons;
        console.run_frame(controls);
        console.run_frame({});
    };
    for (const auto key : {button::a, button::right, button::a, button::down, button::a}) {
        press(client.console(), key);
        press(still.console, key);
        check(client.console().picture(Screen::bottom) == still.console.picture(Screen::bottom), "même clavier à l'écran");
        Copy copy{idle_program(), client.console().save_state()};
        check(client.console().picture(Screen::bottom) == copy.console.picture(Screen::bottom), "clavier relu au milieu d'un mot");
        check_same(client.console(), copy.console, "clavier relu puis réécrit");
    }
    press(client.console(), button::start);
    press(still.console, button::start);
    check_same(client.console(), still.console, "clavier refermé, avec sa réponse");
}

// Chaque service au milieu de quelque chose : événements inscrits, numéros donnés,
// mémoires prêtées, transferts et réglages.
void services_test() {
    Player player;
    auto& client = player.client;
    const auto send = [&client](std::string_view name, std::uint32_t command, std::initializer_list<std::uint32_t> words = {}) {
        check(client.send(*client.open(name), command, words) == result::success, name);
    };
    send("APT:U", 0x2, {0x300, 0});
    send("APT:U", 0x3, {0});
    send("APT:U", 0x44);  // police
    check(client.send(*client.open("gsp::Gpu"), 0x13, {1, 0, client.new_event().second}) == 0x2a07, "gsp::Gpu");
    const auto block = std::make_shared<MemoryBlock>();
    block->pages = client.kernel().memory.pages(buffer, 0x3000);
    send("mic:u", 0x1, {0x3000, 0, client.kernel().handles.add(block)});
    send("mic:u", 0x3, {3, 2, 0x100, 0x600, 1});
    send("y2r:u", 0x10, {linear, 0x4000, 0x80, 0x10});
    send("y2r:u", 0x18, {linear + 0x8000, 0x8000, 0x400, 0});
    send("y2r:u", 0x24, {1, 2, 3, 4, 5, 6, 7, 8});
    send("http:C", 0x1, {0x1000});
    send("http:C", 0x2, {4, 1});
    send("http:C", 0x2d);
    send("ssl:C", 0x1);
    send("ps:ps", 0xd, {8, 8U << 4U | 12U, buffer + 0x200});
    send("csnd:SND", 0x1, {0x4000, 0x2000, 0x2008, 0x2188, 0x2198});
    send("csnd:SND", 0x7);
    send("dsp::DSP", 0x11, {0x300, 0xff, 0xff, 0x300 << 4U | 0xaU, buffer});
    client.write(buffer, 0);
    send("dsp::DSP", 0xd, {2, 4, 4 << 14U | 0x402U, buffer});  // la réponse attend dans le tube
    client.write(buffer, 0xcafe'0001);
    send("nwm::UDS", 0x10, {4, 4U << 14U | 4U << 10U | 2U, buffer});
    send("cam:u", 0x13, {2});
    send("cam:u", 0x20, {2, 8});
    send("cam:u", 0x1, {1});

    run(client.console(), 2);
    Copy copy{idle_program(), client.console().save_state()};
    check_same(client.console(), copy.console, "services relus puis réécrits");
    for (int frame = 0; frame < 5; ++frame) {
        run(client.console(), 1);
        run(copy.console, 1);
        check(client.console().sound().size() == copy.console.sound().size(), "même quantité de son");
    }
    check_same(client.console(), copy.console, "même suite");
}

// La console remise à l'heure : la nouvelle heure de référence va à l'autre place.
void clock_test() {
    Player player;
    auto& client = player.client;
    constexpr std::uint32_t shared_page = 0x1ff8'1000;
    const auto read = [&client](std::uint32_t offset) { return client.read(shared_page + offset); };
    const auto count = read(0);
    run(client.console(), 2);
    client.console().set_local_time(0);
    check(read(0) == count + 1, "une heure de référence de plus");
    const auto place = 0x20 + read(0) % 2 * 0x20;
    const auto time = read(place) | std::uint64_t{read(place + 4)} << 32U;
    const auto ticks = read(place + 8) | std::uint64_t{read(place + 12)} << 32U;
    check(time == 2'208'988'800'000, "1970, compté depuis 1900");
    check(ticks == client.kernel().now() && ticks > 0 && read(place + 16) == clock_frequency, "à cet instant");
    client.console().set_local_time(1);
    check(read(0) == count + 2 && read(place) == static_cast<std::uint32_t>(time), "l'ancienne reste lisible");
}

// Une console en remplace une autre : la mémoire de la nouvelle prend la place de
// l'ancienne chez l'hôte, et le programme continue sans rien en voir.
void replaced_test() {
    const auto sleep = [](std::uint32_t milliseconds) { return call::sleep(milliseconds * 1'000'000); };
    const auto program = make_call_program({{sleep(30), call::print('A'), sleep(30), call::print('B')}, {}});
    Console old{program, {}};
    run(old, 1);
    const auto state = old.save_state();
    const auto* place = old.application_memory().data();
    // Écrits depuis, l'état ne les a pas : dans une page qui sert, et dans une page vide.
    const auto unused = old.application_memory().size() / 2;
    old.application_memory().back() = old.application_memory()[unused] = 1;
    Copy alone{program, state}, replacement{program, state};
    replacement.console.take_memory_of(old);
    const auto memory = replacement.console.application_memory();
    check(memory.data() == place && memory.size() == program.application_memory, "même place");
    check(memory.back() == 0 && memory[unused] == 0, "autre contenu");
    std::string text;
    replacement.console.kernel().logger = [&text](std::string_view line) { text += line; };
    run(alone.console, 6);
    run(replacement.console, 6);
    check(text.find('A') != std::string::npos && text.find('B') != std::string::npos, "le programme continue");
    check_same(alone.console, replacement.console, "comme la même console sans remplacement");
}

// --- États refusés ---

void damaged_test() {
    Player player;
    auto& client = player.client;
    check(player.storage->card().create_folder({u"a"}) == FileTree::Status::done && player.storage->card().create_file({u"a", u"b"}, 40) == FileTree::Status::done, "fichiers");
    static_cast<void>(client.kernel().handles.add(std::make_shared<Mutex>()));
    run(client.console(), 1);
    const auto state = client.console().save_state();
    const auto load = [](const Program& program, const State& bytes) { Copy copy{program, bytes}; };

    auto other = idle_program();
    other.fingerprint[0] = 1;
    expect_failure<SaveStateError>([&] { load(other, state); }, "état d'un autre programme accepté");
    auto longer = state;
    longer.push_back(0);
    expect_failure<SaveStateError>([&] { load(idle_program(), longer); }, "octets en trop acceptés");
    expect_failure<SaveStateError>([&] { load(idle_program(), {}); }, "état vide accepté");

    // Coupé ou abîmé n'importe où, il est refusé ou donne une console qui marche encore.
    std::mt19937 random{33};
    for (int round = 0; round < 60; ++round) {
        auto damaged = state;
        if (round % 3 == 0) {
            damaged.resize(random() % damaged.size());
            expect_failure<SaveStateError>([&] { load(idle_program(), damaged); }, "état coupé accepté");
            continue;
        }
        const auto place = random() % std::min<std::size_t>(damaged.size(), 0x8000);
        damaged[place] = static_cast<std::uint8_t>(random());
        try {
            Copy copy{idle_program(), damaged};
            run(copy.console, 2);
            static_cast<void>(copy.console.save_state());
        } catch (const SaveStateError&) {
        } catch (const ProgramStopped&) {
        }
    }
}

} // namespace

int main() {
    kernel_test();
    files_test();
    applet_test();
    services_test();
    clock_test();
    replaced_test();
    damaged_test();
}
