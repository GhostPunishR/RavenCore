#pragma once

#include "kernel/process_memory.hpp"
#include "kernel/synchronization.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>

// « APT:U », la vie de l'application parmi celles du système : réveil, menu HOME,
// mise en veille. Ici l'application est seule et toujours au premier plan.
namespace ravenemu::n3ds {

class AppletService final : public Service {
public:
    void handle(Request& request) override;

private:
    enum class Command : std::uint32_t { none = 0, wake_up = 1 };

    void receive_parameter(Request& request, bool remove);
    void load_font(ProcessMemory& memory);

    std::shared_ptr<Mutex> lock_ = std::make_shared<Mutex>();
    std::shared_ptr<Event> notification_ = std::make_shared<Event>(Reset::one_shot);
    std::shared_ptr<Event> parameter_ready_ = std::make_shared<Event>(Reset::one_shot);
    Command waiting_{Command::none};
    std::shared_ptr<MemoryBlock> font_;  // préparée à la première demande
    std::uint32_t processor_share_{};
};

} // namespace ravenemu::n3ds
