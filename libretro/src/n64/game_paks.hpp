#pragma once

#include <libretro.h>
#include <ravenemu/gbc/game_pak.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// Les cartouches Game Boy des Transfer Paks de RavenN64, une par manette, et
// leurs sauvegardes : les fichiers de RavenGBC, au même format.
namespace ravenemu::libretro {

class N64GamePaks {
public:
    static constexpr std::size_t count = 4;
    // Le type de mémoire Libretro de la première sauvegarde ; les autres suivent.
    static constexpr unsigned first_save_ram = 0x101;

    // Lève ravenemu::RomLoadError, avec le numéro de la cartouche refusée.
    void load(std::span<const retro_game_info> games);

    // La cartouche de cette manette, ou nullptr.
    [[nodiscard]] std::shared_ptr<gbc::GamePak> game(std::size_t port) const { return slots_.at(port).game; }
    // La sauvegarde de ce type de mémoire, ou nullptr.
    [[nodiscard]] std::vector<std::uint8_t>* save_ram(unsigned id) noexcept;
    // Le frontend écrit les fichiers dans SAVE_RAM après le chargement : à
    // appeler avant la première trame et avant tout état.
    void import_saves_once();
    // Recopie dans SAVE_RAM ce que le jeu vient d'y écrire.
    void update_saves();

    // De quoi remettre les cartouches comme avant un état refusé.
    using Snapshot = std::array<std::vector<std::uint8_t>, count>;
    [[nodiscard]] Snapshot snapshot() const;
    void restore(const Snapshot& before);

private:
    struct Slot {
        std::shared_ptr<gbc::GamePak> game;
        std::vector<std::uint8_t> save_ram;
    };

    std::array<Slot, count> slots_;
    bool imported_ = false;
};

} // namespace ravenemu::libretro
