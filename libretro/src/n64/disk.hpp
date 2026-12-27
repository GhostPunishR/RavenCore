#pragma once

#include <libretro.h>

#include "cartridge/rom.hpp"
#include "cartridge/save_data.hpp"
#include "disk/disk.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// Le disque 64DD de RavenN64, seul ou avec une cartouche, la mémoire du lecteur
// que le joueur peut fournir, et ce que le jeu écrit sur le disque.
//
// Avec une cartouche, la partie écrite est un fichier « .ram » à part, au format
// des autres émulateurs. Un disque seul n'a qu'un fichier, SAVE_RAM : les
// sauvegardes de la console, comme pour une cartouche, puis cette partie.
namespace ravenemu::libretro {

class N64Disk {
public:
    // Le type de mémoire Libretro de la partie écrite, avec une cartouche.
    static constexpr unsigned save_ram = 0x105;
    static constexpr const char* extensions = "ndd";

    [[nodiscard]] static bool is_image(std::span<const std::uint8_t> file) noexcept;
    // Lève ravenemu::RomLoadError. `console`, pour un disque seul : les
    // sauvegardes à mettre dans le même fichier.
    void load(std::span<const std::uint8_t> image, std::shared_ptr<n64::SaveData> console);

    // Nuls sans disque.
    [[nodiscard]] const std::shared_ptr<n64::Disk>& disk() const noexcept { return disk_; }
    [[nodiscard]] const std::shared_ptr<const n64::Rom>& firmware() const noexcept { return firmware_; }

    // La mémoire de ce type, vide si elle n'est pas ici.
    [[nodiscard]] std::span<std::uint8_t> memory(unsigned id) noexcept;
    // Le frontend écrit ses fichiers en mémoire après le chargement : à appeler
    // avant la première trame et avant tout état.
    void import_saves_once();
    // Recopie dans SAVE_RAM ce que le jeu vient d'écrire.
    void update_saves();

private:
    std::shared_ptr<n64::Disk> disk_;
    std::shared_ptr<const n64::Rom> firmware_;
    std::shared_ptr<n64::SaveData> console_; // nul avec une cartouche
    std::vector<std::uint8_t> save_ram_;     // vide avec une cartouche
    bool imported_ = false;
};

} // namespace ravenemu::libretro
