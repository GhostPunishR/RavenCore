#include "ppu/raster/drawing_threads.hpp"

#include <algorithm>
#include <system_error>
#include <utility>

namespace ravenemu::n3ds {

namespace {

// En dessous, réveiller les fils coûte plus que peindre seul.
constexpr std::uint64_t shared_work = 4096;
// À partir de là, mieux vaut leur donner un petit lot que de les laisser attendre.
constexpr std::uint64_t early_work = 2 * shared_work;

} // namespace

unsigned DrawingThreads::suitable_helpers() noexcept { return std::min(std::thread::hardware_concurrency() / 2U, most_helpers); }

DrawingThreads::DrawingThreads(PhysicalMemory& memory, unsigned helpers) : memory_(memory), wanted_(std::min(helpers, most_helpers)) {
    painters_.push_back(std::make_unique<Painter>(memory));
}

DrawingThreads::~DrawingThreads() {
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_all();
    for (auto& thread : threads_) thread.join();
}

void DrawingThreads::start(unsigned helpers) {
    for (unsigned number = 0; number < helpers; ++number) {
        auto& painter = *painters_.emplace_back(std::make_unique<Painter>(memory_));
        try {
            threads_.emplace_back([this, &painter] { help(painter); });
        } catch (const std::system_error&) {
            return;  // l'hôte n'en donne pas plus : la machine peint avec ceux qu'elle a
        }
    }
}

void DrawingThreads::help(Painter& painter) {
    std::uint64_t seen = 0;
    std::unique_lock lock{mutex_};
    for (;;) {
        wake_.wait(lock, [&] { return stopping_ || (open_ != nullptr && number_ != seen); });
        if (stopping_) return;
        seen = number_;
        const auto& batch = *open_;
        ++working_;
        lock.unlock();
        paint(batch, painter);
        lock.lock();
        if (--working_ == 0) done_.notify_one();
    }
}

void DrawingThreads::paint(const DrawingBatch& batch, Painter& painter) {
    painter.use_textures(batch.texture_age);
    const auto last = batch.last_band();
    for (auto band = next_band_.fetch_add(1, std::memory_order_relaxed); band < last; band = next_band_.fetch_add(1, std::memory_order_relaxed)) {
        batch.paint_band(band, painter);
        unpainted_.fetch_sub(1, std::memory_order_relaxed);
    }
}

bool DrawingThreads::ready() const noexcept {
    return (wanted_ != 0 || !threads_.empty()) && batches_[filled_].work() >= early_work && unpainted_.load(std::memory_order_relaxed) == 0;
}

void DrawingThreads::submit() {
    auto& batch = batches_[filled_];
    complete();
    if (!batch.empty()) {
        next_band_.store(batch.first_band(), std::memory_order_relaxed);
        unpainted_.store(batch.last_band() - batch.first_band(), std::memory_order_relaxed);
        shared_ = &batch;
        filled_ ^= 1U;
        if (batch.work() < shared_work) return complete();
        if (wanted_ != 0) start(std::exchange(wanted_, 0));
        {
            const std::lock_guard lock{mutex_};
            open_ = &batch;
            ++number_;
        }
        wake_.notify_all();
        return;
    }
    batch.clear();
}

// La machine peint avec les autres, puis attend ceux qui terminent leur bande.
void DrawingThreads::complete() {
    if (shared_ == nullptr) return;
    paint(*shared_, *painters_.front());
    {
        std::unique_lock lock{mutex_};
        open_ = nullptr;
        done_.wait(lock, [this] { return working_ == 0; });
    }
    shared_->clear();
    shared_ = nullptr;
}

void DrawingThreads::finish() {
    submit();
    complete();
}

void DrawingThreads::paint_now(const DrawingSettings& settings, const PreparedTriangle& triangle, std::uint32_t texture_age) {
    auto& painter = *painters_.front();
    painter.use_textures(texture_age);
    painter.paint(settings, triangle, triangle.begin, triangle.end);
}

} // namespace ravenemu::n3ds
