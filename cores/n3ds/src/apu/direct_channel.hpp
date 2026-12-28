#pragma once

#include "memory/physical_memory.hpp"
#include "ravenemu/ima_adpcm.hpp"

#include <cstdint>

// Un des trente-deux canaux que le matériel joue seul, sans le processeur sonore, comme
// ceux du DS (GBATEK, « CSND Channel Registers ») : échantillons de 8 ou 16 bits,
// IMA-ADPCM, créneaux et bruit.
namespace ravenemu::n3ds {

// Les canaux battent au quart de l'horloge du processeur : tant de battements pendant
// un échantillon rendu.
inline constexpr std::uint32_t direct_ticks_per_sample = 2048;
inline constexpr std::uint32_t direct_loudest = 0x8000;
// Un battement plus court bloque la console.
inline constexpr std::uint32_t direct_shortest_period = 0x42;

class DirectChannel {
public:
    enum class Repeat : std::uint8_t { manual, loop, once, loop_too };
    enum class Encoding : std::uint8_t { pcm8, pcm16, adpcm, generated };
    struct Volume {
        std::uint16_t left{}, right{};
    };
    struct Block {
        template <class Archive>
        void serialize(Archive& archive) { archive(address, size); }
        std::uint32_t address{};  // physique
        std::uint32_t size{};     // en octets
    };

    // Les réglages peuvent changer pendant le son.
    Volume volume;
    Volume capture_volume;
    Repeat repeat{};
    Encoding encoding{};
    std::uint8_t duty{};  // des créneaux, 0 à 7
    bool interpolates{};
    bool holds{};         // garde le dernier échantillon d'un son fini
    bool reloads_state{}; // reprend `loop_state` à chaque boucle
    Block first;          // joué une fois,
    Block loop;           // puis celui-ci, à répéter
    ravenemu::ima::State first_state, loop_state;

    void set_period(std::uint32_t period) noexcept;
    void start(unsigned number) noexcept;
    void stop() noexcept;
    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] const ravenemu::ima::State& state() const noexcept { return state_; }

    // Avance d'un échantillon rendu.
    [[nodiscard]] std::int32_t next(PhysicalMemory& memory) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(volume.left, volume.right, capture_volume.left, capture_volume.right);
        archive.choice(repeat, Repeat::loop_too);
        archive.choice(encoding, Encoding::generated);
        archive(duty, interpolates, holds, reloads_state, first, loop, first_state, loop_state);
        archive(current_, position_, state_, previous_, sample_, period_, ticks_, noise_);
        archive.choice(generator_, Generator::noise);
        archive(active_);
        archive.require(duty < 8 && period_ >= direct_shortest_period);
    }

private:
    enum class Generator : std::uint8_t { none, square, noise };

    void step(PhysicalMemory& memory) noexcept;
    [[nodiscard]] std::int32_t read(PhysicalMemory& memory) noexcept;
    [[nodiscard]] std::int32_t generate() noexcept;
    void enter(const Block& block) noexcept;

    Block current_;
    std::uint32_t position_{};  // en échantillons dans le bloc
    ravenemu::ima::State state_;
    std::int32_t previous_{}, sample_{};
    std::uint32_t period_{direct_shortest_period};
    std::uint32_t ticks_{};
    std::uint16_t noise_{};
    Generator generator_{};
    bool active_{};
};

} // namespace ravenemu::n3ds
