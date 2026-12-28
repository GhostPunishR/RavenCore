#include "cheats/action_replay.hpp"

#include "input/controls.hpp"
#include "machine/console.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ravenemu::n3ds {
namespace {

class ProgramView final : public ActionReplayMemory {
public:
    explicit ProgramView(ProcessMemory& memory) : memory_(memory) {}
    std::uint32_t read(std::uint32_t address, unsigned width) override {
        std::array<std::uint8_t, 4> bytes{};
        if (!memory_.peek(address, std::span{bytes}.first(width))) return 0;
        return bytes[0] | std::uint32_t{bytes[1]} << 8U | std::uint32_t{bytes[2]} << 16U | std::uint32_t{bytes[3]} << 24U;
    }
    void write(std::uint32_t address, std::uint32_t value, unsigned width) override {
        std::array<std::uint8_t, 4> bytes{};
        for (std::size_t index = 0; index < bytes.size(); ++index) bytes[index] = static_cast<std::uint8_t>(value >> (8U * index));
        memory_.poke(address, std::span{bytes}.first(width));
    }

private:
    ProcessMemory& memory_;
};

// Le format compte aussi l'écran tactile comme un bouton.
constexpr std::uint32_t touch_button = 1U << 20U;

} // namespace

void ActionReplay::run(Console& console, const Controls& controls) {
    ProgramView memory{console.kernel().memory};
    run_on(memory, controls.held() | (controls.touched ? touch_button : 0U));
}

} // namespace ravenemu::n3ds
