#include "kernel/kernel.hpp"

#include "kernel/system_calls.hpp"

#include <algorithm>
#include <cstdio>
#include <tuple>
#include <utility>

namespace ravenemu::n3ds {

namespace {

// Réglages de la VFP d'un fil neuf : dénormalisés ramenés à zéro, NaN par défaut,
// arrondi vers zéro.
constexpr std::uint32_t initial_float_control = FloatUnit::flush_to_zero | FloatUnit::default_nan | 3U << 22U;

std::string describe_stop(const std::string& reason, const Thread& thread, std::uint32_t address) {
    std::array<char, 96> place{};
    std::snprintf(place.data(), place.size(), " (fil %u, instruction 0x%08x)", static_cast<unsigned>(thread.id),
                  static_cast<unsigned>(address));
    return "Le programme 3DS s'est arrêté : " + reason + place.data();
}

} // namespace

Kernel::Kernel(PhysicalMemory& physical) : memory(physical, space_) {
    for (auto& processor : processors_) processor = std::make_unique<Processor>(space_, static_cast<SystemCallHandler&>(*this));
    recompile(true);
}

bool Kernel::recompile(bool wanted) {
    recompiler_ = wanted ? recompiler::Recompiler::create(memory, processors_[0]->layout()) : nullptr;
    for (auto& processor : processors_) processor->recompile_with(recompiler_.get());
    return recompiler_ != nullptr;
}

Kernel::~Kernel() {
    // Un fil peut attendre un objet qui le tient lui-même.
    for (const auto& thread : threads_) thread->waits_for.clear();
}

void Kernel::start(const Program& program) {
    memory.load(program);
    create_thread(program.code.address, 0, heap_end, program.priority, 0);
}

// --- Temps et processeurs ---

Ticks Kernel::now() const noexcept { return time_ + used_ + (active_ != nullptr ? active_->executed() : 0U); }

void Kernel::finish() noexcept {
    finished_ = true;
    reschedule();
}

void Kernel::reschedule() noexcept {
    if (active_ != nullptr) active_->stop();
}

Thread* Kernel::pick(std::size_t processor) const noexcept {
    Thread* best = nullptr;
    for (const auto& thread : threads_)
        if (thread->status == Thread::Status::ready && thread->processor == processor &&
            (best == nullptr || std::tie(thread->priority, thread->order) < std::tie(best->priority, best->order)))
            best = thread.get();
    return best;
}

void Kernel::run_until(Ticks time) {
    while (time_ < time && !finished_) {
        wake_expired();
        const auto limit = std::min(time, next_deadline());
        const auto cycles = static_cast<std::uint32_t>(std::min<Ticks>(limit - time_, slice));
        std::uint32_t longest = 0;
        for (std::size_t index = 0; index < processor_count; ++index) longest = std::max(longest, run_processor(index, cycles));
        // Personne n'est prêt : tout le monde dort jusqu'à la prochaine échéance.
        time_ += longest != 0 ? longest : limit - time_;
    }
    if (finished_) time_ = std::max(time_, time);
}

// Exécute les fils d'un processeur pendant au plus `cycles`. Rend les cycles passés,
// moins si plus aucun n'est prêt.
std::uint32_t Kernel::run_processor(std::size_t index, std::uint32_t cycles) {
    auto& processor = *processors_[index];
    used_ = 0;
    while (used_ < cycles && !finished_) {
        auto* thread = pick(index);
        if (thread == nullptr) break;
        if (loaded_[index].get() != thread) {
            leave(index);
            loaded_[index] = *std::ranges::find(threads_, thread, &std::shared_ptr<Thread>::get);
            processor.load(*thread);
        }
        running_ = thread;
        active_ = &processor;
        try {
            const auto executed = processor.run(cycles - used_);
            active_ = nullptr;
            used_ += executed;
        } catch (const std::runtime_error& error) {
            active_ = nullptr;
            throw ProgramStopped(describe_stop(error.what(), *thread, processor.instruction_address()));
        }
        // Un fil qui attend doit avoir son contexte à jour : son réveil y écrit.
        if (thread->status != Thread::Status::ready) leave(index);
    }
    return std::exchange(used_, 0);
}

void Kernel::leave(std::size_t index) {
    if (loaded_[index]) processors_[index]->store(*loaded_[index]);
    loaded_[index].reset();
}

void Kernel::store_loaded() const noexcept {
    for (std::size_t index = 0; index < processor_count; ++index)
        if (loaded_[index]) processors_[index]->store(*loaded_[index]);
}

std::vector<std::shared_ptr<Timer>> Kernel::living_timers() const {
    std::vector<std::shared_ptr<Timer>> timers;
    for (const auto& entry : timers_)
        if (auto timer = entry.lock()) timers.push_back(std::move(timer));
    return timers;
}

Ticks Kernel::next_deadline() const noexcept {
    auto earliest = never;
    for (const auto& thread : threads_) earliest = std::min(earliest, thread->deadline);
    for (const auto& entry : timers_)
        if (const auto timer = entry.lock()) earliest = std::min(earliest, timer->deadline);
    return earliest;
}

void Kernel::wake_expired() {
    std::erase_if(timers_, [](const auto& entry) { return entry.expired(); });
    for (std::size_t index = 0; index < timers_.size(); ++index) {
        const auto timer = timers_[index].lock();
        if (!timer || timer->deadline > time_) continue;
        timer->deadline = timer->interval != 0 ? std::max(after(timer->deadline, timer->interval), time_ + 1U) : never;
        signal(*timer);
    }
    for (std::size_t index = 0; index < threads_.size(); ++index) {
        auto& thread = *threads_[index];
        if (thread.deadline > time_) continue;
        if (thread.status == Thread::Status::sleeping) make_ready(thread);
        else resume(thread, result::timeout, ~0U);
    }
}

// --- Fils ---

std::uint32_t Kernel::allocate_local_storage() {
    if (free_local_storage_.empty()) {
        const auto address = local_storage_begin + local_storage_pages_++ * page_size;
        memory.map_system(address, memory.allocate_system(page_size), page_size, PageState::locked, Access::read_write);
        for (auto offset = page_size; offset != 0; offset -= local_storage_size)
            free_local_storage_.push_back(address + offset - local_storage_size);
    }
    const auto address = free_local_storage_.back();
    free_local_storage_.pop_back();
    const std::array<std::uint8_t, local_storage_size> zeroes{};
    space_.write_bytes(address, zeroes);
    return address;
}

std::shared_ptr<Thread> Kernel::create_thread(std::uint32_t entry, std::uint32_t argument, std::uint32_t stack,
                                              std::uint32_t priority, unsigned processor) {
    auto thread = std::make_shared<Thread>(next_thread_id_++, processor, priority);
    auto& regs = thread->registers;
    regs.switch_mode(arm::mode::user);
    regs.irq_disabled = regs.fiq_disabled = false;
    regs.thumb = (entry & 1U) != 0;
    regs.r[0] = argument;
    regs.r[13] = stack & ~7U;
    thread->pc = entry & ~1U;
    thread->floats.set_control(initial_float_control);
    thread->local_storage = allocate_local_storage();
    threads_.push_back(thread);
    make_ready(*thread);
    return thread;
}

std::shared_ptr<Thread> Kernel::current_thread() const {
    const auto found = std::ranges::find(threads_, running_, &std::shared_ptr<Thread>::get);
    return found == threads_.end() ? nullptr : *found;
}

std::shared_ptr<Object> Kernel::object(Handle handle) const {
    if (handle == current_thread_handle) return current_thread();
    if (handle == current_process_handle) return std::make_shared<Process>();
    return handles.find(handle);
}

void Kernel::exit_thread() {
    const auto thread = current_thread();
    thread->status = Thread::Status::finished;
    while (!thread->mutexes.empty()) {
        auto& mutex = *thread->mutexes.back();
        mutex.count = 1;
        mutex.release();
        notify(mutex);
    }
    free_local_storage_.push_back(thread->local_storage);
    std::erase(threads_, thread);
    notify(*thread);
    if (threads_.empty()) finish();
    reschedule();
}

void Kernel::make_ready(Thread& thread) {
    thread.status = Thread::Status::ready;
    thread.deadline = never;
    thread.order = ++next_order_;
    reschedule();
}

void Kernel::block(Thread::Status status, std::int64_t nanoseconds) {
    running_->status = status;
    running_->deadline = after(now(), duration(nanoseconds));
    running_->order = ++next_order_;
    reschedule();
}

void Kernel::sleep(std::int64_t nanoseconds) {
    // Zéro : laisse la place aux fils de même priorité.
    if (nanoseconds == 0) make_ready(*running_);
    else block(Thread::Status::sleeping, nanoseconds);
}

// --- Attente ---

bool Kernel::try_acquire(Thread& thread) {
    const auto& objects = thread.waits_for;
    const auto available = [&thread](const auto& object) { return object->ready(thread); };
    const auto first = std::ranges::find_if(objects, available);
    if (thread.waits_for_all ? !std::ranges::all_of(objects, available) : first == objects.end()) return false;
    if (thread.waits_for_all)
        for (const auto& object : objects) object->acquire(thread);
    else (*first)->acquire(thread);
    // L'indice n'a de sens que pour l'attente d'un seul objet parmi plusieurs.
    const auto index = thread.waits_for_all ? 0 : static_cast<std::uint32_t>(first - objects.begin());
    resume(thread, result::success, index);
    return true;
}

void Kernel::resume(Thread& thread, Result result, std::uint32_t index) {
    // Le fil en cours a encore ses registres sur le processeur.
    auto& regs = &thread == running_ && active_ != nullptr ? active_->registers() : thread.registers;
    regs.r[0] = result;
    if (std::exchange(thread.wants_index, false)) regs.r[1] = index;
    const auto objects = std::exchange(thread.waits_for, {});
    if (thread.status != Thread::Status::ready) make_ready(thread);
    update_owners(objects);
    update_priority(thread);
}

void Kernel::wait(std::vector<std::shared_ptr<WaitObject>> objects, bool all, std::int64_t nanoseconds, bool wants_index) {
    auto& thread = *running_;
    thread.waits_for = std::move(objects);
    thread.waits_for_all = all;
    thread.wants_index = wants_index;
    if (try_acquire(thread)) return;
    if (nanoseconds == 0) {
        resume(thread, result::timeout, ~0U);
        return;
    }
    block(Thread::Status::waiting, nanoseconds);
    update_owners(thread.waits_for);
}

void Kernel::notify(WaitObject& object) {
    std::vector<std::shared_ptr<Thread>> waiting;
    for (const auto& thread : threads_)
        if (thread->status == Thread::Status::waiting &&
            std::ranges::any_of(thread->waits_for, [&object](const auto& wanted) { return wanted.get() == &object; }))
            waiting.push_back(thread);
    std::ranges::sort(waiting, [](const auto& left, const auto& right) {
        return std::tie(left->priority, left->order) < std::tie(right->priority, right->order);
    });
    for (const auto& thread : waiting) try_acquire(*thread);
}

void Kernel::signal(Event& event) {
    event.signaled = true;
    notify(event);
    if (event.reset == Reset::pulse) event.signaled = false;
}

void Kernel::set_timer(const std::shared_ptr<Timer>& timer, std::int64_t initial, std::int64_t interval) {
    timer->signaled = false;
    timer->interval = interval > 0 ? std::max<Ticks>(duration(interval), 1) : 0;
    timer->deadline = after(now(), duration(initial));
    if (std::ranges::none_of(timers_, [&timer](const auto& entry) { return entry.lock() == timer; })) timers_.push_back(timer);
    if (initial == 0) {
        timer->deadline = timer->interval != 0 ? after(now(), timer->interval) : never;
        signal(*timer);
    }
}

Result Kernel::release_mutex(Mutex& mutex) {
    if (mutex.owner != running_) return result::not_mutex_owner;
    if (mutex.release()) {
        notify(mutex);
        update_priority(*running_);
        reschedule();
    }
    return result::success;
}

// --- Priorités : un fil qui tient un mutex hérite de l'urgence de ceux qui l'attendent. ---

void Kernel::set_priority(Thread& thread, std::uint32_t priority) {
    thread.nominal_priority = priority;
    update_priority(thread);
    reschedule();
}

void Kernel::update_priority(Thread& thread) {
    auto priority = thread.nominal_priority;
    for (const auto* mutex : thread.mutexes)
        for (const auto& other : threads_)
            if (other->status == Thread::Status::waiting &&
                std::ranges::any_of(other->waits_for, [mutex](const auto& wanted) { return wanted.get() == mutex; }))
                priority = std::min(priority, other->priority);
    if (priority == thread.priority) return;
    thread.priority = priority;
    update_owners(thread.waits_for);
}

void Kernel::update_owners(const std::vector<std::shared_ptr<WaitObject>>& objects) {
    for (const auto& object : objects)
        if (const auto* mutex = dynamic_cast<const Mutex*>(object.get()); mutex != nullptr && mutex->owner != nullptr)
            update_priority(*mutex->owner);
}

// --- Arbitre d'adresses ---

void Kernel::arbitrate_wait(std::uint32_t address, std::int64_t nanoseconds) {
    if (nanoseconds == 0) {
        active_->registers().r[0] = result::timeout;
        return;
    }
    running_->arbitrated_address = address;
    block(Thread::Status::arbitrated, nanoseconds);
}

void Kernel::arbitrate_signal(std::uint32_t address, std::int32_t count) {
    // Un nombre négatif réveille tous les fils.
    for (; count != 0; --count) {
        Thread* best = nullptr;
        for (const auto& thread : threads_)
            if (thread->status == Thread::Status::arbitrated && thread->arbitrated_address == address &&
                (best == nullptr || std::tie(thread->priority, thread->order) < std::tie(best->priority, best->order)))
                best = thread.get();
        if (best == nullptr) return;
        resume(*best, result::success, 0);
    }
}

void Kernel::system_call(Processor& processor, std::uint32_t number) { SystemCalls{*this, processor.registers()}.run(number); }

} // namespace ravenemu::n3ds
