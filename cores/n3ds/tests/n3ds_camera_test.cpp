#include "service_client.hpp"

#include <cstdint>

/** « cam:u » : réglages, tailles de transfert, cadence et images reçues. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;

constexpr std::uint32_t image_size = 400 * 240 * 2;
constexpr std::uint32_t outer = 1, inner = 2, outer_left = 4, first_port = 1, second_port = 2;

struct Camera {
    Camera() : service(client.open("cam:u")) { check(service != nullptr, "cam:u existe"); }
    Result send(std::uint32_t command, std::initializer_list<std::uint32_t> words = {}) { return client.send(*service, command, words); }
    std::uint32_t ask(std::uint32_t command, std::initializer_list<std::uint32_t> words = {}) {
        check(send(command, words) == result::success, "réponse attendue");
        return client.word(2);
    }
    // Images de l'écran avant que `event` ne soit signalé.
    unsigned wait(Event& event, unsigned most = 60) {
        for (unsigned count = 1; count <= most; ++count) {
            client.console().run_frame({});
            if (event.signaled) {
                event.signaled = false;
                return count;
            }
        }
        return 0;
    }

    Client client;
    std::shared_ptr<Service> service;
};

void settings() {
    Camera camera;
    check(camera.ask(0xa, {400, 240}) == 12 && camera.ask(0xd, {400, 240}) == 9600, "écran du haut : douze lignes");
    check(camera.ask(0xa, {640, 480}) == 8 && camera.ask(0xd, {640, 480}) == 10240, "plus grande image : file pleine");
    check(camera.ask(0xa, {16, 16}) == 16, "petite image d'un coup");
    check(result::failed(camera.send(0xd, {0, 240})) && result::failed(camera.send(0xd, {0xffff, 1})), "tailles impossibles");
    camera.send(0xb, {first_port | second_port, 9600, 400, 240});
    check(camera.ask(0xc, {second_port}) == 9600, "taille de transfert");
    camera.send(0x9, {first_port, 4, 400, 240});
    check(camera.ask(0xc, {first_port}) == 3200 && camera.ask(0xc, {second_port}) == 9600, "en lignes, sur une entrée");

    check(camera.ask(0xf, {first_port}) == 0, "image entière au départ");
    camera.send(0xe, {first_port, 1});
    check(camera.ask(0xf, {first_port}) == 1 && camera.ask(0xf, {second_port}) == 0, "image rognée");
    camera.send(0x12, {first_port, 400, 240, 512, 384});
    check(camera.ask(0x11, {first_port}) == 56 && camera.client.word(3) == 72 && camera.client.word(4) == 456 &&
              camera.client.word(5) == 312, "rognée au centre");

    check(camera.ask(0x1a, {inner}) == 1, "exposition automatique");
    camera.send(0x19, {inner, 0});
    check(camera.ask(0x1a, {inner}) == 0 && camera.ask(0x1a, {outer}) == 1, "réglée par caméra");
    camera.send(0x1b, {outer | inner, 0});
    check(camera.ask(0x1c, {outer}) == 0 && camera.ask(0x1c, {outer_left}) == 1, "balance des blancs");
    camera.send(0x13, {inner});
    check(camera.ask(0x3b) == inner, "caméra en service");
    check(result::failed(camera.send(0x20, {inner, 13})) && result::failed(camera.send(0x25, {inner, 2, 1})), "réglages inconnus");
    camera.ask(0x2b);
    check(camera.client.word(3) == 0x3f80'0000 && camera.client.word(13) == (480U << 16U | 640U), "caméras alignées");
}

void pictures() {
    Camera camera;
    camera.send(0x25, {outer | outer_left, 1, 1});  // couleurs directes
    camera.send(0x20, {outer | outer_left, 8});     // trente images par seconde
    camera.send(0x13, {outer | outer_left});
    check(camera.send(0x4, {first_port | second_port}) == result::success, "files vidées");
    camera.client.write(linear + image_size - 4, 0x1234'5678);
    camera.client.write(linear + image_size, 0x1234'5678);
    check(camera.send(0x7, {linear, first_port, image_size, 9600}) == result::success, "image demandée");
    const auto received = camera.client.object<Event>(3);
    check(received != nullptr && camera.wait(*received, 10) == 0, "rien sans capture");
    check(camera.ask(0x3, {first_port}) == 0 && camera.ask(0x8, {first_port}) == 0, "entrée au repos");
    camera.send(0x1, {first_port | second_port});
    check(camera.ask(0x3, {first_port}) == 1, "entrée occupée");
    check(camera.wait(*received) == 2, "une image de caméra pour deux de l'écran");
    check(camera.ask(0x8, {first_port}) == 1 && camera.ask(0x8, {second_port}) == 0, "reçue sur cette entrée");
    check(camera.client.read(linear + image_size - 4) == 0, "image noire jusqu'au bout");
    check(camera.client.read(linear + image_size) == 0x1234'5678, "et pas au-delà");
    check(camera.wait(*received, 10) == 0, "une demande, une image");
    camera.send(0x7, {linear, first_port, image_size, 9600});
    for (unsigned count = 0; count < 4; ++count) camera.client.console().run_frame({});
    check(received->signaled, "image que personne n'attend");
    camera.send(0x7, {linear, first_port, image_size, 9600});
    check(!received->signaled && camera.wait(*received) != 0, "la suivante se fait attendre");

    // Le début de chaque image est annoncé, à la cadence choisie.
    camera.send(0x5, {second_port});
    const auto begins = camera.client.object<Event>(3);
    begins->signaled = false;  // les images déjà passées
    camera.wait(*begins);
    check(camera.wait(*begins) == 2, "trente par seconde");
    camera.send(0x20, {outer_left, 5});
    camera.wait(*begins);
    check(camera.wait(*begins) == 12, "cinq par seconde");
    camera.send(0x2, {second_port});
    check(camera.wait(*begins) == 0, "capture arrêtée");

    // Luminance et couleurs : le noir n'est plus nul.
    camera.send(0x14, {outer, 2});
    camera.send(0x7, {linear, first_port, 16, 16});
    check(camera.client.read(linear) == 0x8000'8000, "noir de l'autre jeu de réglages");
    check(result::failed(camera.send(0x7, {linear, first_port, 0x7fff'ffff, 16})), "image démesurée");
    check(result::failed(camera.send(0x7, {linear, 3, 16, 16})), "une entrée à la fois");
}

} // namespace

int main() {
    settings();
    pictures();
    return 0;
}
