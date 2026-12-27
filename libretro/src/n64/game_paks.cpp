#include "n64/game_paks.hpp"

#include "ravenemu/core.hpp"

#include <algorithm>
#include <ctime>
#include <string>

namespace ravenemu::libretro {

void N64GamePaks::load(std::span<const retro_game_info> games) {
    for (std::size_t port = 0; port < std::min(games.size(), count); ++port) {
        const auto& info = games[port];
        if (!info.data || info.size == 0) continue;
        const auto* bytes = static_cast<const std::uint8_t*>(info.data);
        auto& slot = slots_[port];
        try {
            slot.game = std::make_shared<gbc::GamePak>(std::vector<std::uint8_t>(bytes, bytes + info.size),
                                                       [] { return static_cast<std::int64_t>(std::time(nullptr)); });
        } catch (const RomLoadError& error) {
            throw RomLoadError("cartouche Game Boy " + std::to_string(port + 1) + " : " + error.what());
        }
        if (auto battery = slot.game->battery()) slot.save_ram = std::move(*battery);
    }
}

std::vector<std::uint8_t>* N64GamePaks::save_ram(unsigned id) noexcept {
    if (id < first_save_ram || id - first_save_ram >= count) return nullptr;
    return &slots_[id - first_save_ram].save_ram;
}

void N64GamePaks::import_saves_once() {
    if (imported_) return;
    imported_ = true;
    for (auto& slot : slots_)
        if (!slot.save_ram.empty()) slot.game->set_battery(slot.save_ram);
}

void N64GamePaks::update_saves() {
    for (auto& slot : slots_) {
        if (slot.save_ram.empty() || !slot.game->take_battery_change()) continue;
        const auto battery = slot.game->battery();
        if (battery && battery->size() == slot.save_ram.size()) std::ranges::copy(*battery, slot.save_ram.begin());
    }
}

N64GamePaks::Snapshot N64GamePaks::snapshot() const {
    Snapshot states;
    for (std::size_t port = 0; port < count; ++port)
        if (slots_[port].game) states[port] = slots_[port].game->save_state();
    return states;
}

void N64GamePaks::restore(const Snapshot& before) {
    for (std::size_t port = 0; port < count; ++port)
        if (slots_[port].game) slots_[port].game->load_state(before[port]);
}

} // namespace ravenemu::libretro
