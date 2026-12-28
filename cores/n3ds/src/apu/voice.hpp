#pragma once

#include "apu/sample_queue.hpp"
#include "apu/sound_memory.hpp"
#include "apu/voice_filter.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

// Une des vingt-quatre voix : ses réglages, la lecture de ses tampons à la hauteur
// demandée, ses filtres et ses volumes.
namespace ravenemu::n3ds {

inline constexpr std::size_t samples_per_sound_frame = 160;

// Son des quatre haut-parleurs : avant gauche et droit, arrière gauche et droit.
using SpeakerSample = std::array<float, 4>;
using SpeakerFrame = std::array<SpeakerSample, samples_per_sound_frame>;

// Volume écrit par le programme, borné ; nul s'il n'est pas un nombre.
[[nodiscard]] constexpr float bounded_volume(float value) noexcept {
    constexpr float loudest = 256;
    return value == value ? std::clamp(value, -loudest, loudest) : 0.0F;
}

[[nodiscard]] constexpr bool is_bounded_volume(float value) noexcept { return bounded_volume(value) == value; }

class Voice {
public:
    explicit Voice(PhysicalMemory& memory) noexcept : queue_(memory) {}

    // Prend les réglages que le programme signale changés, et retire ce signal.
    void configure(SoundWords fields, SoundWords coefficients);
    // Ajoute sa part de la trame.
    void render(SpeakerFrame& output);
    void write_status(SoundWords status);
    // Le programme a lu tous les états écrits jusqu'ici.
    void status_read() noexcept { read_moves_ = written_moves_; }

    template <class Archive>
    void serialize(Archive& archive) {
        archive(queue_, filter_, volumes_, rate_, phase_, window_);
        archive.choice(interpolation_, Interpolation::none);
        archive(silent_steps_, playing_, filled_, generation_, written_moves_, read_moves_);
        archive.require(rate_ <= highest_rate && std::ranges::all_of(volumes_, is_bounded_volume));
    }

private:
    static constexpr std::uint64_t normal_rate = std::uint64_t{1} << 32U;
    static constexpr std::uint64_t highest_rate = 64 * normal_rate;
    enum class Interpolation : std::uint8_t { smooth = 0, linear = 1, none = 2 };

    void configure_sound(const SoundWords& fields, std::uint32_t changes);
    void configure_buffers(SoundWords& fields, std::uint32_t changes);
    // Valeurs de départ d'une voix ; elle ne joue plus rien.
    void reset();
    void restart() noexcept;
    // Avance d'un échantillon ; du silence quand il n'y en a plus.
    void step();
    [[nodiscard]] StereoSample interpolated() const noexcept;

    SampleQueue queue_;
    VoiceFilter filter_;
    SpeakerSample volumes_{};
    std::uint64_t rate_{normal_rate};  // échantillons lus par échantillon rendu, 32 bits de fraction
    std::uint32_t phase_{};
    std::array<StereoSample, 4> window_{};  // le son est entre le deuxième et le troisième
    Interpolation interpolation_{Interpolation::smooth};
    std::uint8_t silent_steps_{};  // depuis la fin des tampons
    bool playing_{};
    bool filled_{};  // `window_` contient le début du son
    std::uint16_t generation_{};
    std::uint32_t written_moves_{};  // passages d'un tampon à l'autre : écrits dans l'état,
    std::uint32_t read_moves_{};     // et lus par le programme
};

} // namespace ravenemu::n3ds
