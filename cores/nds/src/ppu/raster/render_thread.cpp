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
    if (!worker_.joinable()) return;
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_one();
    worker_.join();
    stopping_ = false;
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
    if (threaded_ && !worker_.joinable()) {
        try {
            worker_ = std::thread{[this] { run(); }};
        } catch (const std::system_error&) {
            threaded_ = false;  // pas de fil : rendu sur-le-champ
        }
    }
    if (!threaded_) return renderer_.render(ram, display_control, registers, vram);
    {
        const std::lock_guard lock{mutex_};
        ram_ = &ram;
        vram_ = &vram;
        display_control_ = display_control;
        registers_ = registers;
        ready_.store(0, std::memory_order_relaxed);
        pending_ = true;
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

// Sous le verrou : une attente qui vient de lire `ready_` ne manque pas le
// réveil.
void RenderThread::publish(unsigned rows) {
    {
        const std::lock_guard lock{mutex_};
        ready_.store(rows, std::memory_order_release);
    }
    done_.notify_one();
}

void RenderThread::run() {
    std::unique_lock lock{mutex_};
    for (;;) {
        wake_.wait(lock, [&] { return pending_ || stopping_; });
        if (!pending_) return;
        lock.unlock();
        std::exception_ptr error;
        try {
            renderer_.begin(*ram_, display_control_, registers_, *vram_);
            for (unsigned end = band_rows, rows = 0; rows < Renderer::height; end += band_rows) {
                rows = renderer_.advance(end);
                if (rows < Renderer::height) publish(rows);
            }
        } catch (...) {
            error = std::current_exception();
        }
        lock.lock();
        error_ = error;
        ready_.store(Renderer::height, std::memory_order_release);
        pending_ = false;
        done_.notify_one();
    }
}

} // namespace ravenemu::nds
