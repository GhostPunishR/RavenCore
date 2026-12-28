#pragma once

#include "cpu/recompiler/arm64_assembler.hpp"

#include <array>
#include <cstdint>

// Registres flottants du programme gardés dans ceux de l'hôte pendant un bloc.
// Leur place en mémoire n'est mise à jour qu'à la sortie, ou quand l'hôte manque
// de registres.
namespace ravenemu::n3ds::recompiler {

class FloatCache {
public:
    static constexpr unsigned register_count = 32;

    // Registres modifiés et pas encore rangés, à un instant du bloc.
    struct Pending {
        std::uint32_t dirty{};
        std::array<std::uint8_t, register_count> host{};
    };

    // `memory` : place du premier registre depuis host::state.
    FloatCache(Assembler& code, std::uint32_t memory) noexcept : code_(code), memory_(memory) {}

    // Registre de l'hôte qui contient `index`, chargé au besoin.
    [[nodiscard]] Host read(unsigned index);
    // Registre de l'hôte où écrire une nouvelle valeur de `index`.
    [[nodiscard]] Host define(unsigned index);
    // Deux registres simples d'un coup, vus comme un double : `memory` les reçoit.
    void write_back(unsigned first, unsigned count);
    // La mémoire a changé : les valeurs gardées pour ces registres ne valent plus rien.
    void forget(unsigned first, unsigned count) noexcept;

    void write_back_all() { write_back(0, register_count); }
    void forget_all() noexcept { forget(0, register_count); }
    [[nodiscard]] Pending pending() const noexcept { return {dirty_, host_}; }
    void emit(const Pending& pending) { store(pending, pending.dirty); }

private:
    // Les huit premiers servent aux calculs ; la moitié basse de V8 à V15
    // appartient à l'appelant.
    static constexpr Host first_host = 16;
    static constexpr unsigned host_count = 16;
    static constexpr std::uint8_t absent = 0xff;

    Host take(unsigned index);
    void store(const Pending& pending, std::uint32_t mask);

    Assembler& code_;
    std::uint32_t memory_;
    std::array<std::uint8_t, register_count> host_ = filled(absent);
    std::array<std::uint8_t, host_count> owner_{};  // registre du programme, absent si libre
    std::array<std::uint32_t, host_count> used_{};  // date du dernier usage
    std::uint32_t dirty_{};
    std::uint32_t clock_{};

    static constexpr std::array<std::uint8_t, register_count> filled(std::uint8_t value) noexcept {
        std::array<std::uint8_t, register_count> all{};
        all.fill(value);
        return all;
    }
};

} // namespace ravenemu::n3ds::recompiler
