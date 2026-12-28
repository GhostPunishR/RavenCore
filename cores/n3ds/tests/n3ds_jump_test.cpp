#include "check.hpp"
#include "service_client.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/** Un programme qui en lance un autre : il ne peut que se relancer, avec un message. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t title_low = 0x0012'3400, title_high = 0x0004'0000;
constexpr std::uint32_t message = buffer, seal = buffer + 0x1000, received = buffer + 0x2000, received_seal = buffer + 0x3000;
constexpr std::uint32_t caller = 1, itself = 2;

Program titled(bool homebrew) {
    auto program = idle_program();
    program.id = std::uint64_t{title_high} << 32U | title_low;
    program.homebrew = homebrew;
    return program;
}

class Jumper {
public:
    explicit Jumper(std::optional<ApplicationJump> arrival = {}, bool homebrew = false)
        : client(with(std::move(arrival)), titled(homebrew)), apt(client.open("APT:U")) {}

    Result prepare(std::uint32_t choice, std::uint32_t low = 0, std::uint32_t high = 0) { return client.send(*apt, 0x31, {choice, low, high, 1}); }
    // DoApplicationJump, ou SendDeliverArg.
    Result leave(std::uint32_t command, std::string_view text, std::string_view stamp) {
        const auto put = [this](std::uint32_t address, std::string_view bytes) {
            client.kernel().memory.space().write_bytes(address, {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
            return static_cast<std::uint32_t>(bytes.size());
        };
        const auto size = put(message, text), stamp_size = put(seal, stamp);
        return client.send(*apt, command, {size, stamp_size, size << 14U | 2U, message, stamp_size << 14U | 0x802U, seal});
    }
    // ReceiveDeliverArg, dans des tampons remplis d'avance.
    void receive(std::uint32_t size, std::uint32_t stamp_size) {
        const std::vector<std::uint8_t> filler(0x400, 0xaa);
        client.kernel().memory.space().write_bytes(received, filler);
        client.kernel().memory.space().write_bytes(received_seal, filler);
        client.expect_reply(received, size, 0);
        client.expect_reply(received_seal, stamp_size, 1);
        check(client.send(*apt, 0x35, {size, stamp_size}) == 0, "message demandé");
    }
    std::string text(std::uint32_t address, std::size_t size) {
        std::string bytes(size, '\0');
        client.kernel().memory.space().read_bytes(address, {reinterpret_cast<std::uint8_t*>(bytes.data()), size});
        return bytes;
    }

    Client client;
    std::shared_ptr<Service> apt;

private:
    static Settings with(std::optional<ApplicationJump> arrival) {
        Settings settings;
        settings.arrival = std::move(arrival);
        return settings;
    }
};

// Le premier lancement : personne n'a rien laissé.
void first_run_test() {
    Jumper jumper;
    auto& client = jumper.client;
    jumper.receive(0x10, 0x20);
    check(client.word(2) == 0 && client.word(3) == 0 && client.word(4) == 0, "aucun message");
    check(jumper.text(received, 0x11) == std::string(0x10, '\0') + '\xaa' && client.read(received_seal + 0x1c) == 0, "tampons effacés");
    check(client.send(*jumper.apt, 0x33) == 0 && client.word(2) == title_low && client.word(3) == title_high && client.word(4) == 2 &&
              client.word(5) == 0, "aucun départ prévu");
    client.expect_reply(received, 0x10);
    check(client.send(*jumper.apt, 0x51, {0x10, 0}) == 0 && client.word(2) == 0, "aucun argument de départ");
    client.write(received, 1);
    check(client.send(*jumper.apt, 0x45, {0x10}) == 0 && client.read(received) == 0, "aucun jeu reçu d'une autre console");
    check(!client.console().relaunch(), "le programme reste");
}

void refused_test() {
    Jumper jumper;
    check(result::failed(jumper.leave(0x32, "", "")) && !jumper.client.console().finished(), "départ sans préparation");
    check(result::failed(jumper.prepare(0, title_low + 1, title_high)) && jumper.client.log.find("0004000000123401") != std::string::npos,
          "autre titre absent, et dit");
    check(result::failed(jumper.prepare(0, title_low, title_high + 1)), "autre famille de titres");
    check(result::failed(jumper.prepare(caller)), "lancé par personne");
    check(result::failed(jumper.leave(0x32, "", "")) && !jumper.client.console().relaunch(), "toujours rien de prêt");
}

void relaunch_test() {
    Jumper first;
    check(first.leave(0x34, "avant", "") == 0 && !first.client.console().finished(), "message d'avance");
    check(first.prepare(0, title_low, title_high) == 0 && first.client.send(*first.apt, 0x33) == 0 && first.client.word(5) == title_low &&
              first.client.word(6) == title_high && first.client.word(7) == 2, "départ prévu");
    check(!first.client.console().relaunch() && first.leave(0x32, "partie 3", "sceau") == 0, "départ");
    check(first.client.console().finished(), "le programme s'arrête");
    auto jump = first.client.console().relaunch();
    check(jump && jump->from == (std::uint64_t{title_high} << 32U | title_low), "et se relance");

    Jumper second{std::move(jump)};
    second.receive(0x20, 0x20);
    check(second.client.word(2) == title_low && second.client.word(3) == title_high && second.client.word(4) == 1, "message reçu");
    check(second.text(received, 10) == std::string("partie 3") + std::string(2, '\0') && second.text(received_seal, 6) == std::string("sceau") + '\0',
          "son texte et son sceau");
    second.receive(4, 2);
    check(second.text(received, 5) == "part\xaa" && second.text(received_seal, 3) == "sc\xaa", "coupés à la taille des tampons");
    check(!second.client.console().relaunch() && second.prepare(caller) == 0 && second.leave(0x32, "", "") == 0 &&
              second.client.console().relaunch()->message.empty(), "retour à celui qui l'a lancé");
}

// Un message trop long est coupé, comme par la console.
void limits_test() {
    Jumper jumper;
    check(jumper.prepare(itself) == 0 && jumper.leave(0x32, std::string(0x380, 'm'), std::string(0x30, 's')) == 0, "départ");
    const auto jump = jumper.client.console().relaunch();
    check(jump && jump->message.size() == 0x300 && jump->seal.size() == 0x20, "message coupé");
    Jumper homebrew{{}, true};
    check(homebrew.client.send(*homebrew.apt, 0x33) == 0 && homebrew.client.word(4) == 1, "depuis la carte SD");
}

// L'état garde ce qui est arrivé et ce qui se prépare.
void state_test() {
    Jumper jumper{ApplicationJump{0x55, {'a', 'b'}, {'c'}}};
    check(jumper.prepare(itself) == 0, "départ prévu");
    Jumper later;
    later.client.console().load_state(jumper.client.console().save_state());
    later.apt = later.client.open("APT:U");
    later.receive(4, 4);
    check(later.client.word(2) == 0x55 && later.client.word(4) == 1 && later.text(received, 3) == std::string("ab") + '\0', "message retrouvé");
    check(later.leave(0x32, "x", "") == 0 && later.client.console().relaunch()->message == std::vector<std::uint8_t>{'x'}, "départ retrouvé");
    Jumper fresh;
    Jumper emptied{ApplicationJump{0x55, {'a', 'b'}, {'c'}}};
    emptied.client.console().load_state(fresh.client.console().save_state());
    emptied.apt = emptied.client.open("APT:U");
    emptied.receive(4, 4);
    check(emptied.client.word(4) == 0, "aucun message dans l'état");
}

} // namespace

int main() {
    first_run_test();
    refused_test();
    relaunch_test();
    limits_test();
    state_test();
}
