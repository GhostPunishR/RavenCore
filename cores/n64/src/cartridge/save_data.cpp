#include "cartridge/save_data.hpp"

#include "serial/controller_pak.hpp"

#include <algorithm>

namespace ravenemu::n64 {

SaveData::SaveData() noexcept {
    bytes_.fill(0xFF);
    std::ranges::fill(clock(), std::uint8_t{0});
    clock()[0] = 0x03; // en marche, l'heure et la mémoire protégées
    for (std::size_t port = 0; port < pak_count; ++port) format_controller_pak(pak(port), static_cast<std::uint8_t>(port + 1U));
}

} // namespace ravenemu::n64
