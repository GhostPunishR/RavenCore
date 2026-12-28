#pragma once

#include "apu/direct_mixer.hpp"
#include "apu/sound_processor.hpp"
#include "cartridge/program.hpp"
#include "input/controls.hpp"
#include "kernel/kernel.hpp"
#include "memory/physical_memory.hpp"
#include "ppu/display.hpp"
#include "ppu/graphics_processor.hpp"
#include "ppu/registers.hpp"
#include "services/config_service.hpp"
#include "machine/application_jump.hpp"
#include "storage/storage.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// Assemblage d'une Nintendo 3DS : mémoires, noyau, services, processeurs graphique et
// sonore, écrans.
namespace ravenemu::n3ds {

class AccessoryService;
class AppletService;
class CameraService;
class GraphicsService;
class InputService;
class MicrophoneService;
class Service;
class ServiceManager;
class SoundService;

struct Settings {
    Language language{Language::english};
    Region region{Region::europe};
    std::int64_t local_time{};  // heure de la console au démarrage, en secondes depuis 1970
    std::shared_ptr<Storage> storage;  // sauvegarde et carte SD, que l'hôte garde ; vides s'il n'en donne pas
    bool recompile{true};       // faux pour tout interpréter, même si l'hôte sait recompiler
    unsigned drawing_helpers{DrawingThreads::suitable_helpers()};  // fils qui peignent avec celui de la machine
    bool circle_pad_pro{false};  // l'accessoire est branché
    std::optional<ApplicationJump> arrival;  // le programme est lancé par un autre, ou par lui-même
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
    // Il s'est terminé en se relançant : l'hôte construit une console neuve, avec ceci pour
    // `arrival`. Absent sinon.
    [[nodiscard]] std::optional<ApplicationJump> relaunch() const;
    // Image de l'écran en 0x00RRVVBB, 400 ou 320 pixels sur 240.
    [[nodiscard]] const std::vector<std::uint32_t>& picture(Screen screen);

    // Son de la dernière image, à 32 728,5 Hz ; vide quand le programme est terminé.
    [[nodiscard]] const std::vector<StereoSample>& sound() const noexcept { return sound_; }

    [[nodiscard]] Kernel& kernel() noexcept { return kernel_; }

    // La mémoire réservée aux applications : le début de la FCRAM.
    [[nodiscard]] std::span<std::uint8_t> application_memory() noexcept { return memory_.fcram().first(kernel_.memory.limit()); }
    // Cette console remplace `previous`, qui ne doit plus servir : application_memory()
    // y garde son adresse, que l'hôte a pu donner à d'autres.
    void take_memory_of(Console& previous) noexcept;

    // État instantané, entre deux images : la console continue comme si de rien n'était.
    [[nodiscard]] std::vector<std::uint8_t> save_state();
    // À lire dans une console neuve du même programme, dont il remplit aussi les
    // sauvegardes. Lève SaveStateError s'il est abîmé : cette console est alors perdue.
    void load_state(std::span<const std::uint8_t> bytes);
    // Remet la console à l'heure, en secondes depuis 1970 : un état garde celle d'alors.
    void set_local_time(std::int64_t local_time);

private:
    void run_sound_frame();
    template <class Archive>
    void serialize(Archive& archive);
    template <class Archive>
    void serialize_time(Archive& archive);

    PhysicalMemory memory_;
    VideoRegisters video_;
    GraphicsProcessor graphics_processor_;
    SoundProcessor sound_processor_{memory_};
    DirectMixer direct_mixer_{memory_};
    Kernel kernel_{memory_};
    std::shared_ptr<Storage> storage_;
    FileView romfs_;
    std::array<std::uint8_t, 32> fingerprint_{};
    std::shared_ptr<ServiceManager> services_;
    std::shared_ptr<AppletService> applets_;
    std::shared_ptr<GraphicsService> graphics_;
    std::shared_ptr<InputService> input_;
    std::shared_ptr<SoundService> sound_service_;
    std::shared_ptr<MicrophoneService> microphone_;
    std::shared_ptr<CameraService> camera_;
    std::shared_ptr<AccessoryService> accessories_;
    std::vector<std::shared_ptr<Service>> all_services_;  // dans leur ordre de création, que suivent les états
    std::vector<std::uint32_t> top_, bottom_;
    // Le son avance par trames de 160 échantillons, l'image en demande 547 : une
    // trame d'avance, silencieuse au départ, évite d'en manquer.
    std::vector<StereoSample> waiting_sound_ = std::vector<StereoSample>(samples_per_sound_frame);
    std::vector<StereoSample> sound_;
    Ticks next_frame_{cycles_per_frame};
    Ticks next_sound_frame_{SoundProcessor::cycles_per_frame};
};

} // namespace ravenemu::n3ds
