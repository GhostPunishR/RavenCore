#pragma once

#include "kernel/kernel.hpp"

#include "arm/registers.hpp"

#include <cstdint>
#include <memory>

// Appels système (SVC) du programme : lecture de ses registres, vérification des
// poignées et des adresses, puis appel du noyau. Numéros et registres d'après
// libctru (svc.h et svc.s).
namespace ravenemu::n3ds {

class SystemCalls {
public:
    SystemCalls(Kernel& kernel, arm::Registers& registers) noexcept : kernel_(kernel), r(registers.r) {}

    void run(std::uint32_t number);

private:
    // Mémoire
    void control_memory();
    void query_memory();
    void create_memory_block();
    void map_memory_block();
    void unmap_memory_block();

    // Fils
    void create_thread();
    void get_thread_priority();
    void set_thread_priority();
    void get_thread_id();
    void get_ideal_processor();

    // Synchronisation
    void create_mutex();
    void release_mutex();
    void create_semaphore();
    void release_semaphore();
    void create_event();
    void signal_event();
    void clear_event();
    void create_timer();
    void set_timer();
    void cancel_timer();
    void clear_timer();
    void arbitrate_address();
    void wait_one();
    void wait_many();

    // Poignées, sessions et renseignements
    void close_handle();
    void duplicate_handle();
    void connect_to_port();
    void send_request();
    void get_system_tick();
    void get_system_info();
    void get_process_info();
    void get_process_id();
    void get_resource_limit();
    void get_resource_values(bool limits);
    void stop_program();
    void print();
    void unsupported(std::uint32_t number);

    [[nodiscard]] std::shared_ptr<Object> object(Handle handle) const;
    // Objet du type voulu ; sinon, l'erreur « poignée invalide » est posée.
    template <class T>
    [[nodiscard]] std::shared_ptr<T> object_of(Handle handle) {
        auto found = std::dynamic_pointer_cast<T>(object(handle));
        if (!found) r[0] = result::invalid_handle;
        return found;
    }
    // Rend une poignée neuve vers l'objet, dans r1.
    void give(std::shared_ptr<Object> object);
    [[nodiscard]] std::int64_t nanoseconds(unsigned low, unsigned high) const noexcept {
        return static_cast<std::int64_t>(std::uint64_t{r[high]} << 32U | r[low]);
    }

    Kernel& kernel_;
    std::array<std::uint32_t, 16>& r;
};

} // namespace ravenemu::n3ds
