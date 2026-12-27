#include "ppu/drawing_threads.hpp"

#include <algorithm>
#include <system_error>

namespace ravenemu::n64 {

// Avec la machine, l'affichage et le son, deux fils de tracé en demandent
// quatre au processeur de l'hôte.
unsigned DrawingThreads::suitable_count() noexcept { return std::thread::hardware_concurrency() >= 4 ? 2 : 1; }

void DrawingThreads::start() noexcept {
    restart();
    count_ = wanted_; // lu par les fils : fixé avant eux
    for (unsigned index = 0; index < count_; ++index) {
        try {
            painters_[index].thread = std::thread{[this, index] { run(index); }};
        } catch (const std::system_error&) {
            stop();
            wanted_ = index == 0 ? 0 : 1;
            if (index != 0) start();
            return;
        }
    }
}

void DrawingThreads::stop() noexcept {
    if (count_ == 0) return;
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_all();
    for (Painter& painter : painters_) {
        if (painter.thread.joinable()) painter.thread.join();
        painter.finished.store(pushed_, std::memory_order_relaxed); // un fil absent n'est jamais en retard
    }
    stopping_ = false;
    count_ = 0;
}

void DrawingThreads::set_count(unsigned count) noexcept {
    finish();
    stop();
    wanted_ = std::min(count, most);
}

DrawingRank DrawingThreads::finished() const noexcept {
    DrawingRank rank = none;
    for (unsigned index = 0; index < count_; ++index) rank = std::min(rank, painters_[index].finished.load());
    return count_ == 0 ? pushed_ : rank;
}

DrawingRank DrawingThreads::push(CommandWords command, DrawingOrder order) noexcept {
    if (count_ != wanted_) start();
    if (count_ == 0) {
        commands_.execute(command, Rows::all);
        return pushed_; // rien à attendre
    }
    const DrawingRank rank = pushed_ + command.size();
    if (rank > finished() + capacity) wait_for(rank - capacity);
    const std::uint64_t marks = (order.meeting ? meeting_mark : 0U) | (order.alone ? alone_mark : 0U);
    words_[pushed_++ % capacity] = (command[0] & ~(meeting_mark | alone_mark)) | marks;
    for (const std::uint64_t word : command.subspan(1)) words_[pushed_++ % capacity] = word;
    if (pushed_ - published_.load(std::memory_order_relaxed) >= published_together) publish();
    return pushed_;
}

// Celui qui prévient et celui qui attend écrivent chacun un mot puis lisent
// celui de l'autre (`published_` et `idle` ici, `finished` et les rangs
// attendus plus bas) : dans l'ordre séquentiel, l'un des deux au moins voit
// l'autre, et nul ne s'endort pendant qu'on l'attend.
void DrawingThreads::publish() noexcept {
    if (published_.load(std::memory_order_relaxed) == pushed_) return;
    published_.store(pushed_);
    if (std::ranges::none_of(painters_, [](const Painter& painter) { return painter.idle.load(); })) return;
    { const std::lock_guard lock{mutex_}; }
    wake_.notify_all();
}

DrawingRank DrawingThreads::wait_for(DrawingRank rank) noexcept {
    DrawingRank reached = finished();
    if (reached >= rank) return reached;
    publish();
    std::unique_lock lock{mutex_};
    for (Painter& painter : painters_) painter.awaited_by_machine.store(rank);
    done_.wait(lock, [&] { return (reached = finished()) >= rank; });
    for (Painter& painter : painters_) painter.awaited_by_machine.store(none, std::memory_order_relaxed);
    return reached;
}

// Tout ce que l'autre fil a tracé avant ce rang est fini.
void DrawingThreads::meet(Painter& other, DrawingRank rank) noexcept {
    if (other.finished.load(std::memory_order_acquire) >= rank) return;
    std::unique_lock lock{mutex_};
    other.awaited_by_painter.store(rank);
    done_.wait(lock, [&] { return other.finished.load() >= rank; });
    other.awaited_by_painter.store(none, std::memory_order_relaxed);
}

void DrawingThreads::execute_next(unsigned index, DrawingRank rank) noexcept {
    std::array<std::uint64_t, longest_command> words;
    const std::uint64_t first = words_[rank % capacity];
    words[0] = first & ~(meeting_mark | alone_mark);
    const std::size_t length = command_length(words[0]);
    for (std::size_t at = 1; at < length; ++at) words[at] = words_[(rank + at) % capacity];
    const CommandWords command = CommandWords{words}.first(length);

    CommandProcessor& commands = index == 0 ? commands_ : second_;
    if (count_ == 1) {
        commands.execute(command, Rows::all);
    } else {
        if ((first & meeting_mark) != 0) meet(painters_[1U - index], rank);
        if ((first & alone_mark) == 0) commands.execute(command, index == 0 ? Rows::even : Rows::odd);
        else commands.execute(command, index == 0 ? Rows::all : Rows::none);
    }

    Painter& painter = painters_[index];
    const DrawingRank end = rank + length;
    painter.finished.store(end);
    if (painter.awaited_by_machine.load() <= end || painter.awaited_by_painter.load() <= end) {
        { const std::lock_guard lock{mutex_}; }
        done_.notify_all();
    }
}

void DrawingThreads::run(unsigned index) noexcept {
    Painter& painter = painters_[index];
    DrawingRank rank = painter.finished.load(std::memory_order_relaxed);
    for (;;) {
        for (const DrawingRank end = published_.load(std::memory_order_acquire); rank < end;
             rank = painter.finished.load(std::memory_order_relaxed)) {
            execute_next(index, rank);
        }
        std::unique_lock lock{mutex_};
        painter.idle.store(true);
        wake_.wait(lock, [&] { return published_.load() != rank || stopping_; });
        painter.idle.store(false, std::memory_order_relaxed);
        // Pas avant d'avoir tout exécuté : l'autre fil peut encore l'attendre.
        if (stopping_ && published_.load() == rank) return;
    }
}

} // namespace ravenemu::n64
