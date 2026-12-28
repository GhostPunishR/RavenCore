#pragma once

#include "cartridge/program.hpp"
#include "machine/application_jump.hpp"

#include <cstdint>
#include <optional>
#include <utility>

// Commandes de « APT:U » par lesquelles un programme en lance un autre à sa place et lui
// laisse un message. Aucun autre titre n'est installé : il ne peut que se relancer.
namespace ravenemu::n3ds {

class Request;

class JumpCommands {
public:
    JumpCommands(const Program& program, std::optional<ApplicationJump> arrival)
        : program_id_(program.id), on_card_(!program.homebrew), arrival_(std::move(arrival)) {}
    // Faux si la commande n'est pas de celles-ci.
    [[nodiscard]] bool handle(Request& request);

    [[nodiscard]] std::uint64_t program_id() const noexcept { return program_id_; }
    [[nodiscard]] std::uint32_t media() const noexcept { return on_card_ ? 2 : 1; }  // cartouche ou carte SD
    // Le programme s'est relancé, et laisse ceci ; absent sinon.
    [[nodiscard]] std::optional<ApplicationJump> departure() const { return left_ ? std::optional{departure_} : std::nullopt; }

    template <class Archive>
    void serialize(Archive& archive) {
        auto arrived = arrival_.has_value();
        archive(arrived);
        if constexpr (Archive::loading) arrival_ = arrived ? std::optional{ApplicationJump{}} : std::nullopt;
        if (arrived) archive(*arrival_);
        archive(departure_, prepared_, left_);
    }

private:
    void prepare(Request& request);
    void keep_departure(const Request& request);
    void jump(Request& request);
    void receive_arrival(Request& request) const;

    std::uint64_t program_id_;
    bool on_card_;
    std::optional<ApplicationJump> arrival_;  // laissé par le programme d'avant
    ApplicationJump departure_;               // à laisser au suivant,
    bool prepared_{};                         // une fois le saut préparé,
    bool left_{};                             // puis fait
};

} // namespace ravenemu::n3ds
