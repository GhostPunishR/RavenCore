#pragma once

#include "kernel/kernel.hpp"
#include "ppu/yuv_converter.hpp"
#include "services/service.hpp"

#include <array>
#include <cstdint>
#include <memory>

// « y2r:u », le convertisseur d'images des vidéos. Le programme règle la conversion et
// ses transferts, la lance, puis attend un événement.
namespace ravenemu::n3ds {

class VideoConversionService final : public Service {
public:
    explicit VideoConversionService(Kernel& kernel) : kernel_(kernel) {}
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(finished_);
        archive(conversion_, transfers_, dithering_, dithers_in_space_, dithers_in_time_, signals_, alpha_);
    }

private:
    [[nodiscard]] Result set_input(std::uint32_t format);
    [[nodiscard]] Result set_output(std::uint32_t format);
    [[nodiscard]] Result set_rotation(std::uint32_t rotation);
    [[nodiscard]] Result set_alignment(std::uint32_t alignment);
    [[nodiscard]] Result set_width(std::uint32_t width);
    [[nodiscard]] Result set_lines(std::uint32_t lines);
    [[nodiscard]] Result set_standard(std::uint32_t number);
    [[nodiscard]] Result set_everything(const Request& request);
    void start();

    Kernel& kernel_;
    std::shared_ptr<Event> finished_ = std::make_shared<Event>(Reset::one_shot);
    YuvConversion conversion_{};
    YuvTransfers transfers_{};
    std::array<std::uint32_t, 8> dithering_{};
    bool dithers_in_space_{};
    bool dithers_in_time_{};
    bool signals_{true};
    std::uint16_t alpha_{};
};

} // namespace ravenemu::n3ds
