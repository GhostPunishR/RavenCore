#pragma once

#include "cpu/float_unit.hpp"
#include "kernel/object.hpp"
#include "kernel/result.hpp"

#include "arm/registers.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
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
    static constexpr unsigned processor_count = 2;
    // Objets attendus à la fois.
    static constexpr std::size_t largest_wait = 64;

    Thread(std::uint32_t thread_id, unsigned processor_index, std::uint32_t thread_priority) noexcept
        : id(thread_id), processor(processor_index), nominal_priority(thread_priority), priority(thread_priority) {}
    ~Thread() override;

    // Attendre un fil, c'est attendre sa fin.
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override {
        static_cast<void>(thread);
        return status == Status::finished;
    }
    // Ses mutex se relisent après tous les objets (Kernel::serialize_owners).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(id, processor, nominal_priority, priority);
        archive.choice(status, Status::finished);
        archive(order, registers, registers.ge, pc, floats, local_storage, deadline);
        archive.objects(waits_for, largest_wait);
        archive(waits_for_all, wants_index, arbitrated_address);
        archive.require(processor < processor_count && nominal_priority <= lowest_priority && priority <= lowest_priority);
        archive.require(registers.mode == arm::mode::user && registers.ge < 16 && pc % (registers.thumb ? 2U : 4U) == 0);
        archive.require(status != Status::finished || waits_for.empty());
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
