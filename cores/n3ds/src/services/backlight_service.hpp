#pragma once

#include "services/service.hpp"

#include <cstdint>

// « gsp::Lcd », l'éclairage des écrans. Le réglage est retenu, sans effet sur
// l'image rendue.
namespace ravenemu::n3ds {

class BacklightService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) { archive(brightness_); }

private:
    static constexpr std::uint32_t brightest = 5;

    std::uint32_t brightness_{brightest};
};

} // namespace ravenemu::n3ds
