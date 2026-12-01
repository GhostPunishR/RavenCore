#include <ravenemu/gbc/core.hpp>
#include <ravenemu/remote_link.hpp>

#include "check.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

// Câble distant et changement de machine (état relu, redémarrage, câble
// retiré) : un octet du partenaire qui attend encore son cycle reçoit sa
// réponse, lignes au repos (0xFF), au lieu d'être oublié. Sinon le partenaire,
// qui attend chaque réponse en temps réel, resterait bloqué. Et l'avance prise
// sur l'image suivante pour le câble survit à un état relu (format 13).
namespace {

using namespace ravenemu;
using ravenemu::testing::check;

// Deux câbles reliés en mémoire : « partner » joue l'autre console à la main.
struct Pair {
    std::unique_ptr<RemoteLink> partner;
    std::unique_ptr<RemoteLink> console;
    Pair() {
        partner = std::make_unique<RemoteLink>(RemoteLink::Family::game_boy,
                                               [this](std::span<const std::uint8_t> bytes) { static_cast<void>(console->receive(bytes)); });
        console = std::make_unique<RemoteLink>(RemoteLink::Family::game_boy,
                                               [this](std::span<const std::uint8_t> bytes) { static_cast<void>(partner->receive(bytes)); });
    }
};

// ROM seule de 32 Kio : `jr .` en 0150h.
std::vector<std::uint8_t> idle_rom() {
    std::vector<std::uint8_t> rom(0x8000);
    rom[0x101] = 0xc3;  // jp 0150h
    rom[0x102] = 0x50;
    rom[0x103] = 0x01;
    rom[0x150] = 0x18;  // jr .
    rom[0x151] = 0xfe;
    std::uint8_t sum = 0;
    for (std::size_t index = 0x134; index <= 0x14c; ++index) sum = static_cast<std::uint8_t>(sum - rom[index] - 1U);
    rom[0x14d] = sum;
    return rom;
}

// Échantillons produits depuis le dernier retrait.
std::size_t drain_audio(Core& core) {
    std::vector<std::int16_t> audio(4096);
    std::size_t total = 0;
    for (std::size_t read = 0; (read = core.read_audio(audio)) > 0;) total += read;
    return total;
}

// Échantillons de l'image jouée.
std::size_t run_frame(Core& core) {
    std::vector<std::int32_t> framebuffer(160 * 144);
    core.run_frame(framebuffer, false);
    return drain_audio(core);
}

std::uint16_t version_of(const std::vector<std::uint8_t>& state) {
    return static_cast<std::uint16_t>((state[4] << 8U) | state[5]);
}

void send(RemoteLink& link, std::uint32_t id, std::uint32_t interval) {
    link.send(RemoteLink::Transfer{id, RemoteLink::Mode::game_boy, 0x40U + id, 0, interval});
}

// Réponse du partenaire au transfert `id`, s'il l'a reçue.
std::optional<std::uint32_t> reply_to(RemoteLink& link, std::uint32_t id) {
    std::optional<std::uint32_t> data;
    while (auto message = link.take())
        if (const auto* reply = std::get_if<RemoteLink::Reply>(&*message); reply != nullptr && reply->id == id) data = reply->data;
    return data;
}

// L'octet 3 arrive quand la console a déjà avancé, entre deux images, jusqu'à
// la limite de l'image (service_remote_link) : il attend encore son cycle.
// `change` remplace ou débranche alors la machine.
std::optional<std::uint32_t> deferred_reply(const std::function<void(Core&, Pair&)>& change) {
    Pair pair;
    auto core = gbc::make_core();
    core->load_rom(idle_rom(), {});
    check(core->connect_remote_link(pair.console.get(), 0), "câble distant branché");
    pair.partner->set_connected(true);
    pair.console->set_connected(true);
    run_frame(*core);
    send(*pair.partner, 1, 0);
    core->service_remote_link();
    send(*pair.partner, 2, 35'112);
    core->service_remote_link();
    send(*pair.partner, 3, 35'112);
    core->service_remote_link();
    check(!reply_to(*pair.partner, 3), "octet 3 encore en attente de son cycle");
    change(*core, pair);
    for (int frame = 0; frame < 4; ++frame) run_frame(*core);
    return reply_to(*pair.partner, 3);
}

// L'octet 2 attend 30 000 cycles : entre deux images, la console avance
// d'autant dans l'image suivante. L'état prend cette avance ; relu, il la
// rend, et l'image suivante ne joue que le reste, comme sans relecture.
void advance_test() {
    Pair pair;
    auto core = gbc::make_core();
    core->load_rom(idle_rom(), {});
    check(core->connect_remote_link(pair.console.get(), 0), "câble distant branché");
    pair.partner->set_connected(true);
    pair.console->set_connected(true);
    const auto full = run_frame(*core);
    check(version_of(core->save_state()) == 12, "sans avance : format 12, lu par les versions précédentes");
    send(*pair.partner, 1, 0);
    core->service_remote_link();
    send(*pair.partner, 2, 30'000);
    core->service_remote_link();
    check(drain_audio(*core) > 0, "avance jouée entre deux images");
    const auto state = core->save_state();
    check(version_of(state) == 13, "avance du câble distant : format 13");
    const auto continued = run_frame(*core);
    core->load_state(state);
    const auto restored = run_frame(*core);
    check(continued < full && restored == continued && core->save_state() != state,
          "état relu : l'image suivante reprend où elle en était");
    const auto refused = [&](std::uint32_t carried) {
        auto bytes = state;
        for (std::size_t index = 0; index < 4; ++index)
            bytes[bytes.size() - 4 + index] = static_cast<std::uint8_t>(carried >> (24U - 8U * index));
        try {
            core->load_state(bytes);
        } catch (const SaveStateError&) {
            return true;
        }
        return false;
    };
    check(refused(0) && refused(70'224), "avance hors de l'image refusée");
}

} // namespace

int main() {
    advance_test();
    const auto kept = deferred_reply([](Core&, Pair&) {});
    check(kept.has_value(), "sans changement de machine, l'octet attendu est servi à son cycle");
    const auto restored = deferred_reply([](Core& core, Pair&) { core.load_state(core.save_state()); });
    check(restored == 0xffU, "état relu : le partenaire reçoit 0xFF au lieu d'attendre sans fin");
    const auto reset = deferred_reply([](Core& core, Pair&) { core.reset(); });
    check(reset == 0xffU, "redémarrage : le partenaire reçoit 0xFF");
    const auto unplugged = deferred_reply([](Core& core, Pair&) { check(core.connect_remote_link(nullptr, 0), "câble retiré"); });
    check(unplugged == 0xffU, "câble retiré : le partenaire reçoit 0xFF");
    return 0;
}
