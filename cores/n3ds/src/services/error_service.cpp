#include "services/error_service.hpp"

#include "services/request.hpp"

#include <array>
#include <cstdio>

namespace ravenemu::n3ds {

void ErrorService::handle(Request& request) {
    if (request.command() != 1) return request.unsupported("err:f");
    std::array<char, 64> text{};
    std::snprintf(text.data(), text.size(), "erreur fatale 0x%08x", static_cast<unsigned>(request.word(2)));
    throw ProgramStopped(text.data());
}

} // namespace ravenemu::n3ds
