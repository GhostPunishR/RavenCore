#pragma once

#include "apu/adpcm_decoder.hpp"
#include "memory/physical_memory.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>

// Les tampons de son qu'une voix joue l'un après l'autre.
namespace ravenemu::n3ds {

struct StereoSample {
    template <class Archive>
    void serialize(Archive& archive) { archive(left, right); }
    std::int16_t left{};
    std::int16_t right{};
};

struct SampleBuffer {
    template <class Archive>
    void serialize(Archive& archive) {
        archive(address, count);
        archive.optional(history);
        archive(looping, id);
    }
    std::uint32_t address{};  // physique
    std::uint32_t count{};    // échantillons, la gauche et la droite comptant pour un
    std::optional<AdpcmHistory> history;  // au début du tampon ; sinon, la suite du précédent
    bool looping{};
    std::uint16_t id{};       // croissant, jamais nul
};

class SampleQueue {
public:
    explicit SampleQueue(PhysicalMemory& memory) noexcept : memory_(&memory) {}

    // Valeur telle que le programme l'écrit : nombre de canaux, puis codage.
    void set_format(std::uint16_t format);
    void set_coefficients(const std::array<std::int16_t, 16>& values) noexcept { decoder_.set_coefficients(values); }

    void clear() noexcept;
    // Joue ce tampon tout de suite ; ceux qui le précédaient sont oubliés.
    void start(const SampleBuffer& buffer);
    void add(const SampleBuffer& buffer);
    // Échantillon suivant ; absent quand tout est joué.
    [[nodiscard]] std::optional<StereoSample> next();

    [[nodiscard]] bool empty() const noexcept { return current_id_ == 0; }
    [[nodiscard]] std::uint16_t current_id() const noexcept { return current_id_; }
    [[nodiscard]] std::uint16_t last_id() const noexcept { return last_id_; }
    [[nodiscard]] std::uint32_t position() const noexcept { return position_; }
    // Augmente à chaque passage d'un tampon au suivant, ou à la fin du dernier.
    [[nodiscard]] std::uint32_t moves() const noexcept { return moves_; }

    template <class Archive>
    void serialize(Archive& archive) {
        archive(decoder_);
        archive.choice(encoding_, Encoding::adpcm);
        archive(stereo_);
        archive.dynamic(waiting_, largest_queue);
        archive(current_, position_, moves_, current_id_, last_id_);
        if constexpr (Archive::loading) input_ = empty() ? std::span<const std::uint8_t>{} : bytes(current_);
        archive.require(empty() || (!input_.empty() && position_ < current_.count));
    }

private:
    enum class Encoding : std::uint8_t { pcm8 = 0, pcm16 = 1, adpcm = 2 };
    static constexpr std::size_t largest_queue = 64;

    // Passe au premier tampon en attente qui se lit.
    void advance();
    // Octets d'un tampon ; vide s'il sort de la mémoire.
    [[nodiscard]] std::span<const std::uint8_t> bytes(const SampleBuffer& buffer) const;
    [[nodiscard]] StereoSample decode(std::uint32_t index);

    PhysicalMemory* memory_;
    AdpcmDecoder decoder_;
    Encoding encoding_{Encoding::pcm16};
    bool stereo_{};
    std::deque<SampleBuffer> waiting_;
    SampleBuffer current_;
    std::span<const std::uint8_t> input_;
    std::uint32_t position_{};
    std::uint32_t moves_{};
    std::uint16_t current_id_{};
    std::uint16_t last_id_{};
};

} // namespace ravenemu::n3ds
