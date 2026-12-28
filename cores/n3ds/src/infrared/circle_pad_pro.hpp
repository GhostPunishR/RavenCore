#pragma once

#include "input/controls.hpp"
#include "kernel/clock.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Le Circle Pad Pro (CTR-009), qui ajoute à la console un second stick, ZL, ZR et un
// second R. Il répond aux demandes que la console lui envoie par infrarouge, d'après
// 3dbrew (« Circle Pad Pro »).
namespace ravenemu::n3ds {

class CirclePadPro {
public:
    using Message = std::vector<std::uint8_t>;
    static constexpr std::uint32_t machine_id = 1;

    void hold(const Controls& controls) noexcept { controls_ = controls; }
    void receive(std::span<const std::uint8_t> request, Ticks now);
    // Message dont l'heure est venue ; absent s'il n'y en a pas, ou plus. Une seule fois
    // les commandes par instant, même demandées plus souvent.
    [[nodiscard]] std::optional<Message> next_message(Ticks now);
    // La console a coupé la liaison.
    void fall_silent() noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(controls_, report_period_, next_report_, answer_time_);
        archive.dynamic(answer_, largest_answer);
    }

private:
    static constexpr std::size_t largest_answer = 0x1'0004;

    [[nodiscard]] Message report() const;

    Controls controls_;
    Ticks report_period_{};  // 0 : les commandes n'ont pas été demandées
    Ticks next_report_{};
    Message answer_;         // à une autre demande ; vide s'il n'y en a pas
    Ticks answer_time_{};
};

} // namespace ravenemu::n3ds
