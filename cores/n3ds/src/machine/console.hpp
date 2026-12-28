#pragma once

#include "cartridge/program.hpp"
#include "input/controls.hpp"
#include "kernel/kernel.hpp"
#include "memory/physical_memory.hpp"
#include "ppu/display.hpp"
#include "ppu/graphics_processor.hpp"
#include "ppu/registers.hpp"
#include "services/config_service.hpp"
#include "storage/storage.hpp"

#include <cstdint>
#include <memory>
#include <vector>

// Assemblage d'une Nintendo 3DS : mémoires, noyau, services, processeur graphique et écrans.
namespace ravenemu::n3ds {

class GraphicsService;
class InputService;
class ServiceManager;

struct Settings {
    Language language{Language::english};
    Region region{Region::europe};
    std::int64_t local_time{};  // heure de la console au démarrage, en secondes depuis 1970
    std::shared_ptr<Storage> storage;  // sauvegarde et carte SD, que l'hôte garde ; vides s'il n'en donne pas
    Kernel::Log log;            // ce que le programme demande et que le cœur ne sait pas faire
};

class Console {
public:
    // Un point du balayage dure 24 cycles du processeur ; une image a 451 sur 414
    // points, bords compris, soit 59,83 images par seconde (GBATEK, « PDCx »).
    static constexpr Ticks cycles_per_frame = 24ULL * 451 * 414;

    Console(const Program& program, const Settings& settings);
    ~Console();
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;

    // Exécute une image. Une faute du programme lève ProgramStopped.
    void run_frame(const Controls& controls);
    // Le programme s'est terminé de lui-même.
    [[nodiscard]] bool finished() const noexcept { return kernel_.finished(); }
    // Image de l'écran en 0x00RRVVBB, 400 ou 320 pixels sur 240.
    [[nodiscard]] const std::vector<std::uint32_t>& picture(Screen screen);

    [[nodiscard]] Kernel& kernel() noexcept { return kernel_; }

private:
    PhysicalMemory memory_;
    VideoRegisters video_;
    GraphicsProcessor graphics_processor_{memory_};
    Kernel kernel_{memory_};
    std::shared_ptr<ServiceManager> services_;
    std::shared_ptr<GraphicsService> graphics_;
    std::shared_ptr<InputService> input_;
    std::vector<std::uint32_t> top_, bottom_;
    Ticks next_frame_{cycles_per_frame};
};

} // namespace ravenemu::n3ds
