#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Ce qu'un programme laisse à celui qu'il lance à sa place. Un jeu se relance ainsi
// lui-même, pour revenir à son début.
namespace ravenemu::n3ds {

struct ApplicationJump {
    static constexpr std::size_t maximum_message = 0x300, maximum_seal = 0x20;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(from);
        archive.dynamic(message, maximum_message);
        archive.dynamic(seal, maximum_seal);
    }

    std::uint64_t from{};  // identifiant du programme qui part
    std::vector<std::uint8_t> message;
    std::vector<std::uint8_t> seal;
};

} // namespace ravenemu::n3ds
