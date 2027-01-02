#pragma once

#include "cpu/processor.hpp"
#include "kernel/clock.hpp"
#include "kernel/handle_table.hpp"
#include "kernel/process_memory.hpp"
#include "kernel/synchronization.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Noyau de la 3DS, pris par l'hôte : un seul programme, ses fils répartis sur deux
// processeurs, ses objets et ses appels système. Écrit d'après GBATEK et les
// en-têtes publics de libctru ; aucun code de Nintendo ni d'un émulateur.
namespace ravenemu::n3ds {

class Service;

class Kernel final : private SystemCallHandler {
public:
    using Log = std::function<void(std::string_view)>;
    // Port nommé auquel le programme se connecte, ou nullptr.
    using Ports = std::function<std::shared_ptr<Service>(std::string_view name)>;

    explicit Kernel(PhysicalMemory& physical);
    // Recompile le programme si l'hôte le permet, ce qui est le cas au départ, ou
    // l'interprète. Rend ce qui est fait.
    bool recompile(bool wanted);
    ~Kernel() override;

    // Charge le programme et crée son fil principal.
    void start(const Program& program);
    // Exécute jusqu'à cet instant. Une faute du programme lève ProgramStopped.
    void run_until(Ticks time);
    // Instant présent, à l'instruction près pendant un appel système.
    [[nodiscard]] Ticks now() const noexcept;
    // Le programme a fini, de lui-même.
    [[nodiscard]] bool finished() const noexcept { return finished_; }
    void finish() noexcept;

    // Fils
    std::shared_ptr<Thread> create_thread(std::uint32_t entry, std::uint32_t argument, std::uint32_t stack,
                                          std::uint32_t priority, unsigned processor);
    void exit_thread();
    [[nodiscard]] std::size_t thread_count() const noexcept { return threads_.size(); }
    [[nodiscard]] Thread& current() noexcept { return *running_; }
    [[nodiscard]] std::shared_ptr<Thread> current_thread() const;
    // Ce que désigne une poignée du programme, dont celles de son fil et de lui-même.
    [[nodiscard]] std::shared_ptr<Object> object(Handle handle) const;
    void sleep(std::int64_t nanoseconds);
    void set_priority(Thread& thread, std::uint32_t priority);

    // Attente. Le fil en cours obtient l'objet, ou s'endort ; son résultat est
    // alors écrit à son réveil.
    void wait(std::vector<std::shared_ptr<WaitObject>> objects, bool all, std::int64_t nanoseconds, bool wants_index);
    // Un objet est devenu disponible : réveille les fils qui peuvent l'obtenir.
    void notify(WaitObject& object);
    void signal(Event& event);
    void set_timer(const std::shared_ptr<Timer>& timer, std::int64_t initial, std::int64_t interval);
    Result release_mutex(Mutex& mutex);

    // Attente d'un signal sur une adresse.
    void arbitrate_wait(std::uint32_t address, std::int64_t nanoseconds);
    void arbitrate_signal(std::uint32_t address, std::int32_t count);

    // Entre deux appels à run_until.
    template <class Archive>
    void serialize(Archive& archive) {
        if constexpr (!Archive::loading) store_loaded();
        archive(time_, next_order_, next_thread_id_, finished_, local_storage_pages_);
        archive.require(local_storage_pages_ <= (AddressSpace::end - local_storage_begin) / page_size);
        archive.dynamic(free_local_storage_, std::size_t{local_storage_pages_} * (page_size / local_storage_size));
        for (const auto address : free_local_storage_) archive.require(owns_local_storage(address));
        archive.objects(threads_, largest_thread_count);
        auto timers = living_timers();
        archive.objects(timers, HandleTable::capacity + largest_thread_count * Thread::largest_wait);
        if constexpr (Archive::loading) timers_.assign(timers.begin(), timers.end());
        archive(handles, memory);
    }
    // Les mutex que tiennent les fils, une fois tous les objets relus.
    template <class Archive>
    void serialize_owners(Archive& archive) {
        for (const auto& thread : threads_) {
            archive.require(thread->status != Thread::Status::finished && std::ranges::count(threads_, thread) == 1);
            archive.require(owns_local_storage(thread->local_storage));
            auto count = static_cast<std::uint32_t>(thread->mutexes.size());
            archive(count);
            for (std::uint32_t index = 0; index < count; ++index) {
                Mutex* mutex = nullptr;
                if constexpr (!Archive::loading) mutex = thread->mutexes[index];
                archive.link(mutex);
                if constexpr (Archive::loading) {
                    archive.require(mutex->owner == nullptr);
                    mutex->owner = thread.get();
                    thread->mutexes.push_back(mutex);
                }
            }
        }
    }

    void log(std::string_view message) const {
        if (logger) logger(message);
    }

    HandleTable handles;
    ProcessMemory memory;
    Ports ports;
    Log logger;

private:
    static constexpr std::size_t processor_count = Thread::processor_count;
    static constexpr std::size_t largest_thread_count = 0x1000;  // d'un état : le programme en a bien moins
    static constexpr std::uint32_t slice = 20'000;  // 75 µs : l'avance d'un processeur sur l'autre
    static constexpr std::uint32_t local_storage_size = 0x200;

    void system_call(Processor& processor, std::uint32_t number) override;

    [[nodiscard]] Thread* pick(std::size_t processor) const noexcept;
    std::uint32_t run_processor(std::size_t index, std::uint32_t cycles);
    void leave(std::size_t index);
    [[nodiscard]] Ticks next_deadline() const noexcept;
    void wake_expired();
    void make_ready(Thread& thread);
    void block(Thread::Status status, std::int64_t nanoseconds);
    // Met fin à l'attente d'un fil : résultat, puis indice s'il le demande.
    void resume(Thread& thread, Result result, std::uint32_t index);
    bool try_acquire(Thread& thread);
    void update_priority(Thread& thread);
    void update_owners(const std::vector<std::shared_ptr<WaitObject>>& objects);
    std::uint32_t allocate_local_storage();
    [[nodiscard]] bool owns_local_storage(std::uint32_t address) const noexcept {
        return address % local_storage_size == 0 && address - local_storage_begin < local_storage_pages_ * page_size;
    }
    // Met à jour le contexte des fils présents sur les processeurs.
    void store_loaded() const noexcept;
    [[nodiscard]] std::vector<std::shared_ptr<Timer>> living_timers() const;
    void reschedule() noexcept;

    AddressSpace space_;
    std::unique_ptr<recompiler::Recompiler> recompiler_;
    std::array<std::unique_ptr<Processor>, processor_count> processors_;
    std::array<std::shared_ptr<Thread>, processor_count> loaded_;  // fil présent sur chaque processeur
    std::vector<std::shared_ptr<Thread>> threads_;                 // non terminés
    std::vector<std::weak_ptr<Timer>> timers_;
    std::vector<std::uint32_t> free_local_storage_;
    std::uint32_t local_storage_pages_{};
    Thread* running_{};
    Processor* active_{};
    Ticks time_{};
    std::uint32_t used_{};  // dans la tranche en cours, par le processeur en cours
    std::uint64_t next_order_{};
    std::uint32_t next_thread_id_{1};
    bool finished_{};
};

} // namespace ravenemu::n3ds
