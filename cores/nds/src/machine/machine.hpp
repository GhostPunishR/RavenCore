#pragma once

#include "arm/cpu.hpp"
#include "bios/bios.hpp"
#include "cartridge/header.hpp"
#include "machine/hardware.hpp"
#include "machine/user_settings.hpp"
#include "memory/bus7.hpp"
#include "memory/bus9.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Le DS : deux processeurs et leur matériel. Le temps avance par tranches,
// jusqu'au prochain événement et d'au plus `max_slice` cycles système :
// l'ARM9 parcourt la tranche, puis l'ARM7, puis les événements échus
// s'exécutent. Une écriture de l'un (IPC, WRAM, IF de l'autre) peut donc
// être vue par l'autre avec au plus une tranche d'écart ; la longueur des
// tranches se règlera sur mesure.
namespace ravenemu::nds {

using Arm9 = arm::Cpu<arm::Architecture::armv5te, Bus9>;
using Arm7 = arm::Cpu<arm::Architecture::armv4t, Bus7>;

class Machine {
public:
    static constexpr Cycles max_slice = 64;
    static constexpr unsigned render_3d_line = 214;

    // Démarrage direct de la ROM, sans BIOS ni firmware de Nintendo : l'état
    // que ceux-ci laissent est reconstitué (direct_boot.cpp).
    explicit Machine(std::vector<std::uint8_t> rom);
    // Sur une ROM partagée, celle d'une autre machine par exemple
    // (hw.card.shared_rom()) : rien n'est recopié. `rom` : non nulle.
    // `settings` : les réglages utilisateur du firmware (langue, pseudo…),
    // dans la Flash du firmware et dans leur copie en RAM principale.
    explicit Machine(SharedRom rom, const UserSettings& settings = {});

    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    // Jusqu'à `target`, ou jusqu'à ce que la console s'endorme.
    void run_for(Cycles cycles) { run_until(hw.now + cycles); }
    void run_until(Cycles target);
    // Jusqu'au début du V-Blank suivant. La console qui dort passe l'image,
    // ou ce qu'il en reste, en veille (asleep).
    void run_frame();
    // Veille (HALTCNT mode 3, SWI Sleep ou CustomHalt de l'ARM7) : ni les CPU,
    // ni les écrans, ni les timers, ni le son n'avancent ; l'horloge temps
    // réel continue. run_frame rend alors une image de silence, et garde la
    // dernière image. L'ARM7 se réveille dès que IE ET IF n'est plus nul :
    // couvercle ouvert (IRQ 22), bouton selon KEYCNT, alarme de l'horloge.
    [[nodiscard]] bool asleep() const noexcept { return hw.asleep; }
    // Écran tactile : point touché (pixels de l'écran du bas), ou relâché ;
    // EXTKEYIN bit 6 suit le crayon.
    void set_touch(bool pressed, unsigned x = 0, unsigned y = 0) noexcept;
    // Bouton appuyé ou relâché (input/keypad.hpp) ; l'IRQ 12 suit KEYCNT.
    void set_button(Button button, bool pressed) noexcept;
    // Couvercle fermé ou ouvert (EXTKEYIN bit 7) : l'ouverture demande l'IRQ
    // 22 de l'ARM7 (GBATEK, « Screens unfolding »).
    void set_lid_closed(bool closed) noexcept;
    [[nodiscard]] bool lid_closed() const noexcept { return (hw.extended_keys & 0x80U) != 0; }
    // Son produit depuis le dernier retrait, en stéréo (gauche, droite) à
    // 32 728,5 Hz (1024 périodes système) : l'hôte le lit puis le vide.
    [[nodiscard]] std::vector<std::int16_t>& audio() noexcept { return hw.sound.output(); }
    // Date et heure de l'horloge temps réel (2000 à 2099), qui avancent
    // ensuite avec le temps émulé.
    void set_date_time(const DateTime& date_time) {
        hw.rtc.set_date_time(date_time, hw.now);
        hw.rtc_interrupt.check(hw.rtc, hw.scheduler, hw.irq7, hw.now);
    }
    // État instantané de toute la machine (machine_state.cpp) : format
    // versionné, ROM reconnue par son empreinte SHA-256. Le son déjà produit et
    // pas encore retiré n'en fait pas partie. Un état faux lève SaveStateError
    // et laisse la machine à moitié restaurée : l'hôte charge toujours dans une
    // machine neuve, construite avec la même ROM. La version 2, la version 1
    // suivie de la veille, n'est écrite que pendant la veille ; la version 3,
    // la version 2 suivie de la Wi-Fi, dès que le jeu s'en est servi. La lecture
    // accepte les deux dispositions de chaque version (tailles de file sur 8
    // ou 4 octets, selon la plateforme qui l'a écrite) et refuse un état aux
    // dates incohérentes.
    [[nodiscard]] std::vector<std::uint8_t> save_state() const;
    void load_state(std::span<const std::uint8_t> bytes);
    // L'état écrit avec des tailles de file sur `index_bytes` (4 ou 8) : la
    // disposition d'une autre plateforme, pour les tests de compatibilité.
    [[nodiscard]] std::vector<std::uint8_t> save_state(unsigned index_bytes) const;
    // Reprend l'empreinte déjà calculée d'une machine sur la même ROM (partagée,
    // ou comparée octet par octet), plutôt que de la recalculer au premier
    // état : la machine neuve où l'hôte charge un état s'épargne le SHA-256.
    void reuse_rom_hash(const Machine& other);
    // RAM principale (4 Mio) et DTCM (16 Kio), lues et écrites par l'hôte
    // (RetroAchievements, codes de triche du frontend).
    [[nodiscard]] std::span<std::uint8_t> main_ram() noexcept { return hw.memory.main_ram; }
    [[nodiscard]] std::span<std::uint8_t> dtcm() noexcept { return hw.cp15.dtcm_memory(); }
    // La machine neuve qui en remplace une autre (redémarrage, état relu)
    // recopie sa RAM principale et sa DTCM dans les tampons de `previous`,
    // puis les reprend : leurs adresses restent celles que l'hôte connaît.
    // `previous`, qui garde les anciens tampons de celle-ci, ne sert plus.
    void take_memory_of(Machine& previous) noexcept;
    // Les deux écrans de la dernière image, en ARGB8888 : 256 × 192 en haut,
    // puis 256 × 192 en bas.
    // Dessin sur des fils à part, la 3D (render_thread.hpp) et les lignes 2D
    // (line_thread.hpp), ou sur celui de l'appelant : l'image est la même.
    void set_threaded(bool threaded) {
        hw.line_thread.set_threaded(threaded);
        hw.render_thread.set_threaded(threaded);
    }
    // Attend les lignes confiées à leur fil : entre deux run_frame, il n'y en a plus.
    [[nodiscard]] const std::vector<std::uint32_t>& frame() {
        hw.line_thread.finish();
        return hw.frame;
    }

    Hardware hw;
    Bus9 bus9{hw};
    Bus7 bus7{hw};
    Arm9 arm9{bus9};
    Arm7 arm7{bus7};
    Bios<Arm9, Bus9, true> bios9{hw, arm9, bus9};
    Bios<Arm7, Bus7, false> bios7{hw, arm7, bus7};
    CartridgeHeader header;

private:
    template <class Archive>
    void serialize(Archive& archive, std::uint16_t format);
    [[nodiscard]] const std::array<std::uint8_t, 32>& rom_hash() const;
    void read_state(std::span<const std::uint8_t> bytes, unsigned index_bytes);
    void check_times() const;
    void direct_boot(const UserSettings& settings);
    void boot_memory(const UserSettings& settings);
    void boot_processors();
    // Veille : l'ARM7 se réveille dès que IE ET IF n'est plus nul (run_arm7).
    // Défini ici pour être mis en ligne : run_until le teste à chaque tranche.
    bool sleeping() noexcept {
        if (hw.asleep && hw.irq7.pending()) hw.asleep = false;
        return hw.asleep;
    }
    void sleep_for(Cycles duration);
    void run_arm9(Cycles end);
    void run_arm7(Cycles end);
    void settle(Cycles now);
    void render_line(unsigned line);
    void render_captured_line(unsigned line, std::span<std::uint32_t, Engine2d::width> out);
    void arm_main_memory_display() noexcept;
    void feed_main_memory_display();
    void on_lcd_event(LcdTiming::Phase phase, Cycles now);
    void on_card_event();
    void sync_cp15() noexcept;

    mutable std::optional<std::array<std::uint8_t, 32>> rom_hash_;  // calculée au premier état
};

} // namespace ravenemu::nds
