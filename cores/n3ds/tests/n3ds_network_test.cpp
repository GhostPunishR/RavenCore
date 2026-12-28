#include "check.hpp"
#include "service_client.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>

/** Les services qui parlent au monde extérieur : la console est seule, et le dit. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t header(std::uint32_t command, std::uint32_t simple, std::uint32_t translated) {
    return command << 16U | simple << 6U | translated;
}
constexpr std::uint32_t process_id = 0x20;  // descripteur

void fill(Client& client, std::uint32_t address, std::uint32_t size) {
    for (std::uint32_t offset = 0; offset < size; offset += 4) client.write(address + offset, 0xaaaa'aaaa);
}

void connection_test() {
    Client client;
    for (const auto* name : {"ac:u", "ac:i"}) check(client.open(name) != nullptr, std::string{"service "} + name);
    const auto ac = client.open("ac:u");
    client.expect_reply(buffer, 0x200);
    fill(client, buffer, 0x204);
    check(client.send(*ac, 0x1) == 0 && client.read(buffer) == 0 && client.read(buffer + 0x1fc) == 0, "réglage vide");
    check(client.read(buffer + 0x200) == 0xaaaa'aaaa, "rien après le tampon");
    client.write(buffer + 0x400, 0x1234'5678);
    check(client.send(*ac, header(0x25, 1, 2), {2, 0x200U << 14U | 2U, buffer + 0x400}) == 0 && client.read(buffer) == 0x1234'5678,
          "réglage rendu tel quel");
    const auto [event, handle] = client.new_event();
    check(client.send(*ac, header(0x4, 0, 6), {process_id, 0, 0, handle, 0x200U << 14U | 0x402U, buffer}) == 0 && event->signaled,
          "connexion finie aussitôt");
    check(client.send(*ac, 0xc) == 0 && client.word(2) == 1, "hors ligne");
    check(client.send(*ac, 0xd) == 0 && client.word(2) == 0, "aucun point d'accès");
    check(result::failed(client.send(*ac, 0x35)), "pas de nom de réseau");
}

void friends_test() {
    Client client;
    const auto frd = client.open("frd:u");
    check(client.send(*frd, 0x2) == 0 && client.word(2) == 0, "hors ligne");
    const auto [event, handle] = client.new_event();
    check(client.send(*frd, header(0x3, 0, 2), {0, handle}) == 0 && event->signaled, "connexion finie aussitôt");
    check(result::failed(client.send(*frd, 0x23)), "sans résultat");
    check(client.send(*frd, 0x9) == 0 && client.word(2) == ('a' << 16U | 'R') && client.word(4) == 'n', "nom du propriétaire");
    check(client.send(*frd, 0x5) == 0 && client.word(2) == 0 && client.word(5) == 0, "aucune clé d'ami");
    check(client.send(*frd, 0x11, {0, 100}) == 0 && client.word(2) == 0, "liste vide");
    client.expect_reply(buffer, 0x30);
    fill(client, buffer, 0x40);
    check(client.send(*frd, 0x12, {1}) == 0 && client.read(buffer + 0x2c) == 0 && client.read(buffer + 0x30) == 0xaaaa'aaaa, "ami inconnu");
    fill(client, buffer, 0x80);
    check(client.send(*frd, 0x14, {1, 16U << 14U | 2U, buffer + 0x100, 0x60U << 4U | 0xcU, buffer}) == 0 &&
              client.read(buffer + 0x5c) == 0 && client.read(buffer + 0x60) == 0xaaaa'aaaa, "Mii d'un inconnu");
    // Demande dont l'événement suit l'identité du programme.
    const auto [login, login_handle] = client.new_event();
    check(client.send(*frd, header(0x28, 9, 4), {0, 0, 0, 0, 0, 0, 0, 0, 0, process_id, 1, 0, login_handle}) == 0 && login->signaled,
          "authentification finie aussitôt");
    check(result::failed(client.send(*frd, 0x29)), "aucun serveur de jeu");
    check(result::failed(client.send(*frd, 0x7ff)), "commande inconnue");
}

void account_test() {
    Client client;
    const auto act = client.open("act:u");
    check(client.send(*act, header(0x1, 2, 4), {0xb0502c8, 0x1000, process_id, 1, 0, 0}) == 0, "début");
    client.write(buffer, 0xaaaa'aaaa);
    check(client.send(*act, 0x5, {4, 1, 4U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == 0, "aucun compte");
    client.write(buffer, 0xaaaa'aaaa);
    check(client.send(*act, 0x6, {0xfe, 4, 0xc, 4U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == 0, "compte vide");
    check(client.send(*act, 0xd, {0x1234}) == 0 && client.word(4) == 0x1234 && client.word(2) != 0, "identifiant");
    const auto [event, handle] = client.new_event();
    check(client.send(*act, header(0x12, 4, 2), {0xfe, 1, 0, 1, 0, handle}) == 0 && event->signaled, "jeton demandé");
    check(result::failed(client.send(*act, header(0x13, 0, 2), {0x1000, buffer})), "jeton absent");
    // Une poignée qui n'est pas un événement ne réveille personne.
    check(client.send(*act, header(0x12, 4, 2), {0xfe, 1, 0, 1, 0, 0xdead}) == 0, "poignée fausse");
}

void background_test() {
    Client client;
    for (const auto* name : {"boss:U", "boss:P", "news:u", "news:s"}) check(client.open(name) != nullptr, std::string{"service "} + name);
    const auto boss = client.open("boss:U");
    check(client.send(*boss, 0x1) == 0 && client.send(*boss, 0xb) == 0 && client.send(*boss, 0x1d) == 0, "tâche acceptée");
    check(client.send(*boss, 0x20) == 0 && client.word(2) == 7, "tâche en échec");
    check(result::failed(client.send(*boss, 0x28)), "rien de reçu");
    const auto news = client.open("news:u");
    check(client.send(*news, 0x1) == 0 && client.send(*news, 0x5) == 0 && client.word(2) == 0, "annonce perdue");
    const auto ptm = client.open("ptm:sysm");
    check(client.send(*ptm, 0x40a) == 0 && client.word(2) == 0, "première console");
    check(client.send(*ptm, 0x7) == 0 && client.word(2) == 5, "commandes de ptm:u");
    fill(client, buffer, 8);
    check(client.send(*ptm, 0xb, {2, 0, 0, 4U << 4U | 0xcU, buffer}) == 0 && client.read(buffer) == 0 && client.read(buffer + 4) != 0, "aucun pas");
    check(client.send(*ptm, 0x409) == 0 && client.kernel().finished(), "relance demandée");
}

void infrared_test() {
    Client client;
    const auto ir = client.open("ir:u");
    check(client.send(*ir, 0x1) == 0 && client.send(*ir, 0xe) == 0, "début");
    const auto received = client.object<Event>(3);
    check(client.send(*ir, 0x5) == 0 && received && received->signaled, "réception finie");
    check(result::failed(client.send(*ir, 0x6)) && client.word(2) == 0, "personne en face");
    check(client.send(*ir, 0x9, {3}) == 0 && client.send(*ir, 0xa) == 0 && client.word(2) == 3, "débit retenu");
}

} // namespace

int main() {
    connection_test();
    friends_test();
    account_test();
    background_test();
    infrared_test();
    return 0;
}
