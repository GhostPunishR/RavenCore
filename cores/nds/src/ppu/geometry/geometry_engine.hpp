#pragma once

#include "ppu/geometry/command_fifo.hpp"
#include "ppu/geometry/lighting.hpp"
#include "ppu/geometry/matrix_unit.hpp"
#include "ppu/geometry/polygon_assembler.hpp"
#include "machine/scheduler.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

// Moteur de géométrie de l'ARM9 (GBATEK, « DS 3D Overview », « DS 3D I/O
// Map », « DS 3D Geometry Commands », « DS 3D Status », « DS 3D Tests ») :
// - commandes envoyées à GXFIFO (0x04000400 à 0x0400043F), groupées ou non,
//   ou à leurs ports (0x04000440 à 0x040005FF : commande = (port - 400h) / 4) ;
// - une commande attend tous ses paramètres, puis s'exécute pendant la
//   durée de la table de GBATEK (cycles de 33,51 MHz) ; MTX_MULT et
//   MTX_TRANS prennent 30 cycles de plus en mode 2. Ses effets valent dès
//   son début ;
// - SWAP_BUFFERS arrête le moteur jusqu'au V-Blank, puis 392 cycles ;
// - un CPU qui écrit dans le FIFO plein attend qu'une place se libère. S'il
//   attend le V-Blank, l'entrée est tout de même gardée (le CPU ne peut pas
//   attendre ici l'affichage), et GXSTAT compte au plus 256 entrées ;
// - GXSTAT (0x04000600) : bit 0 test en cours, ou qui attend dans le FIFO
//   (GBATEK demande de guetter ce bit après l'envoi : à 0 trop tôt, il ferait
//   lire la réponse du test d'avant), bit 1 résultat de BOX_TEST, bits 8-13
//   niveaux des piles, bit 14 PUSH ou POP en cours, bit 15 erreur de pile,
//   bits 16-26 état du FIFO, bit 27 moteur occupé, bits 30-31 IRQ du FIFO
//   (1 : moins de la moitié, 2 : vide), lue comme un niveau ;
// - BOX_TEST : polygon_assembler.hpp ;
// - POS_TEST et VEC_TEST rendent leurs résultats (0x04000620, 0x04000630) ;
//   CLIPMTX_RESULT et VECMTX_RESULT (0x04000640, 0x04000680) relisent les
//   matrices.
// - sommets et polygones : polygon_assembler.hpp ; RAM_COUNT (0x04000604)
//   compte le jeu en cours de remplissage, SWAP_BUFFERS l'échange au V-Blank ;
//   DISP_1DOT_DEPTH (0x04000610) s'applique tout de suite, sans le FIFO.
// - éclairage : lighting.hpp. NORMAL dure 9 cycles, plus un par lumière
//   active au-delà de la première (GBATEK : 9 à 12 cycles selon le nombre
//   de lumières, sans la table exacte).
namespace ravenemu::nds::geometry {

class GeometryEngine {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(fifo_, packed_, matrices_, assembler_, lighting_, swap_parameters_, time_, busy_until_, executing_, waiting_vblank_,
                irq_mode_, box_result_, position_result_, vector_result_);
    }
    // E/S de 0x04000400 à 0x040006A3, `offset` depuis 0x04000400. Une
    // écriture rend la date où le CPU peut continuer (au moins `now`).
    Cycles write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask, Cycles now);
    [[nodiscard]] std::uint32_t read(std::uint32_t offset, Cycles now);

    // Exécute les commandes jusqu'à `now`.
    void run(Cycles now) {
        if (busy_until_ > time_ && busy_until_ > now) {  // la commande en cours continue
            time_ = std::max(time_, now);
        } else if (fifo_.empty()) {  // la dernière commande est finie
            time_ = std::max({time_, busy_until_, now});
            executing_ = 0;
        } else {
            run_commands(now);
        }
    }
    void on_vblank(Cycles now);
    // Fin de la commande en cours, sinon jamais.
    [[nodiscard]] Cycles next_event() const noexcept { return busy_until_ > time_ ? busy_until_ : Scheduler::never; }
    // Temps du moteur : celui de la machine, ou plus tard après une écriture
    // que le FIFO plein a fait attendre.
    [[nodiscard]] Cycles time() const noexcept { return time_; }
    // IRQ 21 (niveau) et départ de la DMA de géométrie (moins de la moitié).
    [[nodiscard]] bool irq_condition() const noexcept {
        switch (irq_mode_ >> 30U) {
        case 1: return wants_dma();
        case 2: return fifo_.fifo_count() == 0;
        default: return false;
        }
    }
    [[nodiscard]] bool wants_dma() const noexcept { return fifo_.fifo_count() < CommandFifo::fifo_capacity / 2; }

    [[nodiscard]] const MatrixUnit& matrices() const noexcept { return matrices_; }
    [[nodiscard]] const PolygonAssembler& polygons() const noexcept { return assembler_; }
    [[nodiscard]] const Lighting& lighting() const noexcept { return lighting_; }
    // DISP3DCNT bit 13 : RAM des polygones ou des sommets pleine.
    [[nodiscard]] bool overflow() const noexcept { return assembler_.overflow(); }
    void acknowledge_overflow() noexcept { assembler_.acknowledge_overflow(); }
    [[nodiscard]] std::uint32_t status() const noexcept;

private:
    void run_commands(Cycles now);
    void push(Entry entry, Cycles now);
    void execute(std::uint8_t command, const std::array<std::uint32_t, 32>& parameters);
    [[nodiscard]] Cycles duration(std::uint8_t command) const noexcept;
    [[nodiscard]] bool busy() const noexcept { return busy_until_ > time_ || waiting_vblank_ || !fifo_.empty(); }

    CommandFifo fifo_;
    PackedCommands packed_;
    MatrixUnit matrices_;
    PolygonAssembler assembler_;
    Lighting lighting_;
    std::uint32_t swap_parameters_{};
    Cycles time_{};
    Cycles busy_until_{};
    std::uint8_t executing_{};
    bool waiting_vblank_{};
    std::uint32_t irq_mode_{};
    bool box_result_{};
    std::array<std::int32_t, 4> position_result_{};
    std::array<std::uint16_t, 3> vector_result_{};
};

} // namespace ravenemu::nds::geometry
