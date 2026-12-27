#pragma once

#include "apu/audio_interface.hpp"
#include "cartridge/rom.hpp"
#include "cartridge/save_data.hpp"
#include "cartridge/save_memory.hpp"
#include "cartridge/save_type.hpp"
#include "cpu/cpu.hpp"
#include "disk/disk.hpp"
#include "disk/disk_drive.hpp"
#include "dma/peripheral_interface.hpp"
#include "input/controller.hpp"
#include "interrupts/interrupt_pins.hpp"
#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "machine/wall_clock.hpp"
#include "memory/bus.hpp"
#include "memory/rdram.hpp"
#include "memory/rdram_interface.hpp"
#include "ppu/display_processor.hpp"
#include "ppu/video_interface.hpp"
#include "rsp/scalar_unit.hpp"
#include "rsp/signal_processor.hpp"
#include "serial/peripheral_chip.hpp"
#include "serial/serial_interface.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

// Une Nintendo 64 complète, sa cartouche en place.
namespace ravenemu::n64 {

struct MachineOptions {
    bool expansion_pak = true;
    SaveType save_type = SaveType::automatic;
    // Les sauvegardes, que la machine modifie sur place ; neuves si l'hôte n'en
    // donne pas.
    std::shared_ptr<SaveData> save{};
    // Un lecteur 64DD sous la console, ce disque dedans. Le jeu écrit sur le
    // disque même, que l'hôte partage.
    std::shared_ptr<Disk> disk{};
    // La mémoire morte du lecteur ; sans elle, ou si elle ne va pas avec le
    // disque, une mémoire vide (disk/drive_firmware.hpp).
    std::shared_ptr<const Rom> disk_firmware{};
};

class Machine {
public:
    // Lève RomLoadError si `image` n'est pas une cartouche N64.
    explicit Machine(std::vector<std::uint8_t> image, MachineOptions options = {})
        : Machine(std::make_shared<const Rom>(std::move(image)), std::move(options)) {}
    // Plusieurs machines peuvent partager une ROM : une machine neuve, à chaque
    // redémarrage, ne la recopie pas.
    // Avec un disque, `rom` peut être nul : la console démarre alors sur le disque.
    explicit Machine(std::shared_ptr<const Rom> rom, MachineOptions options = {});
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    // Exécute une trame de l'image, un soixantième de seconde en NTSC.
    void run_field();
    // Juste après l'allumage : mène le programme de démarrage jusqu'à la première
    // instruction du jeu, copié en mémoire. Faux s'il n'y arrive pas en une seconde.
    bool run_to_entry_point();

    // L'heure du joueur, pour les horloges à pile. Elle avance ensuite avec la
    // console ; l'hôte la redonne après avoir relu un état.
    void set_time(Seconds seconds) noexcept { wall_clock_.set(seconds); }

    void set_controller(std::size_t port, const ControllerState& state) { peripheral_chip_.port(port).set_controller(state); }
    void insert_accessory(std::size_t port, Accessory accessory) { peripheral_chip_.port(port).insert(accessory); }
    // La cartouche Game Boy du Transfer Pak de cette manette, partagée avec l'hôte.
    void insert_game_pak(std::size_t port, std::shared_ptr<gbc::GamePak> game) { peripheral_chip_.port(port).insert_game(std::move(game)); }
    // Le micro, à la place d'une manette. Il faut lui donner du son à chaque trame ;
    // nul s'il n'est pas branché sur cette prise.
    void plug_voice_unit(std::size_t port, VoiceRegion region) { peripheral_chip_.port(port).plug_voice_unit(region); }
    void unplug_voice_unit(std::size_t port) { peripheral_chip_.port(port).unplug_voice_unit(); }
    [[nodiscard]] VoiceUnit* voice_unit(std::size_t port) { return peripheral_chip_.port(port).voice_unit(); }
    // Le Rumble Pak de cette manette fait tourner son moteur.
    [[nodiscard]] bool rumbling(std::size_t port) const { return peripheral_chip_.port(port).rumbling(); }

    // Entre deux trames : toute la console, sauvegardes comprises.
    [[nodiscard]] std::vector<std::uint8_t> save_state() const;
    // Lève SaveStateError si l'état ne va pas avec cette cartouche ou cette
    // console. La machine est alors à moitié restaurée : ne plus s'en servir.
    void load_state(std::span<const std::uint8_t> bytes);
    // Ce qu'un état peut compter d'octets de plus que celui d'une machine neuve :
    // un tampon de son, une image entrelacée et quatre micros.
    static constexpr std::size_t state_growth = AudioOutput::maximum_frames * sizeof(AudioOutput::Frame)
        + VideoFrame::maximum_width * VideoFrame::maximum_height * 4U + PeripheralChip::port_count * VoiceUnit::largest_state + 64U;

    [[nodiscard]] const std::shared_ptr<const Rom>& rom() const noexcept { return rom_; }
    [[nodiscard]] SaveData& save_data() noexcept { return *save_; }
    [[nodiscard]] const VideoFrame& frame() const noexcept { return video_.frame(); }
    [[nodiscard]] double field_rate() const noexcept { return video_.field_rate(); }
    // Le son depuis le dernier appel, stéréo, à cette cadence.
    static constexpr std::uint32_t sample_rate = AudioOutput::rate;
    [[nodiscard]] std::vector<std::int16_t> take_samples() { return audio_.take_samples(); }

    [[nodiscard]] Cpu& cpu() noexcept { return cpu_; }
    [[nodiscard]] Bus& bus() noexcept { return bus_; }
    [[nodiscard]] Rdram& rdram() noexcept { return rdram_; }
    [[nodiscard]] Scheduler& scheduler() noexcept { return scheduler_; }
    // Dessiner sur un ou deux autres fils (selon la machine hôte, par défaut) ou
    // sur-le-champ (0) : même résultat.
    void set_drawing_threads(unsigned count) noexcept { display_.set_drawing_threads(count); }
    [[nodiscard]] SignalProcessor& signal_processor() noexcept { return signal_; }
    [[nodiscard]] ScalarUnit& signal_program() noexcept { return signal_program_; }

private:
    void boot() noexcept;
    void boot_from(const Rom& image, bool in_drive) noexcept;
    void start_disk() noexcept;
    [[nodiscard]] bool starts_disk() const noexcept;
    void handle(Event event);
    void run_signal_program() noexcept;
    template <class Archive>
    void serialize(Archive& archive);

    std::shared_ptr<const Rom> rom_;
    std::shared_ptr<SaveData> save_;
    SaveType save_type_;
    Scheduler scheduler_;
    WallClock wall_clock_{scheduler_};
    InterruptPins pins_;
    Rdram rdram_;
    RdramInterface rdram_interface_;
    MipsInterface mips_;
    SignalProcessor signal_;
    DisplayProcessor display_;
    ScalarUnit signal_program_;
    VideoInterface video_;
    AudioInterface audio_;
    SaveMemory save_memory_;
    std::shared_ptr<Disk> disk_;
    std::shared_ptr<const Rom> disk_firmware_; // nulle sans lecteur
    std::unique_ptr<DiskDrive> disk_drive_;
    PeripheralInterface peripheral_;
    PeripheralChip peripheral_chip_;
    SerialInterface serial_;
    Bus bus_;
    Cpu cpu_;
    bool field_finished_ = false;
};

} // namespace ravenemu::n64
