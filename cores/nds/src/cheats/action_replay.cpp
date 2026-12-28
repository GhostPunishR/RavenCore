#include "cheats/action_replay.hpp"

#include "machine/machine.hpp"

namespace ravenemu::nds {
namespace {

// La mémoire que voit l'ARM7, sans temps d'accès : RAM principale, WRAM
// partagée et propre (Bus7::peek et poke). Ailleurs, les lectures rendent 0
// et les écritures sont ignorées.
class Arm7View final : public ActionReplayMemory {
public:
    explicit Arm7View(Bus7& bus) : bus_(bus) {}
    std::uint32_t read(std::uint32_t address, unsigned width) override {
        return bus_.peek(address & ~(width - 1U), width);
    }
    void write(std::uint32_t address, std::uint32_t value, unsigned width) override {
        bus_.poke(address & ~(width - 1U), value, width);
    }

private:
    Bus7& bus_;
};

} // namespace

void ActionReplay::run(Machine& machine) {
    if (machine.asleep()) return;
    Arm7View memory{machine.bus7};
    run_on(memory);
}

} // namespace ravenemu::nds
