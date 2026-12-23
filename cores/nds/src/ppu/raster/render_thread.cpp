#include "ppu/raster/render_thread.hpp"

#include <system_error>
#include <utility>

namespace ravenemu::nds {

RenderThread::~RenderThread() {
    if (busy_) {
        std::unique_lock lock{mutex_};
        done_.wait(lock, [&] { return !pending_; });  // une exception du rendu se perd ici
    }
    stop();
}

void RenderThread::stop() {
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_all();
    for (auto& worker : workers_)
        if (worker.thread.joinable()) worker.thread.join();
    stopping_ = false;
}

// Un second fil n'aide que s'il reste un cœur pour la machine et un autre pour
// les lignes 2D.
void RenderThread::create_workers() {
    const auto count = std::thread::hardware_concurrency() >= 4 ? workers_.size() : 1;
    try {
        for (std::size_t index = 0; index < count; ++index)
            workers_[index].thread = std::thread{[this, index] { run(workers_[index].tracer); }};
    } catch (const std::system_error&) {
        threaded_ = workers_[0].thread.joinable();  // aucun fil : rendu sur-le-champ
    }
}

void RenderThread::set_threaded(bool threaded) {
    finish();
    threaded_ = threaded;
    if (!threaded) stop();
}

void RenderThread::start(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers,
                         const Vram& vram) {
    finish();
    const Source source{ram.revision, vram.mapping_revision(), display_control, registers.words};
    if (source_ == source) return;
    source_ = source;
    ++image_;
    if (threaded_ && !workers_[0].thread.joinable()) create_workers();
    if (!threaded_) return renderer_.render(ram, display_control, registers, vram);
    {
        const std::lock_guard lock{mutex_};
        ram_ = &ram;
        vram_ = &vram;
        display_control_ = display_control;
        registers_ = registers;
        ready_.store(0, std::memory_order_relaxed);
        pending_ = to_begin_ = true;
        traced_.fill(false);
        finished_ = 0;
    }
    busy_ = true;
    wake_.notify_one();
}

// Jusqu'à `rows` lignes finies ; le rendu entier attendu, l'exception du fil
// est relancée ici.
void RenderThread::wait(unsigned rows) {
    std::unique_lock lock{mutex_};
    done_.wait(lock, [&] { return !pending_ || ready_.load(std::memory_order_relaxed) >= rows; });
    if (rows < Renderer::height && ready_.load(std::memory_order_relaxed) >= rows) return;
    busy_ = false;
    if (!error_) return;
    forget();
    std::rethrow_exception(std::exchange(error_, nullptr));
}

// Travaille hors du verrou ; une exception est gardée pour `wait`.
template <typename Work>
void RenderThread::unlocked(std::unique_lock<std::mutex>& lock, Work work) {
    ++active_;
    lock.unlock();
    std::exception_ptr error;
    try {
        work();
    } catch (...) {
        error = std::current_exception();
    }
    lock.lock();
    --active_;
    if (error) error_ = error;
}

// Finit et livre les lignes des bandes tracées qui suivent les lignes déjà
// finies. Un autre fil s'en charge peut-être : il verra aussi cette bande.
void RenderThread::finish_bands(std::unique_lock<std::mutex>& lock) {
    while (!finishing_ && !error_ && finished_ < bands && traced_[finished_]) {
        auto end = finished_;
        while (end < bands && traced_[end]) ++end;
        finishing_ = true;
        unsigned rows = 0;
        unlocked(lock, [&] { rows = renderer_.finish(end * band_rows); });
        finishing_ = false;
        finished_ = end;
        if (error_ || end == bands) return;
        // Sous le verrou : une attente qui vient de lire `ready_` ne manque pas le réveil.
        ready_.store(rows, std::memory_order_release);
        done_.notify_all();
    }
}

void RenderThread::run(Renderer::Tracer& tracer) {
    std::unique_lock lock{mutex_};
    for (;;) {
        wake_.wait(lock, [&] { return to_begin_ || next_band_ < bands || stopping_; });
        if (stopping_) return;
        if (to_begin_) {
            to_begin_ = false;
            unlocked(lock, [&] { renderer_.begin(*ram_, display_control_, registers_, *vram_); });
            next_band_ = 0;
            wake_.notify_all();
        } else {
            const auto band = next_band_++;
            unlocked(lock, [&] { renderer_.trace(tracer, band * band_rows, (band + 1) * band_rows); });
            traced_[band] = true;
            finish_bands(lock);
        }
        if (error_) next_band_ = bands;  // le reste de l'image est abandonné
        if (active_ != 0 || (!error_ && finished_ < bands)) continue;
        ready_.store(Renderer::height, std::memory_order_release);
        pending_ = false;
        done_.notify_all();
    }
}

} // namespace ravenemu::nds
