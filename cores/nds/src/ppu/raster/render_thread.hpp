#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/render_registers.hpp"
#include "ppu/raster/renderer.hpp"
#include "ppu/vram.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <mutex>
#include <optional>
#include <thread>
#include <tuple>

// Rendu 3D sur des fils à part : lancés à la ligne 214 (Machine::render_3d_line),
// ils tracent l'image par bandes de lignes pendant que les CPU avancent, deux
// bandes à la fois si l'appareil a au moins quatre cœurs, et l'un d'eux finit
// les lignes dans l'ordre. La
// machine attend chaque ligne au moment de l'afficher (wait_line), et tout le
// rendu (finish) avant ce qui change ce qu'il lit :
// - SWAP_BUFFERS au V-Blank, qui remplace la RAM de rendu ;
// - une écriture de VRAMCNT, seule à changer les emplacements de texture et
//   leurs palettes : le CPU n'écrit que des banques projetées ailleurs ;
// - l'état instantané, qui lit l'image.
// Les registres du rendu et DISP3DCNT sont recopiés au lancement, car le CPU
// peut les écrire pendant le rendu. L'image est donc, octet pour octet, celle
// d'un rendu fait d'un bloc à la ligne 214.
// Un rendu dont rien n'a changé depuis le précédent (même jeu de polygones,
// mêmes registres, même VRAM) n'est pas refait : l'image est déjà là.
// Sans fil (set_threaded(false), ou aucun fil possible), le rendu se fait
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
    // Le prochain rendu sera refait, même si rien n'a changé (état relu).
    void forget() noexcept { source_.reset(); }
    // Numéro de l'image rendue : il change à chaque rendu refait.
    [[nodiscard]] std::uint64_t image() const noexcept { return image_; }
    // Attend que la ligne `row` soit finie (contours et brouillard compris).
    void wait_line(unsigned row) {
        if (busy_ && ready_.load(std::memory_order_acquire) <= row) wait(row + 1);
    }
    // La même attente, pour un autre fil que celui de la machine
    // (line_thread.hpp), tant que celle-ci ne lance pas de rendu.
    void wait_drawn(unsigned row) {
        if (ready_.load(std::memory_order_acquire) > row) return;
        std::unique_lock lock{mutex_};
        done_.wait(lock, [&] { return ready_.load(std::memory_order_relaxed) > row; });
    }
    // Attend la fin du rendu lancé, s'il y en a un ; relance son exception.
    void finish() {
        if (busy_) wait(Renderer::height);
    }

private:
    // Ce dont dépend une image.
    struct Source {
        std::uint64_t polygons{};
        std::uint64_t vram{};
        std::uint32_t display_control{};
        std::array<std::uint32_t, std::tuple_size_v<decltype(RenderRegisters::words)>> registers{};

        bool operator==(const Source&) const = default;
    };

    static constexpr unsigned bands = Renderer::height / band_rows;
    static_assert(bands * band_rows == Renderer::height);

    struct Worker {
        Renderer::Tracer tracer;
        std::thread thread;
    };

    void wait(unsigned rows);
    void create_workers();
    void stop();
    void run(Renderer::Tracer& tracer);
    template <typename Work>
    void unlocked(std::unique_lock<std::mutex>& lock, Work work);
    void finish_bands(std::unique_lock<std::mutex>& lock);

    Renderer& renderer_;
    bool threaded_{true};
    std::optional<Source> source_;  // de l'image rendue, ou en cours de rendu
    std::uint64_t image_{};
    bool busy_{};  // un rendu lancé, pas encore attendu en entier ; lu par ce fil-ci seul
    // Partagé avec les fils du rendu, sous `mutex_` ; `ready_` se lit aussi sans.
    std::mutex mutex_;
    std::condition_variable wake_;  // rendu demandé, bandes à tracer, ou arrêt
    std::condition_variable done_;  // lignes livrées, ou rendu fini
    std::atomic<unsigned> ready_{Renderer::height};  // lignes finies de l'image en cours
    bool pending_{};      // un rendu demandé, pas encore fini
    bool to_begin_{};     // il attend Renderer::begin
    unsigned next_band_{bands};  // prochaine bande à tracer
    std::array<bool, bands> traced_{};
    unsigned finished_{};  // bandes finies, dans l'ordre
    bool finishing_{};     // un fil finit des lignes
    unsigned active_{};    // fils au travail, hors du verrou
    bool stopping_{};
    const geometry::PolygonRam* ram_{};
    const Vram* vram_{};
    std::uint32_t display_control_{};
    RenderRegisters registers_;
    std::exception_ptr error_;
    std::array<Worker, 2> workers_;  // créés au premier rendu
};

} // namespace ravenemu::nds
