#include "ppu/line_thread.hpp"

#include <algorithm>
#include <system_error>

namespace ravenemu::nds {

LineThread::~LineThread() {
    finish();
    stop();
}

void LineThread::stop() {
    if (!worker_.joinable()) return;
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_one();
    worker_.join();
    stopping_ = false;
}

void LineThread::set_threaded(bool threaded) {
    finish();
    threaded_ = threaded;
    if (!threaded) stop();
}

void LineThread::push(bool main, unsigned line, const Engine2d::LineSource& source, Pixels out) {
    const Line entry{&source, out.data(), static_cast<std::uint8_t>(line), main};
    if (threaded_ && !worker_.joinable()) {
        try {
            worker_ = std::thread{[this] { run(); }};
        } catch (const std::system_error&) {
            threaded_ = false;  // pas de fil : lignes dessinées sur-le-champ
        }
    }
    if (!threaded_) return draw(entry);
    lines_[count_++] = entry;
    if (count_ % published_together == 0) {
        publish(count_);
        wake_.notify_one();
    }
}

void LineThread::publish(unsigned count) {
    const std::lock_guard lock{mutex_};
    published_ = count;
}

void LineThread::draw(const Line& line) const {
    std::array<std::uint16_t, Engine2d::width> layer3d;
    std::array<std::uint8_t, Engine2d::width> alpha3d;
    Engine2d engine{line.main, *line.source};
    const auto three_d = engine.shows_three_d();
    if (three_d) {
        render_thread_.wait_drawn(line.line);
        renderer_.line(line.line, layer3d, alpha3d);
    }
    std::array<std::uint16_t, Engine2d::width> colors;
    engine.compose_line(line.line, vram_, memory_, colors, three_d ? layer3d.data() : nullptr, three_d ? alpha3d.data() : nullptr);
    to_argb(colors, engine.master_brightness(), Pixels{line.out, Engine2d::width});
}

// Prend quelques lignes publiées et les dessine, hors du verrou.
void LineThread::draw_batch(std::unique_lock<std::mutex>& lock) {
    const auto first = taken_;
    taken_ = std::min(first + batch, published_);
    const auto end = taken_;
    lock.unlock();
    for (auto index = first; index < end; ++index) draw(lines_[index]);
    lock.lock();
    drawn_ += end - first;
}

void LineThread::finish_lines() {
    std::unique_lock lock{mutex_};
    published_ = count_;
    while (taken_ < published_) draw_batch(lock);
    done_.wait(lock, [&] { return drawn_ == published_; });
    count_ = published_ = taken_ = drawn_ = 0;
}

void LineThread::run() {
    std::unique_lock lock{mutex_};
    for (;;) {
        wake_.wait(lock, [&] { return taken_ < published_ || stopping_; });
        if (stopping_) return;
        draw_batch(lock);
        if (drawn_ == published_) done_.notify_one();
    }
}

} // namespace ravenemu::nds
