#pragma once

#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>
#include <span>

// « mic:u », le microphone. Le programme lui donne sa mémoire et y lit les
// échantillons à mesure qu'ils arrivent ; il n'entend ici que le silence.
namespace ravenemu::n3ds {

class MicrophoneService final : public Service {
public:
    explicit MicrophoneService(Kernel& kernel) : kernel_(kernel) {}
    void handle(Request& request) override;
    // Le temps d'une trame sonore a passé : enregistre ce qu'elle a duré.
    void record();

private:
    enum class Encoding : std::uint8_t { unsigned_8, unsigned_16, signed_8, signed_16 };

    [[nodiscard]] bool start(const Request& request);
    [[nodiscard]] static constexpr std::uint32_t sample_size(Encoding encoding) noexcept {
        return encoding == Encoding::unsigned_8 || encoding == Encoding::signed_8 ? 1 : 2;
    }
    void write(std::uint32_t offset, std::span<const std::uint8_t> bytes);

    Kernel& kernel_;
    std::shared_ptr<MemoryBlock> memory_;
    std::shared_ptr<Event> full_ = std::make_shared<Event>(Reset::one_shot);
    std::uint32_t size_{};  // de la mémoire, dont les quatre derniers octets donnent la position
    std::uint32_t begin_{}, end_{}, position_{};
    std::uint32_t remainder_{};  // échantillons de base en attente, sous la fréquence choisie
    std::uint32_t divider_{1};
    Encoding encoding_{};
    bool recording_{};
    bool loops_{};
    std::uint32_t gain_{};
    bool powered_{};
    bool clamped_{};
};

} // namespace ravenemu::n3ds
