#include "applets/canvas.hpp"
#include "applets/keyboard_layout.hpp"
#include "applets/mii_data.hpp"
#include "applets/record.hpp"
#include "check.hpp"
#include "service_client.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/** Clavier, message d'erreur et choix de Mii, lancés et manipulés comme par un joueur. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t application = 0x300, keyboard = 0x401, mii_selector = 0x402, error_message = 0x406;
constexpr std::uint32_t handle_descriptor = 0;
constexpr std::uint32_t configuration = buffer, answer = buffer + 0x2000, shared = buffer + 0x8000;
constexpr std::uint32_t shared_size = 0x2000;

// Une application qui lance un petit programme du système.
class Launcher {
public:
    explicit Launcher(Settings settings = {}) : client_(std::move(settings)), apt_(client_.open("APT:U")) {
        auto block = std::make_shared<MemoryBlock>();
        block->pages = client_.kernel().memory.pages(shared, shared_size);
        block_ = client_.kernel().handles.add(block);
    }

    void write(const Record& record) { client_.kernel().memory.space().write_bytes(configuration, record.bytes()); }
    Result send(std::uint32_t command, std::initializer_list<std::uint32_t> words = {}) { return client_.send(*apt_, command, words); }
    Result prepare(std::uint32_t id) { return send(0x18, {id}); }
    Result start(std::uint32_t id, const Record& record) {
        size_ = static_cast<std::uint32_t>(record.bytes().size());
        write(record);
        return client_.send(*apt_, 0x1e, {id, size_, handle_descriptor, block_, size_ << 14U | 2U, configuration});
    }
    void launch(std::uint32_t id, const Record& record) {
        check(prepare(id) == 0 && start(id, record) == 0, "petit programme lancé");
        frames(2);
    }

    // Ordre du prochain message, 0 s'il n'y en a pas ; ses octets sont dans `received`.
    std::uint32_t receive() {
        client_.expect_reply(answer, 0x1000);
        if (result::failed(client_.send(*apt_, 0xd, {application, 0x1000}))) return 0;
        const auto command = client_.word(3), size = client_.word(4);
        sender = client_.word(2);
        received = Record{std::vector<std::uint8_t>(size)};
        std::vector<std::uint8_t> bytes(size);
        client_.kernel().memory.space().read_bytes(answer, bytes);
        received = Record{std::move(bytes)};
        return command;
    }
    void reply(const Record& record) {
        write(record);
        const auto size = static_cast<std::uint32_t>(record.bytes().size());
        check(client_.send(*apt_, 0xc, {application, keyboard, 5, size, handle_descriptor, 0, size << 14U | 2U, configuration}) == 0, "réponse au clavier");
    }

    void frames(int count, const Controls& controls = {}) {
        for (int frame = 0; frame < count; ++frame) client_.console().run_frame(controls);
    }
    void press(std::uint32_t buttons) {
        Controls controls;
        controls.buttons = buttons;
        frames(1, controls);
        frames(1);
    }
    void touch(int x, int y) {
        Controls controls;
        controls.touched = true;
        controls.touch_x = static_cast<std::uint16_t>(x);
        controls.touch_y = static_cast<std::uint16_t>(y);
        frames(1, controls);
        frames(1);
    }
    void type(std::u16string_view text) {
        for (const auto code : text) {
            const auto keys = keyboard_keys(KeyboardPage::letters, false, {});
            const auto key = std::ranges::find(keys, code, &Key::code);
            check(key != keys.end(), "touche présente");
            touch(key->place.x + 10, key->place.y + 10);
        }
    }
    void confirm() { touch(300, 220); }

    [[nodiscard]] std::u16string shared_text(std::size_t length) {
        std::vector<std::uint8_t> bytes(length * 2);
        client_.kernel().memory.space().read_bytes(shared, bytes);
        return Record{std::move(bytes)}.text(0, length);
    }
    [[nodiscard]] Client& client() { return client_; }
    [[nodiscard]] Service& apt() { return *apt_; }

    Record received{{}};
    std::uint32_t sender{};

private:
    Client client_;
    std::shared_ptr<Service> apt_;
    std::uint32_t block_{};
    std::uint32_t size_{};
};

struct Request {
    std::uint32_t type{}, last_button{}, rule{}, filters{};
    std::uint16_t longest{20}, digits{};
};
Record keyboard_request(const Request& wanted) {
    Record record{std::vector<std::uint8_t>(0x400)};
    record.set(0x00, wanted.type);
    record.set(0x04, wanted.last_button);
    record.set(0x08, wanted.rule);
    record.set(0x18, wanted.filters);
    record.set(0x20, wanted.longest);
    record.set(0x24, wanted.digits);
    record.set<std::uint8_t>(0x11c, 1);  // le bouton de droite rend le texte
    record.set(0x120, std::int32_t{-1});
    return record;
}

void handshake_test() {
    Launcher launcher;
    auto& client = launcher.client();
    auto& apt = launcher.apt();
    check(client.send(apt, 0x9, {keyboard}) == 0 && client.word(2) == 0, "pas encore préparé");
    check(result::failed(launcher.start(keyboard, keyboard_request({}))), "pas lancé sans préparation");
    check(launcher.prepare(keyboard) == 0 && client.send(apt, 0x9, {keyboard}) == 0 && client.word(2) == 1, "préparé");
    // Mémoire où l'application copie son image, de la taille qu'elle demande.
    client.write(configuration, 0x5'1000);
    check(client.send(apt, 0xc, {application, keyboard, 2, 0x20, handle_descriptor, 0, 0x20U << 14U | 2U, configuration}) == 0, "demande");
    client.expect_reply(answer, 0x1000);
    check(client.send(apt, 0xd, {application, 0x1000}) == 0 && client.word(2) == keyboard && client.word(3) == 3, "réponse");
    const auto block = client.object<MemoryBlock>(6);
    check(block != nullptr && block->pages.size() == 0x51, "mémoire de copie");
    client.write(configuration, 0x7fff'ffff);
    check(result::failed(client.send(apt, 0xc, {application, keyboard, 2, 0x20, handle_descriptor, 0, 0x20U << 14U | 2U, configuration})), "demande démesurée");
    check(launcher.receive() == 0, "aucun autre message");
}

void typing_test() {
    Launcher launcher;
    const auto before = launcher.client().console().picture(Screen::bottom);
    launcher.launch(keyboard, keyboard_request({}));
    check(launcher.client().console().picture(Screen::bottom) != before, "clavier à l'écran");
    launcher.type(u"raven 3ds");
    check(launcher.receive() == 0, "encore ouvert");
    launcher.confirm();
    check(launcher.receive() == 10 && launcher.sender == keyboard, "réveil de l'application");
    check(launcher.received.bytes().size() == 0x400 && launcher.received.get<std::int32_t>(0x138) == 0, "seul bouton");
    check(launcher.received.get<std::uint16_t>(0x148) == 9 && launcher.shared_text(20) == u"raven 3ds", "texte rendu");
    check(launcher.client().console().picture(Screen::bottom) == before, "clavier refermé");
    check(launcher.client().send(launcher.apt(), 0x9, {keyboard}) == 0 && launcher.client().word(2) == 0, "parti");
}

void controller_test() {
    Launcher launcher;
    // Le bouton qui a ouvert le clavier est encore tenu : il n'y compte pas.
    check(launcher.prepare(keyboard) == 0 && launcher.start(keyboard, keyboard_request({})) == 0, "lancé");
    Controls held;
    held.buttons = button::start;
    launcher.frames(60, held);
    launcher.frames(1);
    check(launcher.receive() == 0, "bouton tenu ignoré");
    // La croix choisit une touche : 1, puis a ou q, puis s.
    launcher.press(button::a);
    launcher.press(button::a);
    launcher.press(button::right);
    launcher.press(button::a);
    launcher.press(button::down);
    launcher.press(button::x);
    launcher.press(button::a);
    launcher.press(button::a);
    launcher.press(button::l);
    launcher.press(button::l);
    launcher.press(button::b);
    launcher.press(button::y);
    launcher.frames(1, held);
    check(launcher.receive() == 10 && launcher.shared_text(20) == u"1 Ww", "saisie à la manette");
    // L'application ne voit pas le bouton qui a fermé le clavier, avant qu'il soit relâché.
    auto& client = launcher.client();
    const auto hid = client.open("hid:USER");
    check(client.send(*hid, 0xa) == 0, "commandes");
    const auto pad = client.object<MemoryBlock>(3);
    check(pad != nullptr, "mémoire des commandes");
    check(client.kernel().memory.map_block(*pad, shared_area_begin, Access::read) == result::success, "commandes lues");
    const auto buttons = [&client] { return client.read(shared_area_begin + 0x28 + client.read(shared_area_begin + 0x10) * 0x10); };
    launcher.frames(2, held);
    check(buttons() == 0, "bouton masqué");
    launcher.frames(1);
    launcher.frames(1, held);
    check(buttons() == button::start, "bouton rendu");
}

void rules_test() {
    {
        Launcher launcher;  // au moins un caractère ; ni @, ni plus de deux chiffres
        launcher.launch(keyboard, keyboard_request({.type = 3, .rule = 2, .filters = 1U << 0U | 1U << 1U, .digits = 2}));
        launcher.confirm();
        launcher.type(u" ");
        launcher.confirm();
        check(launcher.receive() == 0, "texte vide refusé");
        launcher.type(u"2026a");
        launcher.confirm();
        check(launcher.receive() == 10 && launcher.shared_text(20) == u" 20a", "deux chiffres au plus");
    }
    {
        Launcher launcher;  // longueur imposée, un texte de départ, trois boutons
        auto request = keyboard_request({.type = 1, .last_button = 2, .rule = 4, .longest = 4});
        request.set(0x120, std::int32_t{0x100});
        for (std::uint32_t index = 0; index < 3; ++index)
            launcher.client().kernel().memory.space().write(shared + 0x100 + index * 2, static_cast<std::uint16_t>(u"abc"[index]));
        launcher.launch(keyboard, request);
        launcher.confirm();
        check(launcher.receive() == 0, "trop court");
        launcher.type(u"de");
        launcher.confirm();
        check(launcher.receive() == 10 && launcher.received.get<std::int32_t>(0x138) == 5 && launcher.shared_text(20) == u"abcd", "quatre caractères");
    }
    {
        Launcher launcher;  // annuler ne rend pas de texte
        launcher.launch(keyboard, keyboard_request({.last_button = 1}));
        launcher.type(u"abc");
        launcher.touch(20, 220);
        check(launcher.receive() == 10 && launcher.received.get<std::int32_t>(0x138) == 1 && launcher.received.get<std::uint16_t>(0x148) == 0 &&
                  launcher.shared_text(20).empty(), "annulé");
    }
    for (const auto& wrong : {Request{.type = 4}, Request{.last_button = 3}, Request{.longest = 0}, Request{.longest = shared_size / 2}}) {
        Launcher launcher;
        launcher.launch(keyboard, keyboard_request(wrong));
        check(launcher.receive() == 10 && launcher.received.get<std::int32_t>(0x138) == -2, "réglage refusé");
    }
}

// Le programme vérifie le texte avant que le clavier ne se ferme.
void question_test() {
    Launcher launcher;
    launcher.launch(keyboard, keyboard_request({.last_button = 1, .filters = 1U << 5U}));
    const auto ask = [&launcher](std::u16string_view text, std::int32_t verdict) {
        launcher.type(text);
        launcher.confirm();
        check(launcher.receive() == 5 && launcher.sender == keyboard, "question posée");
        launcher.frames(3);
        check(launcher.receive() == 0, "en attente");
        launcher.received.set(0x14c, verdict);
        launcher.received.set_text(0x150, 257, u"Non.");
        launcher.reply(launcher.received);
        launcher.frames(1);
    };
    ask(u"ab", 2);
    check(launcher.shared_text(20) == u"ab" && launcher.receive() == 0, "refus montré");
    launcher.press(button::a);
    ask(u"c", 0);
    check(launcher.receive() == 10 && launcher.received.get<std::int32_t>(0x138) == 2 && launcher.shared_text(20) == u"abc", "accepté");

    Launcher closing;
    closing.launch(keyboard, keyboard_request({.filters = 1U << 5U}));
    closing.confirm();
    check(closing.receive() == 5, "question sur un texte vide");
    closing.received.set(0x14c, std::int32_t{1});
    closing.reply(closing.received);
    closing.press(button::a);
    check(closing.receive() == 10 && closing.received.get<std::int32_t>(0x138) == 30, "refus définitif");
}

void error_test() {
    Launcher launcher;
    Record message{std::vector<std::uint8_t>(0xeec)};
    message.set<std::uint16_t>(0, 1);
    std::u16string text;  // plusieurs pages, toutes différentes
    for (int index = 0; index < 700; ++index) text += static_cast<char16_t>(u'a' + index / 30);
    message.set_text(0xc, 1900, text);
    launcher.launch(error_message, message);
    const auto first = launcher.client().console().picture(Screen::bottom);
    launcher.press(button::a);
    check(launcher.receive() == 0 && launcher.client().console().picture(Screen::bottom) != first, "page suivante");
    for (int page = 0; page < 8; ++page) launcher.press(button::a);
    check(launcher.receive() == 10 && launcher.received.get<std::uint8_t>(0xee7) == 1, "message lu");

    message.set<std::uint16_t>(0, 2);  // contrat d'utilisation : rien à montrer
    launcher.launch(error_message, message);
    check(launcher.receive() == 10, "aussitôt accepté");
}

void mii_test() {
    Launcher launcher;
    Record choice{std::vector<std::uint8_t>(0x104)};
    std::vector<std::uint8_t> all(100, 1);
    for (std::size_t index = 0; index < all.size(); ++index) choice.set(0x9a + index, all[index]);
    launcher.launch(mii_selector, choice);
    launcher.press(button::a);
    check(launcher.receive() == 10 && launcher.received.bytes().size() == 0x84 && launcher.received.get<std::uint32_t>(0) == 0, "Mii choisi");
    const auto& bytes = launcher.received.bytes();
    check(launcher.received.text(0xc + 0x1a, 10) == u"Raven" && mii_checksum(std::span{bytes}.subspan(0xc, 0x60)) == 0, "Mii et sa somme de contrôle");
    choice.set<std::uint8_t>(0, 1);
    launcher.launch(mii_selector, choice);
    launcher.press(button::b);
    check(launcher.receive() == 10 && launcher.received.get<std::uint32_t>(0) == 1, "choix annulé");
}

void absent_test() {
    Launcher launcher;
    Record settings{std::vector<std::uint8_t>(0x10)};
    settings.set(0, 0x1234'5678U);
    launcher.launch(0x408, settings);
    check(launcher.receive() == 10 && launcher.received.get<std::uint32_t>(0) == 0x1234'5678U, "configuration inchangée");
    check(launcher.client().log.find("0x408") != std::string::npos, "absence notée");
}

void cancel_test() {
    Launcher launcher;
    check(launcher.send(0x16, {keyboard}) == 0 && launcher.send(0x17, {keyboard}) == 0, "clavier préparé d'avance");
    check(launcher.send(0x3b, {1}) == 0 && launcher.receive() == 0, "rien à annuler");
    launcher.launch(keyboard, keyboard_request({}));
    check(launcher.send(0x3b, {1}) == 0 && launcher.receive() == 12 && launcher.sender == keyboard, "clavier annulé");
    launcher.launch(keyboard, keyboard_request({}));
    launcher.frames(2);
    check(launcher.receive() == 0, "et relancé");
}

// Aller au menu HOME : il n'y en a pas, et le joueur revient aussitôt.
void home_test() {
    constexpr std::uint32_t home_menu = 0x101, system_request = 16;
    Launcher launcher;
    auto& client = launcher.client();
    check(launcher.send(0x2b) == 0, "départ prévu");
    client.write(configuration, 0x1000);
    check(launcher.send(0xc, {application, home_menu, system_request, 4, handle_descriptor, 0, 4U << 14U | 2U, configuration}) == 0, "image proposée");
    check(launcher.receive() == 3 && launcher.sender == home_menu && client.object<MemoryBlock>(6), "mémoire prêtée");
    check(launcher.send(0x2c, {0}) == 0 && launcher.receive() == 11 && launcher.sender == home_menu, "retour au jeu");
    check(launcher.send(0x6, {application}) == 0 && client.word(5) == 1 && client.word(6) == 1, "le jeu est inscrit");
    check(result::failed(launcher.send(0x6, {keyboard})), "le clavier ne l'est pas");
}

void text_test() {
    const auto lines = wrap_text(u"un deux\ntrois quatre", text_width(u"trois qu", 16), 16);
    check(lines.size() == 4 && lines[0] == u"un " && lines[1] == u"deux\n" && lines[2] == u"trois " && lines[3] == u"quatre", "lignes coupées aux espaces");
    check(wrap_text(u"mmmmmmmm", text_width(u"mmm", 16), 16).size() == 3, "mot trop long");
    check(wrap_text(u"m", 0, 16).size() == 1 && wrap_text(u"", 10, 16).size() == 1, "aucune place, aucun texte");
    for (const auto page : {KeyboardPage::letters, KeyboardPage::accents, KeyboardPage::symbols, KeyboardPage::digits})
        for (const auto shifted : {false, true}) {
            const auto keys = keyboard_keys(page, shifted, {.several_lines = true, .left_of_zero = u'.', .right_of_zero = u'-'});
            for (const auto& key : keys) {
                check(key.place.x >= 0 && key.place.x + key.place.width <= 320 && key.place.y + key.place.height <= 208, "touche dans l'écran");
                check(std::ranges::count_if(keys, [&key](const Key& other) { return other.place.contains(key.place.x, key.place.y); }) == 1, "touches séparées");
            }
        }
}

} // namespace

int main() {
    handshake_test();
    typing_test();
    controller_test();
    rules_test();
    question_test();
    error_test();
    mii_test();
    absent_test();
    cancel_test();
    home_test();
    text_test();
    return 0;
}
