#pragma once

#include "machine/machine.hpp"

#include <libretro.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Le micro des jeux à commande vocale : celui de l'appareil s'il y en a un, et de
// quoi choisir un mot à la manette sinon. Tenir R3, chercher le mot avec la croix,
// relâcher : il est « dit » dès que le jeu écoute.
namespace ravenemu::libretro {

class N64Voice {
public:
    static constexpr std::size_t port = 3; // la quatrième prise, comme le demandent les jeux

    N64Voice() = default;
    ~N64Voice() { close(); }
    N64Voice(const N64Voice&) = delete;
    N64Voice& operator=(const N64Voice&) = delete;

    // Branche l'appareil, ou le débranche, selon le jeu et l'option.
    void plug(ravenemu::n64::Machine& machine);
    // Avant chaque trame : le son du micro et le choix d'un mot.
    void update(ravenemu::n64::Machine& machine);
    // La croix de la première manette cherche un mot : le jeu ne la voit pas.
    [[nodiscard]] bool choosing() const noexcept { return choosing_; }
    [[nodiscard]] static bool wanted(const ravenemu::n64::Rom& rom);

private:
    void open();
    void close() noexcept;
    void listen(ravenemu::n64::VoiceUnit& unit, double field_rate);
    void choose(ravenemu::n64::VoiceUnit& unit);
    void move(const ravenemu::n64::VoiceUnit& unit, int step);

    retro_microphone_interface microphones_{};
    retro_microphone_t* microphone_ = nullptr;
    bool opened_ = false; // ou essayé
    std::vector<std::int16_t> samples_;
    double owed_ = 0; // échantillons dus à l'appareil

    bool choosing_ = false;
    std::size_t word_ = 0;
    unsigned held_direction_ = 0;
    unsigned held_frames_ = 0;
};

} // namespace ravenemu::libretro
