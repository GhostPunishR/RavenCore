#include "ppu/drawing_thread.hpp"

#include <algorithm>
#include <system_error>

namespace ravenemu::n64 {

bool DrawingThread::start() noexcept {
    try {
        worker_ = std::thread{[this] { run(); }};
        return true;
    } catch (const std::system_error&) {
        return false;
    }
}

void DrawingThread::stop() noexcept {
    if (!worker_.joinable()) return;
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_one();
    worker_.join();
    stopping_ = false;
}

void DrawingThread::set_threaded(bool threaded) noexcept {
    finish();
    threaded_ = threaded;
    if (!threaded) stop();
}

DrawingRank DrawingThread::push(CommandWords command) noexcept {
    if (threaded_ && !worker_.joinable()) threaded_ = start();
    if (!threaded_) {
        commands_.execute(command);
        return pushed_; // rien à attendre
    }
    const DrawingRank rank = pushed_ + command.size();
    if (rank > finished_.load(std::memory_order_acquire) + capacity) wait_for(rank - capacity);
    for (const std::uint64_t word : command) words_[pushed_++ % capacity] = word;
    if (pushed_ - published_.load(std::memory_order_relaxed) >= published_together) publish();
    return pushed_;
}

// Les deux fils s'écrivent chacun un mot puis lisent celui de l'autre
// (`published_` et `idle_` ici, `finished_` et `awaited_` plus bas) : dans
// l'ordre séquentiel, l'un des deux au moins voit l'autre, et nul ne s'endort
// pendant qu'on l'attend.
void DrawingThread::publish() noexcept {
    if (published_.load(std::memory_order_relaxed) == pushed_) return;
    published_.store(pushed_);
    if (!idle_.load()) return;
    { const std::lock_guard lock{mutex_}; }
    wake_.notify_one();
}

DrawingRank DrawingThread::wait_for(DrawingRank rank) noexcept {
    DrawingRank finished = finished_.load(std::memory_order_acquire);
    if (finished >= rank) return finished;
    publish();
    std::unique_lock lock{mutex_};
    awaited_.store(rank);
    done_.wait(lock, [&] { return (finished = finished_.load()) >= rank; });
    awaited_.store(none, std::memory_order_relaxed);
    return finished;
}

void DrawingThread::execute_next(DrawingRank rank) noexcept {
    std::array<std::uint64_t, longest_command> command;
    command[0] = words_[rank % capacity];
    const std::size_t length = command_length(command[0]);
    for (std::size_t at = 1; at < length; ++at) command[at] = words_[(rank + at) % capacity];
    commands_.execute(CommandWords{command}.first(length));
    finished_.store(rank + length);
    if (awaited_.load() <= rank + length) {
        { const std::lock_guard lock{mutex_}; }
        done_.notify_one();
    }
}

void DrawingThread::run() noexcept {
    DrawingRank rank = finished_.load(std::memory_order_relaxed);
    for (;;) {
        for (const DrawingRank end = published_.load(std::memory_order_acquire); rank < end; rank = finished_.load(std::memory_order_relaxed)) {
            execute_next(rank);
        }
        std::unique_lock lock{mutex_};
        idle_.store(true);
        wake_.wait(lock, [&] { return published_.load() != rank || stopping_; });
        idle_.store(false, std::memory_order_relaxed);
        if (stopping_) return;
    }
}

} // namespace ravenemu::n64
