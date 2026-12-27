#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ravenemu::gbc {

/**
 * Une cartouche Game Boy ou Game Boy Color seule, sans sa console : ce que lit
 * un Transfer Pak de Nintendo 64. Mêmes contrôleurs de mémoire et même
 * sauvegarde que dans une partie.
 */
class GamePak {
public:
    /** Secondes depuis le 1er janvier 1970, pour les cartouches à horloge. */
    using Clock = std::function<std::int64_t()>;

    /** Lève RomLoadError si `rom` n'est pas une cartouche prise en charge. */
    explicit GamePak(std::vector<std::uint8_t> rom, Clock clock = {});
    ~GamePak();
    GamePak(const GamePak&) = delete;
    GamePak& operator=(const GamePak&) = delete;

    /** Adresses du bus de la Game Boy : ROM jusqu'à 0x7FFF, RAM de 0xA000 à 0xBFFF ; 0xFF ailleurs. */
    [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
    void write(std::uint16_t address, std::uint8_t value);
    /** Comme éteindre puis rallumer la console : banques de départ, RAM à pile gardée. */
    void reset();

    /** La sauvegarde, au format des cœurs GB/GBC ; rien si la cartouche n'a pas de pile. */
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> battery();
    void set_battery(std::span<const std::uint8_t> data);
    /** Vrai une fois après chaque suite d'écritures dans la sauvegarde. */
    [[nodiscard]] bool take_battery_change() noexcept;

    /** SHA-256 de la ROM. */
    [[nodiscard]] const std::array<std::uint8_t, 32>& rom_hash() const noexcept { return hash_; }
    /** Contrôleur et RAM ; la ROM n'y est pas. */
    [[nodiscard]] std::vector<std::uint8_t> save_state() const;
    /** Lève SaveStateError ; la cartouche garde alors son état d'avant. */
    void load_state(std::span<const std::uint8_t> state);

private:
    struct Contents;
    std::unique_ptr<Contents> contents_;
    std::array<std::uint8_t, 32> hash_;
};

} // namespace ravenemu::gbc
