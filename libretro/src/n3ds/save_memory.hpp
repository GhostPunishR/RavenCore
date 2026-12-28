#pragma once

#include "storage/storage.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ravenemu::libretro {

// SAVE_RAM, la copie de la sauvegarde que le frontend garde. Libretro lui veut une
// taille fixe : la longueur (32 bits, petit-boutiste), Storage::save_bytes(), puis
// des zéros. Une longueur nulle : le jeu n'a encore rien gardé.
class SaveMemory {
public:
    static constexpr std::size_t capacity = std::size_t{8} << 20U;

    [[nodiscard]] std::span<std::uint8_t> bytes() noexcept { return bytes_; }
    // Donne à la console ce que le frontend a rempli ; faux si c'est illisible.
    [[nodiscard]] bool restore(ravenemu::n3ds::Storage& storage);
    // Recopie la sauvegarde si elle a changé ; faux si elle ne tient pas : la
    // copie d'avant reste.
    [[nodiscard]] bool update(const ravenemu::n3ds::Storage& storage);
    // La sauvegarde a changé tout entière : la prochaine copie se fera.
    void forget() noexcept { revision_.reset(); }

private:
    std::vector<std::uint8_t> bytes_ = std::vector<std::uint8_t>(capacity);
    std::optional<std::uint64_t> revision_{0};  // recopiée en dernier
};

} // namespace ravenemu::libretro
