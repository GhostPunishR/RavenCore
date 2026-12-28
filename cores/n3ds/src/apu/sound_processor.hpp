#pragma once

#include "apu/sound_memory.hpp"
#include "apu/voice.hpp"
#include "memory/physical_memory.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Le processeur sonore. Sur une console, il exécute un microprogramme de Nintendo ;
// ici, l'hôte rend le même service, d'après ce que libctru dit de leur mémoire
// partagée. Aucun microprogramme n'est lu.
namespace ravenemu::n3ds {

class SoundProcessor {
public:
    static constexpr std::uint32_t cycles_per_sample = 8192;  // du processeur principal : 32 728,5 Hz
    static constexpr std::uint32_t cycles_per_frame = cycles_per_sample * samples_per_sound_frame;
    using Frame = std::array<StereoSample, samples_per_sound_frame>;

    explicit SoundProcessor(PhysicalMemory& memory);

    // Oublie tout et prépare la mémoire partagée.
    void start();
    void stop() noexcept { running_ = false; }
    [[nodiscard]] bool running() const noexcept { return running_; }

    // Adresse de chaque zone, en mots de 16 bits dans la mémoire de données ; la
    // seconde de chaque paire est `second_half` plus loin.
    [[nodiscard]] static std::vector<std::uint16_t> zones();
    static constexpr std::uint32_t second_half = 0x1'0000;
    static constexpr std::uint32_t data_memory_begin = dsp_memory_begin + 0x4'0000;
    static constexpr std::uint32_t data_memory_words = 0x2'0000;

    // Rend une trame : des silences tant que le programme n'a rien démarré.
    [[nodiscard]] Frame render();

    template <class Archive>
    void serialize(Archive& archive) {
        for (auto& voice : voices_) archive(voice);
        archive(volume_, mono_, running_, taken_);
        archive.require(is_bounded_volume(volume_));
    }

private:
    [[nodiscard]] SoundWords zone(SoundZone which, std::size_t half);
    // Moitié que le programme a remplie en dernier ; absente s'il n'a rien rempli.
    [[nodiscard]] std::optional<std::size_t> newest();
    void take_settings(std::size_t half);
    [[nodiscard]] StereoSample mix(const SpeakerSample& speakers) const noexcept;

    PhysicalMemory& memory_;
    std::vector<Voice> voices_;
    float volume_{1};
    bool mono_{};
    bool running_{};
    std::uint16_t taken_{};  // dernière trame prise
};

} // namespace ravenemu::n3ds
