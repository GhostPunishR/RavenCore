#include <ravenemu/gbc/game_pak.hpp>

#include "cartridge/cartridge_factory.hpp"
#include "ravenemu/sha256.hpp"

#include <utility>

namespace ravenemu::gbc {

struct GamePak::Contents {
    cgb::RomImage rom;
    Clock clock;
    std::unique_ptr<cgb::Cartridge> cartridge;

    [[nodiscard]] std::unique_ptr<cgb::Cartridge> fresh() const { return cgb::Cartridge::create(rom, clock); }
};

GamePak::GamePak(std::vector<std::uint8_t> rom, Clock clock) : contents_(std::make_unique<Contents>()), hash_(ravenemu::detail::sha256(rom)) {
    contents_->rom = std::make_shared<const std::vector<std::uint8_t>>(std::move(rom));
    contents_->clock = clock ? std::move(clock) : Clock{[] { return std::int64_t{0}; }};
    contents_->cartridge = contents_->fresh();
}
GamePak::~GamePak() = default;

std::uint8_t GamePak::read(std::uint16_t address) const {
    const auto& cartridge = *contents_->cartridge;
    if (address < 0x8000) return static_cast<std::uint8_t>(cartridge.read_rom(address));
    if (address >= 0xA000 && address < 0xC000) return static_cast<std::uint8_t>(cartridge.read_ram(address));
    return 0xFF;
}
void GamePak::write(std::uint16_t address, std::uint8_t value) {
    if (address < 0x8000) contents_->cartridge->write_control(address, value);
    else if (address >= 0xA000 && address < 0xC000) contents_->cartridge->write_ram(address, value);
}

void GamePak::reset() {
    auto& current = contents_->cartridge;
    auto next = contents_->fresh();
    if (const auto saved = current->export_battery()) next->import_battery(*saved);
    next->continue_after(current->generation(), current->dirty());
    current = std::move(next);
}

std::optional<std::vector<std::uint8_t>> GamePak::battery() {
    if (!contents_->cartridge->has_persistent_data()) return std::nullopt;
    return contents_->cartridge->export_battery();
}
void GamePak::set_battery(std::span<const std::uint8_t> data) { contents_->cartridge->import_battery(data); }
bool GamePak::take_battery_change() noexcept {
    auto& cartridge = *contents_->cartridge;
    const bool changed = cartridge.dirty() && cartridge.has_persistent_data();
    cartridge.acknowledge_saved(cartridge.generation());
    return changed;
}

std::vector<std::uint8_t> GamePak::save_state() const {
    ravenemu::detail::BinaryWriter out;
    contents_->cartridge->save_state(out);
    return std::move(out).take();
}
void GamePak::load_state(std::span<const std::uint8_t> state) {
    auto next = contents_->fresh();
    ravenemu::detail::BinaryReader in{state};
    next->load_state(in);
    if (!in.exhausted()) throw SaveStateError("État de cartouche Game Boy corrompu");
    next->mark_restored_after(contents_->cartridge->generation());
    contents_->cartridge = std::move(next);
}

} // namespace ravenemu::gbc
