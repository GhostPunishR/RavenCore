#include "service_client.hpp"

#include <cstdint>

/**
 * Services dont une console sans réseau ni figurine n'a rien à donner : ils
 * s'ouvrent, tiennent leurs comptes et répondent sans faire attendre.
 */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;

constexpr std::uint32_t minus(std::uint32_t value) { return 0U - value; }

void internet_pages() {
    Client client;
    const auto http = client.open("http:C");
    check(http != nullptr, "http:C existe");
    check(client.send(*http, 0x1, {0x1000}) == result::success, "ouverture");
    check(client.send(*http, 0x2, {4, 1}) == result::success, "demande préparée");
    const auto first = client.word(2);
    client.send(*http, 0x2, {4, 1});
    check(client.word(2) != first, "deux demandes, deux numéros");
    check(client.send(*http, 0x8, {first}) == result::success, "session de la demande");
    check(client.send(*http, 0x11, {first, 1, 1}) == result::success, "en-tête ajouté");
    check(client.send(*http, 0x9, {first}) == result::nothing_there(result::Module::http), "la demande échoue");
    check(result::failed(client.send(*http, 0x22, {first})), "aucune réponse");
    check(client.send(*http, 0x3, {first}) == result::success, "demande refermée");
    check(client.send(*http, 0x9, {first}) != result::nothing_there(result::Module::http), "numéro inconnu ensuite");
    check(result::failed(client.send(*http, 0x3, {first})), "refermée une seule fois");

    check(client.send(*http, 0x2d) == result::success, "chaîne de certificats");
    const auto chain = client.word(2);
    check(client.send(*http, 0x30, {chain, 1}) == result::success, "certificat de la chaîne");
    const auto certificate = client.word(2);
    check(client.send(*http, 0x31, {chain, certificate}) == result::success, "certificat retiré");
    check(client.send(*http, 0x2e, {chain}) == result::success, "chaîne détruite");
    check(result::failed(client.send(*http, 0x30, {chain, 1})), "chaîne inconnue ensuite");

    // Un programme qui ne referme rien ne remplit pas la mémoire.
    auto opened = 0;
    while (opened < 1000 && client.send(*http, 0x2, {4, 1}) == result::success) ++opened;
    check(opened < 1000, "nombre de demandes limité");
    check(client.send(*http, 0x39) == result::success && client.send(*http, 0x2, {4, 1}) == result::success, "fermeture");
}

void secure_connections() {
    Client client;
    const auto ssl = client.open("ssl:C");
    check(client.send(*ssl, 0x1) == result::success, "ouverture");
    client.send(*ssl, 0x2, {3, 0, 4});
    const auto number = client.word(2);
    check(client.send(*ssl, 0x12, {number}) == result::success, "session");
    check(client.send(*ssl, 0x13, {number}) == result::nothing_there(result::Module::ssl), "la connexion échoue");
    client.send(*ssl, 0x14, {number});
    check(client.word(1) == result::nothing_there(result::Module::ssl) && client.word(3) == 0, "avec son détail");
    check(client.send(*ssl, 0x1e, {number}) == result::success, "refermée");

    // Octets au hasard, jusqu'au dernier et pas au-delà.
    client.write(buffer + 0x200, 0);
    check(client.send(*ssl, 0x11, {0x200, 0x200U << 4U | 12U, buffer}) == result::success, "octets au hasard");
    check(client.read(buffer) != client.read(buffer + 4) && client.read(buffer + 0x1fc) != 0, "tampon rempli");
    check(client.read(buffer + 0x200) == 0, "rien après le tampon");
    const auto ps = client.open("ps:ps");
    check(client.send(*ps, 0xd, {8, 8U << 4U | 12U, buffer + 0x200}) == result::success, "ps:ps en donne aussi");
    check(client.read(buffer + 0x200) != 0, "tampon de ps:ps rempli");
    check(result::failed(client.send(*ps, 0x4)), "le chiffrement par les clés de la console est refusé");
}

void sockets() {
    Client client;
    const auto soc = client.open("soc:U");
    const auto answer = [&](std::uint32_t command, std::initializer_list<std::uint32_t> words) {
        check(client.send(*soc, command, words) == result::success, "le service répond toujours");
        return client.word(2);
    };
    check(client.send(*soc, 0x1, {0x10'0000}) == result::success, "ouverture");
    check(answer(0x2, {23, 1, 0}) == minus(5), "seul internet v4 existe");
    const auto number = answer(0x2, {2, 1, 0});
    check(number != 0 && number < 0x8000'0000, "connexion ouverte");
    check(answer(0x5, {number, 8}) == 0 && answer(0x3, {number, 1}) == 0, "adresse locale et écoute");
    check(answer(0x6, {number, 8}) == minus(40), "réseau injoignable");
    check(answer(0x6, {number + 9, 8}) == minus(8), "numéro inconnu");
    check(answer(0x4, {number, 16}) == minus(38), "personne n'appelle");
    check(answer(0x16, {}) == 0, "pas d'adresse");

    // L'attente d'événements revient aussitôt, événements obtenus effacés.
    client.write(buffer, number);
    client.write(buffer + 4, 1);
    client.write(buffer + 8, 0xffff'ffff);
    client.expect_reply(buffer + 0x100, 12);
    check(answer(0x14, {1, 1000, 0x20, 0, 12U << 14U | 10U << 10U | 2U, buffer}) == 0, "aucun événement");
    check(client.read(buffer + 0x100) == number && client.read(buffer + 0x104) == 1, "liste rendue");
    check(client.read(buffer + 0x108) == 0, "sans événement");
    check(answer(0x14, {4, 0, 0x20, 0, 12U << 14U | 10U << 10U | 2U, buffer}) == minus(28), "liste plus courte qu'annoncée");
    check(answer(0x14, {0x1555'5556, 0, 0x20, 0, 12U << 14U | 10U << 10U | 2U, buffer}) == minus(28), "liste démesurée");

    client.expect_reply(buffer, 0x200);
    check(static_cast<std::int32_t>(answer(0xd, {4, 0x200, 4U << 14U | 3U << 10U | 2U, buffer})) < 0, "nom inconnu");
    check(answer(0xb, {number}) == 0 && answer(0xb, {number}) == minus(8), "refermée une fois");
}

void local_wireless() {
    Client client;
    const auto uds = client.open("nwm::UDS");
    check(client.send(*uds, 0x001b'0302, {0x3000}) == result::success, "ouverture");
    check(client.object<Event>(3) != nullptr, "événement d'état");
    check(client.send(*uds, 0xb) == result::success, "état de la partie");
    for (unsigned index = 2; index < 14; ++index) check(client.word(index) == 0, "aucune partie");

    // Recherche de parties : une liste vide, et l'événement qui la dit prête.
    const auto [event, handle] = client.new_event();
    client.write(buffer + 12, 0x1234'5678);
    check(client.send(*uds, 0x000f'0404, {0x400, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 0, handle, 0x400U << 4U | 12U, buffer}) ==
              result::success, "recherche");
    check(event->signaled, "recherche finie");
    check(client.read(buffer) == 0x400 && client.read(buffer + 4) == 12 && client.read(buffer + 8) == 0, "personne");
    check(client.read(buffer + 12) == 0x1234'5678, "seul l'en-tête est écrit");
    check(client.send(*uds, 0x1d, {0}) == result::nothing_there(result::Module::uds), "pas de partie à héberger");
    check(client.send(*uds, 0x1e, {1, 0}) == result::nothing_there(result::Module::uds), "ni à rejoindre");

    client.write(buffer + 0x100, 0xcafe'0001);
    check(client.send(*uds, 0x10, {4, 4U << 14U | 4U << 10U | 2U, buffer + 0x100}) == result::success, "annonce");
    client.expect_reply(buffer + 0x200, 0xc8);
    check(client.send(*uds, 0x11, {0xc8}) == result::success && client.word(2) == 4, "annonce relue");
    check(client.read(buffer + 0x200) == 0xcafe'0001, "octets de l'annonce");
}

void figurines() {
    Client client;
    for (const auto* name : {"nfc:u", "nfc:m"}) {
        const auto nfc = client.open(name);
        const auto state = [&] { return client.send(*nfc, 0xd) == result::success ? client.word(2) : 0; };
        check(client.send(*nfc, 0x1, {2}) == result::success && state() == 1, "lecteur au repos");
        check(client.send(*nfc, 0x3) == result::success, "lecteur appelé");
        check(client.send(*nfc, 0xf) == result::success && client.word(2) == 2, "il répond");
        check(client.send(*nfc, 0x5, {0}) == result::success && state() == 2, "il cherche");
        client.console().run_frame({});
        check(state() == 2, "et ne trouve rien");
        check(result::failed(client.send(*nfc, 0x7)) && result::failed(client.send(*nfc, 0x11)), "aucune figurine");
        check(client.send(*nfc, 0x6) == result::success && state() == 1, "recherche arrêtée");
    }
}

void installed_titles() {
    Client client;
    for (const auto* name : {"am:app", "am:net", "am:sys", "am:u"}) check(client.open(name) != nullptr, "titres installés");
    const auto am = client.open("am:app");
    check(client.send(*am, 0x1001, {1, 0, 0x0004'008c}) == result::success && client.word(2) == 0, "aucun contenu téléchargé");
    check(client.send(*am, 0x100d, {1, 0}) == result::success, "aucun titre demandé");
    check(client.send(*am, 0x100d, {1, 1}) == result::nothing_there(result::Module::am), "aucune mise à jour");
    check(client.send(*am, 0x100a) == result::success && client.word(2) == 1, "la liste des titres existe");
    check(result::failed(client.send(*am, 0x402, {1})), "installer un titre est refusé");
    check(client.log.find("am : commande") != std::string::npos, "et noté au journal");
}

void backlight() {
    Client client;
    const auto lcd = client.open("gsp::Lcd");
    check(client.send(*lcd, 0xb, {1, 3}) == result::success, "éclairage réglé");
    check(client.send(*lcd, 0x15, {1}) == result::success && client.word(2) == 3, "et relu");
    client.send(*lcd, 0xb, {1, 99});
    client.send(*lcd, 0x15, {1});
    check(client.word(2) == 5, "au plus cinq");
}

} // namespace

int main() {
    internet_pages();
    secure_connections();
    sockets();
    local_wireless();
    figurines();
    installed_titles();
    backlight();
    return 0;
}
