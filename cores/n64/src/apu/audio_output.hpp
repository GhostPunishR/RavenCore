#pragma once

#include "machine/scheduler.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Ce que la console envoie au téléviseur, ramené à 48 000 échantillons par
// seconde. Chaque jeu choisit sa cadence et peut en changer ; l'hôte, lui, reçoit
// un son continu à cadence fixe, silences compris.
//
// Un échantillon de sortie a sa date. Il se calcule entre les quatre voisins
// d'origine par une courbe cubique, avec deux échantillons de retard : un tampon
// finit ainsi sans rien savoir du suivant.
namespace ravenemu::n64 {

class AudioOutput {
public:
    static constexpr std::uint32_t rate = 48'000;
    using Frame = std::array<std::int16_t, 2>; // gauche, droite

    explicit AudioOutput(std::uint32_t video_clock) noexcept : video_clock_(video_clock) {}

    // Joue `frames` entre deux dates, un échantillon tous les `period` battements
    // de l'horloge vidéo. Ce qui précède est déjà joué.
    void start(Cycles date, Cycles end, std::uint32_t period, std::vector<Frame> frames);
    // Produit le son jusqu'à cette date.
    void advance(Cycles date);
    // Le son produit depuis le dernier appel.
    [[nodiscard]] std::vector<std::int16_t> take();

    template <class Archive>
    void serialize(Archive& archive) {
        archive(start_, end_, period_, produced_, history_);
        archive.require(period_ != 0 && period_ <= maximum_period && start_ <= end_ && end_ - start_ <= maximum_duration && end_ <= Scheduler::latest);
        archive.dynamic(frames_, maximum_frames);
        if constexpr (Archive::loading) samples_.clear();
    }

    static constexpr std::size_t maximum_frames = std::size_t{1} << 16U; // un tampon du AI
    static constexpr std::uint32_t maximum_period = 0x4000;

private:
    // Le plus long tampon, à la cadence la plus lente : une vingtaine de secondes.
    static constexpr Cycles maximum_duration = cpu_frequency * 30;
    // Un hôte qui ne relève pas le son n'en garde que deux secondes.
    static constexpr std::uint64_t maximum_waiting = std::uint64_t{2} * rate;

    // Numéro du premier échantillon de sortie à cette date ou après.
    [[nodiscard]] static std::uint64_t index_at(Cycles date) noexcept;
    void produce(std::uint64_t last);
    [[nodiscard]] const Frame& neighbour(std::size_t index, std::size_t back) const noexcept;

    std::uint32_t video_clock_;
    Cycles start_ = 0;
    Cycles end_ = 0;
    std::uint32_t period_ = 1;
    std::vector<Frame> frames_;
    std::array<Frame, 3> history_{}; // les trois derniers du tampon d'avant
    std::uint64_t produced_ = 0;     // échantillons de sortie depuis l'allumage
    std::vector<std::int16_t> samples_;
};

} // namespace ravenemu::n64
