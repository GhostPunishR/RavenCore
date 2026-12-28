#pragma once

#include "input/controls.hpp"

#include <cstdint>

// Commandes vues par les petits programmes du système : ce qui vient d'être pressé, et
// non ce qui est tenu.
namespace ravenemu::n3ds {

struct AppletInput {
    std::uint32_t pressed{};
    bool touched{};  // le stylet vient de se poser
    int x{}, y{};
};

class AppletInputReader {
public:
    // Une touche tenue se répète, d'abord après une demi-seconde.
    AppletInput read(const Controls& controls) noexcept {
        const auto same = controls.buttons == held_ && controls.touched == touching_;
        steady_ = same ? steady_ + 1 : 0;
        const auto repeats = steady_ >= first_repeat && (steady_ - first_repeat) % repeat == 0;
        AppletInput input{controls.buttons & ~held_, controls.touched && !touching_, controls.touch_x, controls.touch_y};
        if (repeats && armed_) {
            input.pressed |= controls.buttons & repeated;
            input.touched = controls.touched;
        }
        armed_ = armed_ || !same;  // ce qui était tenu à l'ouverture ne se répète pas
        held_ = controls.buttons;
        touching_ = controls.touched;
        return input;
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(held_, touching_, armed_, steady_); }

private:
    static constexpr unsigned first_repeat = 30, repeat = 5;  // en images
    static constexpr std::uint32_t repeated = button::left | button::right | button::up | button::down | button::b | button::l | button::r;

    // Ce que le joueur tenait en lançant le programme n'y compte pas.
    std::uint32_t held_{~0U};
    bool touching_{true};
    bool armed_{};
    unsigned steady_{};
};

} // namespace ravenemu::n3ds
