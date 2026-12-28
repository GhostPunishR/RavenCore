#include "services/jump_commands.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace ravenemu::n3ds {

bool JumpCommands::handle(Request& request) {
    switch (request.command()) {
    case 0x31: prepare(request); return true;
    case 0x32: jump(request); return true;
    case 0x33:  // GetProgramIdOnApplicationJump : celui qui part, et celui qui vient
        request.reply(result::success, 7);
        request.set_wide(2, program_id_);
        request.set(4, media());
        request.set_wide(5, prepared_ ? program_id_ : 0U);
        request.set(7, prepared_ ? media() : 0U);
        return true;
    case 0x34:  // SendDeliverArg
        keep_departure(request);
        request.reply(result::success);
        return true;
    case 0x35: receive_arrival(request); return true;
    case 0x45:  // GetWirelessRebootInfo : aucun jeu reçu d'une autre console
        request.clear(request.reply_buffer(0));
        request.reply(result::success);
        return true;
    case 0x51:  // GetStartupArgument : aucun
        request.clear(request.reply_buffer(0));
        request.reply_zeros(1);
        return true;
    default: return false;
    }
}

// PrepareToDoApplicationJump. Le programme se nomme (0), rappelle celui qui l'a lancé (1),
// ou se demande lui-même (2).
void JumpCommands::prepare(Request& request) {
    const auto choice = request.word(1) & 0xffU;
    const auto wanted = request.wide(2);
    if (choice != 2 && !(choice == 1 && arrival_) && !(choice == 0 && wanted == program_id_)) {
        std::array<char, 64> text{};
        std::snprintf(text.data(), text.size(), "APT : titre %016llx absent", static_cast<unsigned long long>(wanted));
        request.kernel().log(text.data());
        return request.reply(result::nothing_there(result::Module::applet));
    }
    prepared_ = true;
    request.reply(result::success);
}

// Message et sceau, pour le programme suivant.
void JumpCommands::keep_departure(const Request& request) {
    const auto read = [&request](unsigned index, std::uint32_t size, std::size_t maximum) {
        return request.read(request.word(index), std::min(size, static_cast<std::uint32_t>(maximum)));
    };
    departure_ = {program_id_, read(4, request.word(1), ApplicationJump::maximum_message),
                  read(6, request.word(2), ApplicationJump::maximum_seal)};
}

// DoApplicationJump : le programme s'arrête là.
void JumpCommands::jump(Request& request) {
    constexpr auto not_prepared =
        result::make(result::Level::status, result::Summary::invalid_state, result::Module::applet, result::no_data_value);
    if (!prepared_) return request.reply(not_prepared);
    keep_departure(request);
    left_ = true;
    request.reply(result::success);
    request.kernel().finish();
}

// ReceiveDeliverArg : ce que le programme d'avant a laissé.
void JumpCommands::receive_arrival(Request& request) const {
    const auto arrival = arrival_.value_or(ApplicationJump{});
    const auto message = request.reply_buffer(0), seal = request.reply_buffer(1);
    request.clear(message);
    request.clear(seal);
    request.write(message, arrival.message);
    request.write(seal, arrival.seal);
    request.reply(result::success, 4);
    request.set_wide(2, arrival.from);
    request.set(4, arrival_.has_value());
}

} // namespace ravenemu::n3ds
