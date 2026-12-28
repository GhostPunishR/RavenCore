#include "services/accessory_service.hpp"

#include "services/request.hpp"

#include <array>

namespace ravenemu::n3ds {

namespace {

// Aucune source ne donne ces codes : ils suivent le modèle des autres services.
constexpr auto refused =
    result::make(result::Level::status, result::Summary::invalid_state, result::Module::ir, result::not_initialized_value);
constexpr auto bad_memory =
    result::make(result::Level::permanent, result::Summary::invalid_argument, result::Module::ir, result::invalid_combination_value);

constexpr std::uint32_t status_size = 0x10;
constexpr std::uint8_t network = 1;  // un numéro tiré au hasard, sur la console

} // namespace

// InitializeIrnop et InitializeIrnopShared. La mémoire partagée contient, avec la seconde,
// l'état de la liaison et de chaque file ; puis la file de réception et celle d'envoi, qui
// reste vide : un message part aussitôt.
bool AccessoryService::start(const Request& request, bool shows_status) {
    const auto size = request.word(1), receive_size = request.word(2), receive_count = request.word(3), send_size = request.word(4);
    const SharedBlock block{kernel_.memory.physical(), request.object<MemoryBlock>(8)};
    const auto header = shows_status ? status_size + 2 * ReceivedPackets::info_size : 0U;
    const auto wanted = std::uint64_t{header} + receive_size + send_size;
    if (wanted > size || !block.contains(0, size) || !ReceivedPackets::valid(receive_size, receive_count)) return false;
    memory_ = request.object<MemoryBlock>(8);
    shows_status_ = shows_status;
    send_size_ = send_size;
    packets_ = {shows_status ? status_size + ReceivedPackets::info_size : 0U, receive_size, receive_count, shows_status};
    packets_.show(block);
    if (shows_status) block.write(header - ReceivedPackets::info_size + receive_size, std::array<std::uint8_t, ReceivedPackets::info_size>{});
    show_status();
    return true;
}

void AccessoryService::stop() {
    disconnect();
    memory_.reset();
    packets_ = {};
}

void AccessoryService::connect(std::uint32_t machine) {
    pad_.fall_silent();
    link_ = circle_pad_pro_ && machine == CirclePadPro::machine_id ? Link::connected : Link::connecting;
    if (link_ == Link::connected) kernel_.signal(*link_changed_);
    show_status();
}

void AccessoryService::disconnect() {
    if (link_ == Link::none) return;
    link_ = Link::none;
    pad_.fall_silent();
    kernel_.signal(*link_changed_);
    show_status();
}

bool AccessoryService::send(const Request& request) {
    const auto size = request.word(1);
    if (link_ != Link::connected || size == 0 || size > send_size_) return false;
    pad_.receive(request.read(request.word(3), size), kernel_.now());
    kernel_.signal(*sent_);
    return true;
}

void AccessoryService::receive() {
    while (const auto message = pad_.next_message(kernel_.now()))
        if (packets_.add(shared(), network, *message)) kernel_.signal(*received_);
}

// Les derniers codes d'erreur, nuls, et le rôle dans la liaison, inconnu, restent à zéro.
void AccessoryService::show_status() const {
    if (!memory_ || !shows_status_) return;
    std::array<std::uint8_t, status_size> status{};
    const auto connected = link_ == Link::connected;
    status[0x8] = static_cast<std::uint8_t>(link_);
    status[0x9] = link_ == Link::connecting;
    status[0xb] = own_id_;
    status[0xc] = connected;
    status[0xd] = connected ? network : std::uint8_t{0};
    status[0xe] = 1;
    shared().write(0, status);
}

void AccessoryService::handle(Request& request) {
    const auto answer = [&request](std::uint32_t value) {
        request.reply(result::success, 2);
        request.set(2, value);
    };
    const auto give = [&request](const std::shared_ptr<Event>& event) {
        request.reply(result::success, 1, 2);
        request.set_handles(2, {event});
    };
    const auto when_open = [&](auto action) {
        if (!memory_) return request.reply(refused);
        action();
        request.reply(result::success);
    };
    switch (const auto command = request.command()) {
    case 0x01:  // InitializeIrnop
    case 0x18:  // InitializeIrnopShared
        if (memory_) return request.reply(refused);
        return request.reply(start(request, command == 0x18) ? result::success : bad_memory);
    case 0x02:  // FinalizeIrnop
        stop();
        return request.reply(result::success);
    case 0x03: return when_open([this] { packets_.clear(shared()); });  // ClearReceiveBuffer
    case 0x04: return when_open([] {});                                 // ClearSendBuffer
    case 0x05:                                                          // WaitConnection
    case 0x07:                                                          // AutoConnection
    case 0x08: return when_open([this] { connect(0); });                // AnyConnection : personne n'appelle
    case 0x06: return when_open([&] { connect(request.word(1) & 0xffU); });  // RequireConnection
    case 0x09: return when_open([this] { disconnect(); });                   // Disconnect
    case 0x0a: return give(received_);                                       // GetReceiveEvent
    case 0x0b: return give(sent_);                                           // GetSendEvent
    case 0x0c: return give(link_changed_);                                   // GetConnectionStatusEvent
    case 0x0d:                                                               // SendIrnop
    case 0x0e: return request.reply(send(request) ? result::success : refused);  // SendIrnopLarge
    case 0x11:                                                               // GetLatestReceiveErrorResult
    case 0x12: return answer(result::success);                               // GetLatestSendErrorResult
    case 0x13: return answer(static_cast<std::uint32_t>(link_));             // GetConnectionStatus
    case 0x14: return answer(link_ == Link::connecting);                     // GetTryingToConnectStatus
    case 0x17: return answer(0);                                             // GetConnectionRole
    case 0x19: return when_open([&] { packets_.release(shared(), request.word(1)); });  // ReleaseReceivedData
    case 0x1a:                                                               // SetOwnMachineId
        own_id_ = static_cast<std::uint8_t>(request.word(1));
        show_status();
        return request.reply(result::success);
    default: return request.unsupported("ir:USER");
    }
}

} // namespace ravenemu::n3ds
