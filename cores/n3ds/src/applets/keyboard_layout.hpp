#pragma once

#include "applets/canvas.hpp"

#include <cstdint>
#include <vector>

// Touches du clavier à l'écran : leur place et ce qu'elles font.
namespace ravenemu::n3ds {

enum class KeyboardPage : std::uint8_t { letters, accents, symbols, digits };

struct Key {
    enum class Action : std::uint8_t { type, erase, shift, change_page };

    Rectangle place;
    Action action{Action::type};
    char16_t code{};            // caractère saisi
    KeyboardPage page{};        // page où mène la touche
};

struct KeyboardOptions {
    bool azerty{};
    bool letters_only{};        // ni accents, ni symboles
    bool several_lines{};       // une touche passe à la ligne
    char16_t left_of_zero{};    // touches choisies par le jeu, du pavé de chiffres
    char16_t right_of_zero{};
};

[[nodiscard]] std::vector<Key> keyboard_keys(KeyboardPage page, bool shifted, const KeyboardOptions& options);

} // namespace ravenemu::n3ds
