#include "cartridge/save_data.hpp"

#include "serial/controller_pak.hpp"

namespace ravenemu::n64 {

SaveData::SaveData() noexcept {
    bytes_.fill(0xFF);
    for (std::size_t port = 0; port < pak_count; ++port) format_controller_pak(pak(port), static_cast<std::uint8_t>(port + 1U));
}

} // namespace ravenemu::n64
