#pragma once

#include "ravenemu/core.hpp"

#include <ravenemu/gbc/game_pak.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

// Le Transfer Pak : un lecteur de cartouches Game Boy, branché dans une manette.
// Le jeu voit 16 Kio du bus de la Game Boy à la fois, par une fenêtre ; la
// cartouche elle-même est celle du cœur GB/GBC.
namespace ravenemu::n64 {

class TransferPak {
public:
    static constexpr std::size_t block_size = 32;

    // Met une cartouche dans le lecteur, ou l'en retire (nullptr). L'hôte la
    // partage : sa sauvegarde vit plus longtemps que la console.
    void insert(std::shared_ptr<gbc::GamePak> game) noexcept { game_ = std::move(game); }
    // Le lecteur est retiré de la manette : il n'est plus alimenté.
    void unplug() noexcept;

    void read(std::uint32_t address, std::span<std::uint8_t, block_size> data) noexcept;
    void write(std::uint32_t address, std::span<const std::uint8_t, block_size> data) noexcept;

    // La cartouche n'est jamais dans l'état : son contrôleur et sa RAM, si.
    template <class Archive>
    void serialize(Archive& archive) {
        archive(powered_, open_, was_reset_, bank_);
        archive.require(bank_ < 4);
        bool present = game_ != nullptr;
        archive(present);
        if (present != (game_ != nullptr)) throw SaveStateError(present ? "État avec une cartouche Game Boy en plus" : "État sans cartouche Game Boy");
        if (!present) return;
        auto hash = game_->rom_hash();
        archive(hash);
        if (hash != game_->rom_hash()) throw SaveStateError("État avec une autre cartouche Game Boy");
        std::vector<std::uint8_t> contents;
        if constexpr (!Archive::loading) contents = game_->save_state();
        archive.dynamic(contents, maximum_state);
        if constexpr (Archive::loading) game_->load_state(contents);
    }

private:
    static constexpr std::size_t maximum_state = std::size_t{4} * 1024 * 1024;

    [[nodiscard]] std::uint8_t status() noexcept;
    void restart_game() noexcept;

    std::shared_ptr<gbc::GamePak> game_;
    bool powered_ = false;
    bool open_ = false;      // la fenêtre donne sur la cartouche
    bool was_reset_ = false; // depuis la dernière lecture de l'état
    std::uint8_t bank_ = 0;  // les deux bits hauts de l'adresse Game Boy
};

} // namespace ravenemu::n64
