#pragma once

#include "services/service.hpp"

#include <cstdint>

// « nfc:u » et « nfc:m », le lecteur de figurines. Il cherche quand le
// programme le demande, et n'en trouve jamais.
namespace ravenemu::n3ds {

class NfcService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) { archive(state_); }

private:
    enum class State : std::uint32_t { stopped = 1, searching = 2 };

    State state_{State::stopped};
};

} // namespace ravenemu::n3ds
