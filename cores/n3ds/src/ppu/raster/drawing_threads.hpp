#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/raster/drawing_batch.hpp"
#include "ppu/raster/painter.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Peinture des lots de triangles, partagée entre le fil de la machine et ceux qui
// l'aident. Chacun prend la prochaine bande de l'image et la peint en entier ; les lots
// se suivent. Pendant qu'un lot se peint, la machine prépare le suivant. L'image ne
// dépend pas du nombre de fils.
namespace ravenemu::n3ds {

class DrawingThreads {
public:
    static constexpr unsigned most_helpers = 3;
    // Fils que l'hôte peut donner sans gêner l'affichage et le son.
    [[nodiscard]] static unsigned suitable_helpers() noexcept;

    explicit DrawingThreads(PhysicalMemory& memory, unsigned helpers = suitable_helpers());
    ~DrawingThreads();
    DrawingThreads(const DrawingThreads&) = delete;
    DrawingThreads& operator=(const DrawingThreads&) = delete;

    // Lot que la machine remplit.
    [[nodiscard]] DrawingBatch& batch() noexcept { return batches_[filled_]; }
    // Les fils n'ont plus rien à peindre et le lot en cours vaut la peine de leur être donné.
    [[nodiscard]] bool ready() const noexcept;
    // Donne ce lot à peindre et en ouvre un autre. Il commence une fois le précédent fini.
    void submit();
    // Attend que tout soit peint.
    void finish();
    // Peint un triangle sur-le-champ, tout le reste étant fini.
    void paint_now(const DrawingSettings& settings, const PreparedTriangle& triangle, std::uint32_t texture_age);

private:
    void start(unsigned helpers);
    void help(Painter& painter);  // vie d'un fil
    void paint(const DrawingBatch& batch, Painter& painter);
    void complete();

    PhysicalMemory& memory_;
    unsigned wanted_;  // fils voulus, créés au premier lot qui en vaut la peine
    std::array<DrawingBatch, 2> batches_;
    std::size_t filled_{};
    DrawingBatch* shared_{};  // lot donné aux fils, vu de la machine
    std::vector<std::unique_ptr<Painter>> painters_;  // le premier est celui de la machine
    std::vector<std::thread> threads_;

    std::atomic<std::int64_t> next_band_{};
    std::atomic<std::int64_t> unpainted_{};  // bandes du lot donné qui ne sont pas finies
    // Sous `mutex_`
    const DrawingBatch* open_{};  // lot que les fils peuvent rejoindre
    std::uint64_t number_{};      // son numéro
    unsigned working_{};          // fils qui l'ont rejoint et n'ont pas fini
    bool stopping_{};
    std::mutex mutex_;
    std::condition_variable wake_;  // un lot à peindre, ou l'arrêt
    std::condition_variable done_;  // plus personne n'y travaille
};

} // namespace ravenemu::n3ds
