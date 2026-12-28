#pragma once

#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <array>
#include <cstdint>
#include <memory>

// « cam:u », les trois caméras. Le programme les règle et reçoit leurs images à
// la cadence choisie ; elles sont noires, comme sous un cache.
namespace ravenemu::n3ds {

class CameraService final : public Service {
public:
    explicit CameraService(Kernel& kernel) : kernel_(kernel) {}
    void handle(Request& request) override;
    // Une image de l'écran a passé : fait avancer les caméras.
    void picture_done();

    template <class Archive>
    void serialize(Archive& archive) { archive(cameras_, ports_, activated_, kept_in_sleep_); }

private:
    enum class Format : std::uint8_t { yuv422, rgb565 };
    static constexpr std::size_t frame_rate_count = 13;

    // Extérieure droite, intérieure, extérieure gauche.
    struct Camera {
        template <class Archive>
        void serialize(Archive& archive) {
            for (auto& format : formats) archive.choice(format, Format::rgb565);
            archive(settings, frame_rate, automatic_exposure, automatic_white_balance);
            archive.require(settings < formats.size() && frame_rate < frame_rate_count);
        }

        std::array<Format, 2> formats{};  // un par jeu de réglages
        std::uint8_t settings{};          // jeu de réglages en service
        std::uint8_t frame_rate{};
        bool automatic_exposure{true};
        bool automatic_white_balance{true};
    };
    // Les deux premières caméras partagent la première entrée.
    struct Port {
        template <class Archive>
        void serialize(Archive& archive) {
            archive.object(picture_begins);
            archive.object(overrun);
            archive.object(received);
            archive(trimming, transfer_size, waited, trims, capturing, receiving, finished);
        }

        std::shared_ptr<Event> picture_begins = std::make_shared<Event>(Reset::one_shot);
        std::shared_ptr<Event> overrun = std::make_shared<Event>(Reset::one_shot);
        std::shared_ptr<Event> received = std::make_shared<Event>(Reset::one_shot);
        std::array<std::uint32_t, 4> trimming{};
        std::uint32_t transfer_size{};
        unsigned waited{};  // images de l'écran depuis la dernière de la caméra
        bool trims{};
        bool capturing{};
        bool receiving{};
        bool finished{};
    };

    // Applique `action` aux caméras ou aux entrées que désigne le premier mot.
    template <class Action>
    void for_cameras(const Request& request, Action action);
    template <class Action>
    void for_ports(const Request& request, Action action);
    [[nodiscard]] const Camera* camera_on(unsigned port) const noexcept;
    void handle_port(Request& request);
    void handle_camera(Request& request);
    void receive(Request& request);
    void answer_port(Request& request, unsigned count, std::array<std::uint32_t, 4> (*values)(const Port&));

    Kernel& kernel_;
    std::array<Camera, 3> cameras_{};
    std::array<Port, 2> ports_{};
    std::uint32_t activated_{};
    std::uint32_t kept_in_sleep_{};
};

} // namespace ravenemu::n3ds
