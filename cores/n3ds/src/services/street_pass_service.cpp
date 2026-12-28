#include "services/street_pass_service.hpp"

#include "services/owner_profile.hpp"
#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace ravenemu::n3ds {

namespace {

using Item = StreetPassBoxes::Item;
using Status = StreetPassBoxes::Status;
using result::Level;
using result::Module;
using result::Summary;

constexpr std::uint32_t seal_key_size = 0x20;

// Codes déduits de leur construction : aucune source publique ne donne leur valeur.
constexpr auto not_there = result::nothing_there(Module::cec);
constexpr auto no_room = result::make(Level::status, Summary::out_of_resource, Module::cec, result::out_of_memory_value);
constexpr auto wrong_message = result::make(Level::permanent, Summary::invalid_argument, Module::cec, result::invalid_combination_value);
constexpr auto wrong_item = result::make(Level::permanent, Summary::invalid_argument, Module::cec, result::invalid_enum_value);
constexpr auto not_opened = result::make(Level::permanent, Summary::invalid_state, Module::cec, result::not_initialized_value);

Result code(Status status) noexcept {
    switch (status) {
    case Status::done: return result::success;
    case Status::not_found: return not_there;
    case Status::full: return no_room;
    case Status::invalid: break;
    }
    return wrong_message;
}

StreetPassBoxes::MessageId message_id(const Request& request, unsigned buffer_index) {
    StreetPassBoxes::MessageId id{};
    std::ranges::copy(request.read(request.lent_buffer(buffer_index).address, id.size()), id.begin());
    return id;
}

} // namespace

// Le bit 1 demande à lire et le bit 2 à écrire. Le sens des autres n'est pas connu : tout
// ce qui dépasse la simple lecture permet ici de créer ce qui manque.
Result StreetPassService::open(std::uint32_t title, std::uint32_t item, std::uint32_t flags, std::uint32_t& size) {
    constexpr std::uint32_t reads = 1U << 1U;
    opened_ = {};
    const auto kind = static_cast<Item>(item);
    if (!StreetPassBoxes::is_openable(kind)) return wrong_item;
    const auto writable = (flags & ~reads) != 0;
    const auto file = boxes().find(title, kind);
    if (!file && !writable) return not_there;
    if (StreetPassBoxes::is_folder(kind)) return code(boxes().create_folder(title, kind));
    if (file) size = static_cast<std::uint32_t>(file->bytes.size());
    opened_ = {title, item, writable};
    return result::success;
}

Result StreetPassService::read(Request& request, unsigned buffer_index, std::uint32_t& size) {
    if (opened_.item == 0) return not_opened;
    const auto file = boxes().find(opened_.title, static_cast<Item>(opened_.item));
    if (!file) return not_there;
    size = request.write(request.lent_buffer(buffer_index), file->bytes);
    return result::success;
}

Result StreetPassService::write(Request& request, unsigned buffer_index) {
    if (opened_.item == 0 || !opened_.writable) return not_opened;
    const auto buffer = request.lent_buffer(buffer_index);
    return code(boxes().write(opened_.title, static_cast<Item>(opened_.item), request.read(buffer.address, buffer.size)));
}

void StreetPassService::read_message(Request& request, bool sealed) {
    const auto message = boxes().message(request.word(1), request.word(2) != 0, message_id(request, 5));
    const unsigned translated = sealed ? 6 : 4;
    auto status = message ? result::success : not_there;
    if (message && sealed && !StreetPassBoxes::sealed_with(message->bytes, request.read(request.lent_buffer(7).address, seal_key_size)))
        status = wrong_message;
    const auto size = status == result::success ? request.write(request.lent_buffer(sealed ? 9 : 7), message->bytes) : 0U;
    request.reply(status, 2, translated);
    request.set(2, size);
}

void StreetPassService::write_message(Request& request, bool sealed) {
    const auto id_index = sealed ? 9U : 7U;
    const auto buffer = request.lent_buffer(5);
    auto message = request.read(buffer.address, buffer.size);
    auto id = message_id(request, id_index);
    auto status = Status::done;
    if (sealed && !StreetPassBoxes::seal(message, request.read(request.lent_buffer(7).address, seal_key_size))) status = Status::invalid;
    if (status == Status::done) status = boxes().add_message(request.word(1), request.word(2) != 0, id, message);
    if (status == Status::done) request.write({request.lent_buffer(id_index).address, static_cast<std::uint32_t>(id.size())}, id);
    request.reply(code(status), 1, sealed ? 6 : 4);
}

void StreetPassService::remove(Request& request) {
    const auto title = request.word(1);
    const auto item = static_cast<Item>(request.word(2));
    auto status = wrong_item;
    if (item == Item::received_message || item == Item::sent_message)
        status = code(boxes().remove_message(title, item == Item::sent_message, message_id(request, 5)));
    else if (StreetPassBoxes::is_openable(item))
        status = code(boxes().remove(title, item));
    request.reply(status, 1, 2);
}

// Des réglages de la console, sous une autre forme.
void StreetPassService::system_information(Request& request) {
    const auto answer = [&request](std::span<const std::uint8_t> bytes) {
        request.write(request.lent_buffer(6), bytes);
        request.reply(result::success, 1, 4);
    };
    switch (request.word(2)) {
    case 1: return answer(accepted_agreement);                  // version du contrat accepté
    case 2: return answer(std::array<std::uint8_t, 1>{1});      // il l'est
    case 3: return answer(std::array<std::uint8_t, 1>{0});      // aucune restriction parentale
    default: return request.unsupported("cecd");
    }
}

void StreetPassService::handle(Request& request) {
    std::uint32_t size = 0;
    switch (request.command()) {
    case 0x01: {                                                // Open
        const auto status = open(request.word(1), request.word(2), request.word(3), size);
        request.reply(status, 2);
        return request.set(2, size);
    }
    case 0x02: {                                                // Read
        const auto status = read(request, 2, size);
        request.reply(status, 2, 2);
        return request.set(2, size);
    }
    case 0x03: return read_message(request, false);             // ReadMessage
    case 0x04: return read_message(request, true);              // ReadMessageWithHMAC
    case 0x05: return request.reply(write(request, 2), 1, 2);   // Write
    case 0x06: return write_message(request, false);            // WriteMessage
    case 0x07: return write_message(request, true);             // WriteMessageWithHMAC
    case 0x08: return remove(request);                          // Delete
    case 0x0a: return system_information(request);              // GetSystemInfo
    // La recherche ne commence jamais. Un programme qui attend qu'elle change la relit.
    case 0x0b:                                                  // Start
    case 0x0c:                                                  // Stop
        kernel_.signal(*state_changed_);
        return request.reply(result::success);
    case 0x0e:                                                  // GetCecdState : au repos
        request.reply(result::success, 2);
        return request.set(2, 1);
    case 0x0f:                                                  // GetCecInfoEventHandle
    case 0x10:                                                  // GetChangeStateEventHandle
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {request.command() == 0x0f ? encounter_ : state_changed_});
    case 0x11: {                                                // OpenAndWrite
        auto status = open(request.word(2), request.word(3), ~0U, size);
        if (status == result::success) status = write(request, 7);
        opened_ = {};
        return request.reply(status, 1, 2);
    }
    case 0x12: {                                                // OpenAndRead
        constexpr std::uint32_t only_reads = 0;
        auto status = open(request.word(2), request.word(3), only_reads, size);
        size = 0;
        if (status == result::success) status = read(request, 7, size);
        opened_ = {};
        request.reply(status, 2, 2);
        return request.set(2, size);
    }
    case 0x1e:                                                  // GetEventLog : journal vide
        request.reply(result::success, 2, 2);
        return request.set(2, 0);
    case 0x1f:                                                  // GetEventLogStart
    case 0x20: return request.reply_zeros(1);                   // GetEventLogEntryCount
    default: return request.unsupported("cecd");
    }
}

} // namespace ravenemu::n3ds
