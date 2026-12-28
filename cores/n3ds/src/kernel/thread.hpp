#pragma once

#include "cpu/float_unit.hpp"
#include "kernel/object.hpp"
#include "kernel/result.hpp"

#include "arm/registers.hpp"

#include <cstdint>
#include <limits>
#include <vector>

// Fil d'exécution du programme.
namespace ravenemu::n3ds {

class Mutex;

// Instant du noyau, en cycles du processeur depuis le démarrage.
using Ticks = std::uint64_t;
inline constexpr Ticks never = std::numeric_limits<Ticks>::max();

class Thread final : public WaitObject {
public:
    enum class Status : std::uint8_t {
        ready,       // prêt, ou en cours sur un processeur
        sleeping,    // jusqu'à `deadline`
        waiting,     // d'un ou plusieurs objets
        arbitrated,  // d'un signal sur une adresse
        finished,
    };

    // Priorité la plus basse ; 0 est la plus urgente.
    static constexpr std::uint32_t lowest_priority = 63;

    Thread(std::uint32_t thread_id, unsigned processor_index, std::uint32_t thread_priority) noexcept
        : id(thread_id), processor(processor_index), nominal_priority(thread_priority), priority(thread_priority) {}
    ~Thread() override;

    // Attendre un fil, c'est attendre sa fin.
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override {
        static_cast<void>(thread);
        return status == Status::finished;
    }

    std::uint32_t id;
    unsigned processor;
    std::uint32_t nominal_priority;
    std::uint32_t priority;           // relevée tant qu'un fil plus urgent attend un de ses mutex
    Status status{Status::ready};
    std::uint64_t order{};            // rang d'arrivée parmi les fils prêts de même priorité

    // Contexte, à jour quand le fil n'est pas sur un processeur.
    arm::Registers registers;
    std::uint32_t pc{};
    FloatUnit floats;
    std::uint32_t local_storage{};    // adresse de sa mémoire locale (TLS)

    // Attente en cours.
    Ticks deadline{never};
    std::vector<std::shared_ptr<WaitObject>> waits_for;
    bool waits_for_all{};
    bool wants_index{};               // l'appel rend aussi l'indice de l'objet obtenu
    std::uint32_t arbitrated_address{};

    std::vector<Mutex*> mutexes;      // tenus par le fil ; chacun s'en retire à sa destruction
};

} // namespace ravenemu::n3ds
