#include "check.hpp"
#include "service_client.hpp"

#include "infrared/crc8.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <vector>

/** « ir:USER » et le Circle Pad Pro : liaison, demandes, messages reçus et états. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t shared = buffer + 0x1000, request_place = buffer;
constexpr std::uint32_t status = shared, queue = shared + 0x10, entries = shared + 0x20;
constexpr std::uint32_t send_size = 0x40;
constexpr std::uint8_t circle_pad = 1;

constexpr std::uint32_t initialize = 0x0018'0182, finalize = 0x2, clear_received = 0x3, require = 0x6, any = 0x8, disconnect = 0x9;
constexpr std::uint32_t receive_event = 0xa, send_event = 0xb, link_event = 0xc, send = 0x000d'0042, link_status = 0x13, trying = 0x14;
constexpr std::uint32_t release = 0x19, set_own_id = 0x1a;

Settings with_accessory(bool plugged) {
    Settings settings;
    settings.circle_pad_pro = plugged;
    return settings;
}

// Un programme qui a ouvert la liaison. `room` : place de ses messages.
struct Player {
    explicit Player(bool plugged = true, std::uint32_t messages = 4, std::uint32_t bytes = 0x100)
        : client(with_accessory(plugged)), capacity(messages), room(bytes) {
        infrared = client.open("ir:USER");
        block->pages = pages();
        handle = client.kernel().handles.add(block);
    }
    std::vector<std::uint32_t> pages() {
        std::vector<std::uint32_t> result;
        for (std::uint32_t page = 0; page < 2; ++page) result.push_back(client.kernel().memory.physical_address(shared + page * page_size));
        return result;
    }

    Result start(std::uint32_t command = initialize) {
        return client.send(*infrared, command, {2 * page_size, capacity * 8 + room, capacity, send_size, 4, 4, 0, handle});
    }
    Result ask(Bytes bytes) {
        const auto size = static_cast<std::uint32_t>(bytes.size());
        bytes.resize((bytes.size() + 3) & ~std::size_t{3});
        for (std::uint32_t at = 0; at < bytes.size(); at += 4) {
            std::uint32_t word = 0;
            std::memcpy(&word, bytes.data() + at, 4);
            client.write(request_place + at, word);
        }
        return client.send(*infrared, send, {size, size << 14U | 2U, request_place});
    }
    std::uint32_t answer(std::uint32_t command) { return client.send(*infrared, command) == result::success ? client.word(2) : ~0U; }
    std::shared_ptr<Event> event(std::uint32_t command) {
        check(client.send(*infrared, command) == result::success, "événement donné");
        return client.object<Event>(3);
    }
    std::uint8_t byte(std::uint32_t address) { return static_cast<std::uint8_t>(client.read(address & ~3U) >> 8U * (address & 3U)); }
    std::uint32_t waiting() { return client.read(queue + 8); }
    // Le plus ancien message : son emballage vérifié, il est rendu puis ôté.
    std::optional<Bytes> take() {
        if (waiting() == 0) return std::nullopt;
        const auto first = client.read(queue);
        const auto at = client.read(entries + first * 8), size = client.read(entries + first * 8 + 4);
        Bytes packet;
        for (std::uint32_t index = 0; index < size; ++index) packet.push_back(byte(entries + capacity * 8 + (at + index) % room));
        check(packet.size() >= 4 && packet[0] == 0xa5 && packet[1] == byte(status + 0xd) && packet[1] != 0, "marque et numéro du réseau");
        const auto long_size = (packet[2] & 0x40U) != 0;
        const auto payload = long_size ? (packet[2] & 0x3fU) << 8U | packet[3] : packet[2];
        const std::size_t begin = long_size ? 4 : 3;
        check(packet.size() == begin + payload + 1 && (!long_size || payload >= 0x40), "taille du message");
        check(crc8(std::span{packet}.first(packet.size() - 1)) == packet.back(), "somme de contrôle");
        check(client.send(*infrared, release, {1}) == result::success, "message lu");
        return Bytes(packet.begin() + static_cast<std::ptrdiff_t>(begin), packet.end() - 1);
    }
    std::optional<Bytes> last() {
        std::optional<Bytes> result;
        while (auto message = take()) result = std::move(message);
        return result;
    }
    void frames(unsigned count, const Controls& controls = {}) {
        for (unsigned index = 0; index < count; ++index) client.console().run_frame(controls);
    }

    Client client;
    std::uint32_t capacity, room;
    std::shared_ptr<Service> infrared;
    std::shared_ptr<MemoryBlock> block = std::make_shared<MemoryBlock>();
    std::uint32_t handle{};
};

void checksum_test() {
    // Valeur de contrôle publiée du CRC-8 : celle de « 123456789 ».
    constexpr std::array<std::uint8_t, 9> digits{'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    check(crc8(digits) == 0xf4 && crc8({}) == 0, "CRC-8-CCITT");
}

void link_test() {
    Player player;
    check(result::failed(player.client.send(*player.infrared, require, {circle_pad})), "liaison pas encore ouverte");
    check(player.start() == result::success && result::failed(player.start()), "ouverte une seule fois");
    check(player.byte(status + 0xe) == 1 && player.byte(status + 8) == 0 && player.byte(status + 0xc) == 0, "ouverte, personne au bout");
    const auto changed = player.event(link_event);
    check(!changed->signaled && result::failed(player.ask({1, 10, 48})), "rien à qui parler");
    check(player.client.send(*player.infrared, require, {circle_pad}) == result::success, "Circle Pad Pro demandé");
    check(changed->signaled && player.answer(link_status) == 2 && player.answer(trying) == 0, "il répond");
    check(player.byte(status + 8) == 2 && player.byte(status + 0xc) == 1 && player.byte(status + 0xd) != 0, "le programme le voit dans sa mémoire");
    check(player.client.send(*player.infrared, set_own_id, {0x5a}) == result::success && player.byte(status + 0xb) == 0x5a, "numéro de la console");
    changed->signaled = false;
    check(player.client.send(*player.infrared, disconnect) == result::success && changed->signaled && player.answer(link_status) == 0 &&
              player.byte(status + 0xc) == 0 && player.byte(status + 0xd) == 0,
          "liaison coupée");
    check(player.client.send(*player.infrared, any) == result::success && player.answer(link_status) == 1 && player.answer(trying) == 1 &&
              player.byte(status + 9) == 1,
          "personne d'autre n'appelle");
    check(player.client.send(*player.infrared, finalize) == result::success && player.start() == result::success && player.answer(link_status) == 0,
          "fermée puis rouverte");

    Player alone{false};
    check(alone.start() == result::success && alone.client.send(*alone.infrared, require, {circle_pad}) == result::success, "accessoire absent");
    check(!alone.event(link_event)->signaled && alone.answer(link_status) == 1, "la recherche continue");
    check(player.client.log.empty() && alone.client.log.empty(), "commandes connues");
}

void report_test() {
    Player player;
    check(player.start() == result::success && player.client.send(*player.infrared, require, {circle_pad}) == result::success, "branché");
    const auto received = player.event(receive_event), sent = player.event(send_event);
    player.frames(2);
    check(player.waiting() == 0 && !received->signaled && !sent->signaled, "rien sans demande");
    check(player.ask({1, 10, 48}) == result::success && sent->signaled && player.waiting() == 0, "commandes demandées toutes les 10 ms");
    player.frames(1);
    check(received->signaled && player.waiting() == 1, "une première réponse en 16,7 ms");
    check(player.take() == Bytes{0x10, 0x00, 0x08, 0x80, 0xff, 0}, "au repos, pile pleine");

    Controls controls;
    controls.second_stick_x = 156;
    controls.second_stick_y = -100;
    controls.buttons = button::zl;
    player.frames(2, controls);
    // 0x800 + 156 × 8 = 0xce0 et 0x800 − 100 × 8 = 0x4e0.
    check(player.last() == Bytes{0x10, 0xe0, 0x0c, 0x4e, 0xdf, 0}, "second stick, et ZL pressé : son bit à zéro");
    controls = {};
    controls.buttons = button::zr | button::a;
    player.frames(2, controls);
    check(player.last()->at(4) == 0xbf, "ZR");
    controls.buttons = button::r;
    player.frames(2, controls);
    check(player.last()->at(4) == 0x7f, "R");
    controls.second_stick_x = 32'767;
    controls.second_stick_y = -32'768;
    player.frames(2, controls);
    check(*player.last() == Bytes{0x10, 0xff, 0x0f, 0x00, 0x7f, 0}, "jamais au-delà de douze bits");

    unsigned count = 0;
    for (unsigned frame = 0; frame < 60; ++frame) {
        player.frames(1);
        while (player.take()) ++count;
    }
    check(count >= 99 && count <= 101, "cent réponses par seconde");
    check(player.client.send(*player.infrared, disconnect) == result::success, "liaison coupée");
    player.frames(3);
    check(player.waiting() == 0, "il se tait");
    check(player.client.send(*player.infrared, require, {circle_pad}) == result::success && player.ask({1, 10, 48}) == result::success &&
              player.client.send(*player.infrared, any) == result::success,
          "rebranché, puis une autre recherche");
    player.frames(3);
    check(player.waiting() == 0, "qui coupe la liaison elle aussi");
}

void calibration_test() {
    Player player;
    check(player.start() == result::success && player.client.send(*player.infrared, require, {circle_pad}) == result::success, "branché");
    check(player.ask({2, 1, 0x10, 0, 0x50, 0}) == result::success, "réglage d'usine demandé");
    player.frames(1);
    const auto answer = player.take();
    check(answer && answer->size() == 5 + 0x50 && std::equal(answer->begin(), answer->begin() + 5, Bytes{0x11, 0x10, 0, 0x50, 0}.begin()),
          "place et taille rappelées, dans un long message");
    const auto set = std::span{*answer}.subspan(5, 0x10);
    check(crc8(set.first(0xf)) == set[0xf] && std::ranges::equal(set, std::span{*answer}.subspan(5 + 0x40, 0x10)), "exemplaires contrôlés, tous pareils");
    // Ce que le jeu en fait : (valeur − centre) × échelle / 8.
    const auto center = set[1] | (set[2] & 0xfU) << 8U;
    std::uint32_t bits = 0;
    std::memcpy(&bits, set.data() + 4, 4);
    const auto place = (static_cast<float>(0x800 + 156 * 8) - static_cast<float>(center)) * std::bit_cast<float>(bits) / 8;
    check(place == 156 && set[2] >> 4U == 0 && set[3] == 0x80, "la course du premier stick");

    check(player.ask({2, 1, 4, 0, 4, 0}) == result::success, "un morceau");
    player.frames(1);
    check(player.take() == Bytes{0x11, 4, 0, 4, 0, set[4], set[5], set[6], set[7]}, "à la place demandée");
    for (const std::uint8_t kind : {std::uint8_t{3}, std::uint8_t{4}, std::uint8_t{5}}) {
        check(player.ask({kind, 1}) == result::success, "demande connue");
        player.frames(1);
        check(player.take()->front() == 0x0f + kind, "et sa réponse");
    }
    check(player.ask({9, 1}) == result::success && player.ask({1}) == result::success && player.ask({2, 1, 0, 0}) == result::success, "demandes incomplètes");
    player.frames(2);
    check(player.waiting() == 0, "sans réponse");
}

void queue_test() {
    // Trois messages de dix octets, dans vingt-cinq : le troisième n'y tient pas.
    Player player{true, 3, 25};
    check(player.start() == result::success && player.client.send(*player.infrared, require, {circle_pad}) == result::success, "branché");
    check(player.ask({1, 5, 28}) == result::success, "commandes demandées");
    player.frames(5);
    check(player.waiting() == 2 && player.client.read(queue) == 0 && player.client.read(queue + 4) == 2, "plus de place : les suivants sont perdus");
    Controls controls;
    for (unsigned turn = 0; turn < 12; ++turn) {
        controls.second_stick_x = static_cast<std::int16_t>(turn);
        check(player.take().has_value(), "place rendue");
        player.frames(2, controls);
        check(player.waiting() == 2, "un message de plus, à cheval sur la fin");
    }
    check(player.take() && player.take()->at(1) == 11 * 8, "dans l'ordre");
    player.frames(2);
    check(player.client.send(*player.infrared, clear_received) == result::success && player.waiting() == 0 &&
              player.client.read(queue) == player.client.read(queue + 4),
          "file vidée");
    check(player.client.send(*player.infrared, release, {1000}) == result::success && player.waiting() == 0, "rien à ôter");
    player.frames(2);
    check(player.last().has_value(), "elle sert encore");
}

void refused_test() {
    Player player;
    const auto open = [&](std::uint32_t size, std::uint32_t receive, std::uint32_t count, std::uint32_t handle) {
        return result::failed(player.client.send(*player.infrared, initialize, {size, receive, count, send_size, 4, 4, 0, handle}));
    };
    check(open(2 * page_size, 0x100, 4, 0xdead) && open(3 * page_size, 0x100, 4, player.handle), "mémoire absente ou trop petite");
    check(open(2 * page_size, 0x100, 0, player.handle) && open(2 * page_size, 0x20, 4, player.handle), "aucune place pour un message");
    check(open(0x100, 0x100, 4, player.handle) && open(2 * page_size, 0xffff'ffff, 4, player.handle), "files plus grandes que la mémoire");
    check(player.start() == result::success && player.client.send(*player.infrared, require, {circle_pad}) == result::success, "puis ouverte");
    check(result::failed(player.ask({})) && result::failed(player.ask(Bytes(send_size + 1, 1))), "envoi vide ou trop grand");

    // Sans l'état de la liaison, la mémoire partagée ne contient que les deux files.
    Player plain;
    plain.client.write(shared + 0xc, 0x1234'5678);
    check(plain.start(0x0001'0182) == result::success && plain.client.send(*plain.infrared, require, {circle_pad}) == result::success, "ouverte sans partager l'état");
    check(plain.ask({1, 10, 48}) == result::success, "commandes demandées");
    plain.frames(1);
    check(plain.client.read(shared) == 0 && plain.client.read(shared + 4) == 10 && plain.byte(shared + 4 * 8) == 0xa5, "la réception commence la mémoire");
    check(plain.client.read(shared + 0xc) == 0x1234'5678, "rien d'autre n'y est écrit");
}

void state_test() {
    Player player;
    check(player.start() == result::success && player.client.send(*player.infrared, require, {circle_pad}) == result::success, "branché");
    check(player.ask({1, 10, 48}) == result::success, "commandes demandées");
    player.frames(1);
    const auto state = player.client.console().save_state();
    // L'accessoire vient avec l'état, même dans une console qui ne l'avait pas.
    Client other{with_accessory(false)};
    other.console().load_state(state);
    Controls controls;
    controls.second_stick_y = 50;
    player.frames(3, controls);
    for (unsigned frame = 0; frame < 3; ++frame) other.console().run_frame(controls);
    check(player.waiting() > 1 && player.client.console().save_state() == other.console().save_state(), "la liaison continue à l'identique");
}

} // namespace

int main() {
    checksum_test();
    link_test();
    report_test();
    calibration_test();
    queue_test();
    refused_test();
    state_test();
}
