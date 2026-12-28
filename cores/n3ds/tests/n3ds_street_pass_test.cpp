#include "check.hpp"
#include "service_client.hpp"

#include "ravenemu/sha256.hpp"
#include "storage/street_pass_boxes.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/** StreetPass hors ligne : les boîtes que la console garde pour les jeux. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

using Bytes = std::vector<std::uint8_t>;
using Item = StreetPassBoxes::Item;

constexpr std::uint32_t title = 0x000a'b500, other_title = 0x000a'b600;
constexpr auto absent = result::nothing_there(result::Module::cec);
constexpr std::uint32_t reads = 2, writes = 4, creates = 8;
constexpr std::uint32_t id_place = buffer, key_place = buffer + 0x40, message_place = buffer + 0x100, answer_place = buffer + 0x4000;

constexpr std::uint32_t lent(std::uint32_t size) { return size << 4U | 0xcU; }

void put(Bytes& bytes, std::size_t place, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) bytes[place + index] = static_cast<std::uint8_t>(value >> 8U * index);
}
std::uint32_t get(std::span<const std::uint8_t> bytes, std::size_t place) {
    std::uint32_t value = 0;
    for (std::size_t index = 4; index-- > 0;) value = value << 8U | bytes[place + index];
    return value;
}
std::string text(std::span<const std::uint8_t> bytes, std::size_t place, std::size_t size) {
    return {bytes.begin() + static_cast<std::ptrdiff_t>(place), bytes.begin() + static_cast<std::ptrdiff_t>(place + size)};
}

Bytes box_info(std::uint32_t maximum_box, std::uint32_t maximum_messages, std::uint32_t maximum_message) {
    Bytes info(0x20);
    put(info, 0x0, 0x6262);
    put(info, 0x4, 0x20);
    put(info, 0x8, maximum_box);
    put(info, 0x10, maximum_messages);
    put(info, 0x1c, maximum_message);
    return info;
}

// Un en-tête, `body` octets de contenu et la place du sceau.
Bytes message(std::uint32_t body, std::uint8_t first) {
    Bytes bytes(0x70 + body + 0x20);
    put(bytes, 0x0, 0x6060);
    put(bytes, 0x4, static_cast<std::uint32_t>(bytes.size()));
    put(bytes, 0x8, 0x70);
    put(bytes, 0xc, body);
    put(bytes, 0x10, title);
    for (std::uint32_t index = 0; index < body; ++index) bytes[0x70 + index] = static_cast<std::uint8_t>(first + index);
    return bytes;
}

// Un programme qui parle à « cecd:u ».
struct Player {
    explicit Player(std::shared_ptr<Storage> kept = std::make_shared<Storage>()) : client(with(std::move(kept))) { cecd = client.open("cecd:u"); }
    static Settings with(std::shared_ptr<Storage> kept) {
        Settings settings;
        settings.storage = std::move(kept);
        return settings;
    }

    void place(std::uint32_t address, std::span<const std::uint8_t> bytes) { client.kernel().memory.space().write_bytes(address, bytes); }
    [[nodiscard]] Bytes at(std::uint32_t address, std::uint32_t size) {
        Bytes bytes(size);
        client.kernel().memory.space().read_bytes(address, bytes);
        return bytes;
    }
    Result save(std::uint32_t game, std::uint32_t item, const Bytes& bytes) {
        place(message_place, bytes);
        const auto size = static_cast<std::uint32_t>(bytes.size());
        return client.send(*cecd, 0x0011'0104, {size, game, item, writes, 0x20, 0, lent(size), message_place});
    }
    // Contenu d'un fichier, vide s'il n'existe pas.
    Bytes load(std::uint32_t game, std::uint32_t item, std::uint32_t size = 0x2000) {
        status = client.send(*cecd, 0x0012'0104, {size, game, item, reads, 0x20, 0, lent(size), answer_place});
        return at(answer_place, client.word(2));
    }
    Result open(std::uint32_t game, std::uint32_t item, std::uint32_t flags) {
        return client.send(*cecd, 0x0001'00c2, {game, item, flags, 0x20, 0});
    }
    Result send(bool sent, const Bytes& bytes, std::string_view id = {}, bool sealed = false) {
        check(id.size() <= 8, "identifiant de huit octets");
        Bytes id_bytes(8);
        std::ranges::copy(id, id_bytes.begin());
        place(id_place, id_bytes);
        place(message_place, bytes);
        const auto size = static_cast<std::uint32_t>(bytes.size());
        status = sealed ? client.send(*cecd, 0x0007'0106, {title, sent, 8, size, lent(size), message_place, lent(0x20), key_place, lent(8), id_place})
                        : client.send(*cecd, 0x0006'0104, {title, sent, 8, size, lent(size), message_place, lent(8), id_place});
        given_id = text(at(id_place, 8), 0, 8);
        return status;
    }
    Bytes receive(bool sent, std::string_view id, bool sealed = false) {
        place(id_place, Bytes{id.begin(), id.end()});
        status = sealed ? client.send(*cecd, 0x0004'0106, {title, sent, 8, 0x2000, lent(8), id_place, lent(0x20), key_place, lent(0x2000), answer_place})
                        : client.send(*cecd, 0x0003'0104, {title, sent, 8, 0x2000, lent(8), id_place, lent(0x2000), answer_place});
        return at(answer_place, client.word(2));
    }
    Result remove(std::uint32_t item, std::string_view id = "--------") {
        place(id_place, Bytes{id.begin(), id.end()});
        return client.send(*cecd, 0x0008'0102, {title, item, 0, 8, lent(8), id_place});
    }

    Client client;
    std::shared_ptr<Service> cecd;
    Result status{};
    std::string given_id;
};

void files_test() {
    Player player;
    const auto list = player.load(0, 1);
    check(player.status == result::success && list.size() == 0x18c && get(list, 0) == 0x6868 && get(list, 8) == 0, "liste vide au départ");
    check(player.open(title, 2, reads) == absent && player.open(title, 11, reads) == absent, "aucune boîte");
    check(player.load(title, 2).empty() && player.status == absent, "rien à lire");

    // Un dossier se crée, un fichier s'écrit avec ceux qui le portent.
    check(player.open(title, 12, creates) == result::success && player.open(title, 11, reads) == result::success, "dossier créé");
    check(player.open(title, 13, reads) == absent, "l'autre non");
    const Bytes info{0x63, 0x63, 0, 0, 1, 2, 3, 4};
    check(player.save(title, 2, info) == result::success && player.load(title, 2) == info, "boîte décrite");
    check(player.save(title, 110, {1, 2, 3}) == result::success && player.save(title, 101, {4}) == result::success &&
              player.save(title, 199, {5, 6}) == result::success, "icône et titre");
    check(player.load(title, 110) == Bytes{1, 2, 3} && player.load(title, 101) == Bytes{4} && player.load(title, 199) == Bytes{5, 6}, "relus");
    check(player.save(title, 110, {9}) == result::success && player.load(title, 110) == Bytes{9}, "remplacé tout entier");
    check(player.load(title, 2, 4) == Bytes(info.begin(), info.begin() + 4), "tampon plus court");
    check(player.load(other_title, 110).empty() && player.status == absent, "chaque jeu a la sienne");

    // Ouvrir, puis lire et écrire.
    check(player.open(title, 2, reads) == result::success && player.client.word(2) == info.size(), "taille du fichier");
    check(player.client.send(*player.cecd, 0x0002'0042, {8, lent(8), answer_place}) == result::success && player.client.word(2) == 8 &&
              player.at(answer_place, 8) == info, "fichier ouvert lu");
    const auto write = [&] { return player.client.send(*player.cecd, 0x0005'0042, {2, lent(2), message_place}); };
    player.place(message_place, Bytes{7, 7});
    check(result::failed(write()) && player.load(title, 2) == info, "ouvert pour lire seulement");
    check(result::failed(player.client.send(*player.cecd, 0x0002'0042, {8, lent(8), answer_place})), "refermé");
    check(player.open(title, 101, reads | writes) == result::success && write() == result::success && player.load(title, 101) == Bytes{7, 7}, "écrit");
    check(player.open(title, 101, reads) == result::success && player.open(title, 102, reads) == absent &&
              result::failed(player.client.send(*player.cecd, 0x0002'0042, {8, lent(8), answer_place})), "une ouverture manquée ne laisse rien d'ouvert");
    for (const auto item : {0U, 6U, 7U, 8U, 14U, 100U, 200U, 0xffff'ffffU})
        check(result::failed(player.open(title, item, reads | writes)) && result::failed(player.remove(item)), "ni fichier ni dossier");

    check(player.remove(110) == result::success && player.remove(110) == absent && player.load(title, 110).empty(), "fichier effacé");
    check(player.remove(11) == result::success && player.load(title, 2).empty() && player.open(title, 11, reads) == absent, "boîte effacée");
}

void list_test() {
    Player player;
    const auto names = [&] {
        std::string all;
        const auto list = player.load(0, 1);
        for (std::uint32_t index = 0; index < get(list, 8); ++index) all += text(list, 0xc + index * 0x10, 8) + ' ';
        check(std::ranges::all_of(std::span{list}.subspan(0xc + get(list, 8) * 0x10), [](std::uint8_t byte) { return byte == 0; }), "fin de la liste");
        return all;
    };
    for (int turn = 0; turn < 2; ++turn)
        check(player.save(title, 2, {1}) == result::success && player.save(other_title, 2, {2}) == result::success, "deux boîtes");
    check(names() == "000ab500 000ab600 ", "chacune une fois");
    check(player.remove(2) == result::success && names() == "000ab600 ", "une de moins");
    for (std::uint32_t game = 1; game < 24; ++game) check(player.save(game, 2, {1}) == result::success, "vingt-quatre boîtes");
    check(get(player.load(0, 1), 8) == 24 && result::failed(player.save(title, 2, {1})), "pas une de plus");
    check(player.remove(10) == result::success && names().empty(), "tout effacé");
}

void messages_test() {
    Player player;
    const auto first = message(5, 1), second = message(300, 9);
    check(player.send(true, first) == absent, "boîte pas encore préparée");
    check(player.save(title, 4, box_info(0x1000, 3, 0x800)) == result::success && player.save(title, 3, box_info(0, 0, 0)) == result::success, "boîtes");

    check(player.send(true, first, "premier!") == result::success && player.given_id == "premier!", "message rangé");
    auto kept = player.receive(true, "premier!");
    check(kept.size() == first.size() && text(kept, 0x20, 8) == "premier!", "son identifiant est dans l'en-tête");
    std::ranges::fill(std::span{kept}.subspan(0x20, 8), std::uint8_t{0});
    check(kept == first, "le reste est intact");
    check(player.receive(false, "premier!").empty() && player.status == absent, "pas dans l'autre boîte");

    // Un identifiant nul en reçoit un, différent à chaque fois.
    check(player.send(true, second) == result::success, "sans identifiant");
    const auto given = player.given_id;
    check(given != std::string(8, '\0') && player.receive(true, given).size() == second.size(), "identifiant donné");
    check(player.send(true, first) == result::success && player.given_id != given, "un autre");
    const auto last = player.given_id;

    // La description et l'index suivent, dans l'ordre des messages.
    auto info = player.load(title, 4);
    auto index = player.load(title, 5);
    check(info.size() == 0x20 + 3 * 0x70 && get(info, 4) == info.size() && get(info, 0x14) == 3, "trois messages");
    check(get(info, 0xc) == 2 * first.size() + second.size() && get(info, 8) == 0x1000, "leur taille");
    check(text(info, 0x40, 8) == "premier!" && text(info, 0xb0, 8) == given && text(info, 0x120, 8) == last, "leurs en-têtes");
    check(get(index, 0) == 0x6767 && get(index, 4) == 3 && index.size() == 32 && text(index, 8, 24) == "premier!" + given + last, "leur index");
    check(player.load(title, 3).size() == 0x20, "l'autre boîte n'a pas changé");

    check(result::failed(player.send(true, first, "de trop!")) && player.receive(true, "de trop!").empty(), "boîte pleine");
    check(player.send(true, second, "premier!") == result::success && get(player.load(title, 4), 0x14) == 3, "message remplacé");
    check(player.remove(7, given) == result::success && player.remove(7, given) == absent && player.remove(6, last) == absent, "message effacé");
    info = player.load(title, 4);
    index = player.load(title, 5);
    check(get(info, 0x14) == 2 && info.size() == 0x20 + 2 * 0x70 && text(index, 8, 16) == last + "premier!", "il en reste deux");
    check(result::failed(player.send(true, message(0x800, 0), "tropgros")) && result::failed(player.send(true, message(0x700, 0), "a")) == false,
          "un message ne dépasse pas sa taille");
    check(player.remove(7, std::string_view{"a\0\0\0\0\0\0\0", 8}) == result::success, "identifiant court");
    check(player.send(false, first, "recopie1") == result::success && player.load(title, 3).size() == 0x90, "boîte sans limite");

    // Messages mal formés.
    for (const auto& [place, value] : {std::pair{0x0U, 0x6061U}, {0x4U, 0x200U}, {0x8U, 0x6fU}, {0x8U, 0x91U}, {0xcU, 0x40U}, {0xcU, 0xffff'ffffU}}) {
        auto wrong = first;
        put(wrong, place, value);
        check(result::failed(player.send(false, wrong, "abimeabc")) && player.receive(false, "abimeabc").empty(), "message refusé");
    }
    check(result::failed(player.send(false, Bytes(0x6f), "abimeabc")), "trop court");
}

void seal_test() {
    Player player;
    check(player.save(title, 4, box_info(0, 0, 0)) == result::success, "boîte");
    Bytes key(0x20, 0x3c);
    player.place(key_place, key);
    const auto plain = message(20, 50);
    check(player.send(true, plain, "scelle01", true) == result::success, "message scellé");
    const auto kept = player.receive(true, "scelle01", true);
    const auto seal = ravenemu::detail::hmac_sha256(key, std::span{plain}.subspan(0x70, 20));
    check(kept.size() == plain.size() && std::ranges::equal(std::span{kept}.subspan(0x84), seal), "sceau du contenu, à la fin");
    check(player.send(true, plain, "sans1234") == result::success && !player.receive(true, "sans1234").empty(), "message sans sceau");
    check(player.receive(true, "sans1234", true).empty() && result::failed(player.status), "refusé quand on le vérifie");
    key[31] ^= 1U;
    player.place(key_place, key);
    check(player.receive(true, "scelle01", true).empty() && result::failed(player.status), "mauvaise clé");
    check(player.receive(true, "absent!!", true).empty() && player.status == absent, "message absent");
    auto tight = plain;
    put(tight, 0x4, 0x70 + 20 + 0x1f);
    check(result::failed(player.send(true, tight, "serre123", true)), "pas de place pour le sceau");
}

void offline_test() {
    Player player;
    auto& client = player.client;
    const auto ask = [&](std::uint32_t command) { return client.send(*player.cecd, command) == result::success ? client.word(2) : ~0U; };
    check(ask(0x000e'0000) == 1, "au repos");
    check(client.send(*player.cecd, 0x000f'0000) == result::success, "événement de rencontre");
    const auto encounter = client.object<Event>(3);
    check(client.send(*player.cecd, 0x0010'0000) == result::success, "événement d'état");
    const auto changed = client.object<Event>(3);
    check(encounter && changed && encounter != changed && !changed->signaled, "deux événements");
    for (const auto command : {0x000b'0040U, 0x000c'0040U}) {
        changed->signaled = false;
        check(client.send(*player.cecd, command, {1}) == result::success && changed->signaled && ask(0x000e'0000) == 1, "la recherche ne commence pas");
    }
    for (int frame = 0; frame < 5; ++frame) client.console().run_frame({});
    check(!encounter->signaled, "personne ne passe");
    check(ask(0x001f'0000) == 0 && ask(0x0020'0000) == 0, "journal vide");
    check(client.send(*player.cecd, 0x001e'0082, {0, 0x40, lent(0x40), answer_place}) == result::success && client.word(2) == 0, "rien à y lire");

    const auto information = [&](std::uint32_t kind) {
        client.write(answer_place, 0xaaaa'aaaa);
        const auto status = client.send(*player.cecd, 0x000a'00c4, {4, kind, 0, lent(0), 0, lent(4), answer_place});
        return status == result::success ? client.read(answer_place) : 0U;
    };
    check(information(1) == 0xaaaa'ffff && information(2) == 0xaaaa'aa01 && information(3) == 0xaaaa'aa00, "réglages de la console");
    check(information(6) == 0 && client.log.find("cecd") != std::string::npos, "renseignement inconnu, noté au journal");
    check(result::failed(client.send(*player.cecd, 0x0021'0000)), "commande inconnue");
}

// La console garde les boîtes avec la sauvegarde, et un état les reprend.
void kept_test() {
    const auto storage = std::make_shared<Storage>();
    Player player{storage};
    const auto old_save = [&] {
        auto bytes = Storage{}.save_bytes();
        bytes.resize(bytes.size() - Bytes(16).size());
        bytes[7] = 1;
        return bytes;
    }();
    check(player.save(title, 4, box_info(0, 0, 0)) == result::success && player.save(title, 2, {1, 2}) == result::success, "boîte");
    auto revision = storage->save_revision();
    check(player.send(true, message(5, 1), "garde123") == result::success && storage->save_revision() > revision, "changement compté");
    revision = storage->save_revision();
    check(!player.receive(true, "garde123").empty() && storage->save_revision() == revision, "lire ne change rien");

    const auto again = std::make_shared<Storage>();
    check(again->load_save(storage->save_bytes()) && again->save_bytes() == storage->save_bytes(), "gardées par l'hôte");
    Player next{again};
    check(next.receive(true, "garde123") == player.receive(true, "garde123") && next.load(title, 2) == Bytes{1, 2}, "relues à la partie suivante");

    check(player.open(title, 2, reads) == result::success, "fichier ouvert");
    const auto state = player.client.console().save_state();
    Player copy;
    copy.client.console().load_state(state);
    check(copy.client.console().save_state() == state, "état relu");
    check(copy.client.send(*copy.cecd, 0x0002'0042, {8, lent(8), answer_place}) == result::success && copy.client.word(2) == 2, "fichier toujours ouvert");
    check(copy.receive(true, "garde123").size() == message(5, 1).size(), "message de l'état");

    // Une sauvegarde d'avant StreetPass se lit toujours ; elle n'a pas de boîte.
    check(again->load_save(old_save) && again->street_pass().find({})->entries.empty(), "ancienne sauvegarde");
}

// Des commandes au hasard ne font rien tomber, et la description reste d'accord avec les messages.
void random_test() {
    Player player;
    std::mt19937 random{29};
    check(player.save(title, 4, box_info(0x3000, 12, 0x600)) == result::success, "boîte");
    const std::string_view ids[] = {"aaaaaaaa", "bbbbbbbb", "cccccccc", "dddddddd", ""};
    for (int turn = 0; turn < 3000; ++turn) {
        const auto id = ids[random() % 5];
        switch (random() % 4) {
        case 0:
        case 1: static_cast<void>(player.send(true, message(static_cast<std::uint32_t>(random() % 0x600), static_cast<std::uint8_t>(random())), id, random() % 2 != 0)); break;
        case 2:
            if (!id.empty()) static_cast<void>(player.remove(7, id));
            break;
        default: {
            const auto index = player.load(title, 5);
            if (index.size() >= 16) static_cast<void>(player.remove(7, text(index, 8, 8)));
            break;
        }
        }
        const auto info = player.load(title, 4), index = player.load(title, 5);
        if (index.empty()) continue;
        const auto count = get(info, 0x14);
        check(count == get(index, 4) && count <= 12 && info.size() == 0x20 + count * 0x70 && index.size() == 8 + count * 8, "comptes d'accord");
        std::uint32_t size = 0;
        for (std::uint32_t number = 0; number < count; ++number) {
            const auto kept = player.receive(true, text(index, 8 + number * 8, 8));
            check(text(info, 0x20 + number * 0x70, 0x70) == text(kept, 0, 0x70), "en-tête du message");
            size += static_cast<std::uint32_t>(kept.size());
        }
        check(size == get(info, 0xc) && size <= 0x3000, "place prise");
    }
}

} // namespace

int main() {
    files_test();
    list_test();
    messages_test();
    seal_test();
    offline_test();
    kept_test();
    random_test();
}
