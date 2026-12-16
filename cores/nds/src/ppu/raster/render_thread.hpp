#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/render_registers.hpp"
#include "ppu/raster/renderer.hpp"
#include "ppu/vram.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>

// Rendu 3D sur un fil à part : lancé à la ligne 214 (Machine::render_3d_line),
// il trace l'image par bandes de lignes pendant que les CPU avancent. La
// machine attend chaque ligne au moment de l'afficher (wait_line), et tout le
// rendu (finish) avant ce qui change ce qu'il lit :
// - SWAP_BUFFERS au V-Blank, qui remplace la RAM de rendu ;
// - une écriture de VRAMCNT, seule à changer les emplacements de texture et
//   leurs palettes : le CPU n'écrit que des banques projetées ailleurs ;
// - l'état instantané, qui lit l'image.
// Les registres du rendu et DISP3DCNT sont recopiés au lancement, car le CPU
// peut les écrire pendant le rendu. L'image est donc, octet pour octet, celle
// d'un rendu fait d'un bloc à la ligne 214.
// Sans fil (set_threaded(false), ou fil impossible à créer), le rendu se fait
// d'un bloc, sur-le-champ.
namespace ravenemu::nds {

class RenderThread {
public:
    // Lignes tracées d'une traite, puis livrées.
    static constexpr unsigned band_rows = 8;

    explicit RenderThread(Renderer& renderer) noexcept : renderer_(renderer) {}
    RenderThread(const RenderThread&) = delete;
    RenderThread& operator=(const RenderThread&) = delete;
    ~RenderThread();

    [[nodiscard]] bool threaded() const noexcept { return threaded_; }
    void set_threaded(bool threaded);
    // Un rendu lancé sur le fil, pas encore attendu en entier.
    [[nodiscard]] bool busy() const noexcept { return busy_; }
    // Rendu de la RAM de rendu, après la fin du précédent.
    void start(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers,
               const Vram& vram);
    // Attend que la ligne `row` soit finie (contours et brouillard compris).
    void wait_line(unsigned row) {
        if (busy_ && ready_.load(std::memory_order_acquire) <= row) wait(row + 1);
    }
    // Attend la fin du rendu lancé, s'il y en a un ; relance son exception.
    void finish() {
        if (busy_) wait(Renderer::height);
    }

private:
    void wait(unsigned rows);
    void stop();
    void run();
    void publish(unsigned rows);

    Renderer& renderer_;
    bool threaded_{true};
    bool busy_{};  // un rendu lancé, pas encore attendu en entier ; lu par ce fil-ci seul
    // Partagé avec le fil du rendu, sous `mutex_` ; `ready_` se lit aussi sans.
    std::mutex mutex_;
    std::condition_variable wake_;  // rendu demandé, ou arrêt
    std::condition_variable done_;  // lignes livrées, ou rendu fini
    std::atomic<unsigned> ready_{};  // lignes finies de l'image en cours
    bool pending_{};
    bool stopping_{};
    const geometry::PolygonRam* ram_{};
    const Vram* vram_{};
    std::uint32_t display_control_{};
    RenderRegisters registers_;
    std::exception_ptr error_;
    std::thread worker_;  // créé au premier rendu
};

} // namespace ravenemu::nds
