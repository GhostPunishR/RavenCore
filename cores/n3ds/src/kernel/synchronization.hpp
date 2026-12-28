#pragma once

#include "kernel/thread.hpp"

#include <algorithm>
#include <cstdint>

// Objets de synchronisation : événement, mutex, sémaphore et minuterie.
namespace ravenemu::n3ds {

// Ce que devient un signal une fois reçu.
enum class Reset : std::uint8_t {
    one_shot,  // réveille un fil, puis s'efface
    sticky,    // reste jusqu'à ce que le programme l'efface
    pulse,     // réveille les fils en attente, puis s'efface aussitôt
};

class Event : public WaitObject {
public:
    explicit Event(Reset event_reset) noexcept : reset(event_reset) {}
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override {
        static_cast<void>(thread);
        return signaled;
    }
    void acquire(Thread& thread) override {
        static_cast<void>(thread);
        if (reset == Reset::one_shot) signaled = false;
    }
    template <class Archive>
    void serialize(Archive& archive) {
        archive.choice(reset, Reset::pulse);
        archive(signaled);
    }

    Reset reset;
    bool signaled{};
};

class Timer final : public Event {
public:
    using Event::Event;
    template <class Archive>
    void serialize(Archive& archive) {
        Event::serialize(archive);
        archive(deadline, interval);
    }
    Ticks deadline{never};
    Ticks interval{};  // 0 : ne sonne qu'une fois
};

class Mutex final : public WaitObject {
public:
    ~Mutex() override {
        if (owner != nullptr) std::erase(owner->mutexes, this);
    }
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override { return owner == nullptr || owner == &thread; }
    void acquire(Thread& thread) override {
        if (count++ == 0) {
            owner = &thread;
            thread.mutexes.push_back(this);
        }
    }
    // Rend vrai quand le mutex redevient libre.
    bool release() noexcept {
        if (--count != 0) return false;
        std::erase(owner->mutexes, this);
        owner = nullptr;
        return true;
    }
    // Son propriétaire se relit avec les fils (Kernel::serialize_owners).
    template <class Archive>
    void serialize(Archive& archive) { archive(count); }

    Thread* owner{};
    std::uint32_t count{};
};

class Semaphore final : public WaitObject {
public:
    Semaphore(std::int32_t initial, std::int32_t largest) noexcept : available(initial), maximum(largest) {}
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override {
        static_cast<void>(thread);
        return available > 0;
    }
    void acquire(Thread& thread) override {
        static_cast<void>(thread);
        --available;
    }
    template <class Archive>
    void serialize(Archive& archive) { archive(available, maximum); }

    std::int32_t available;
    std::int32_t maximum;
};

// Arbitre d'adresses : le noyau ne garde rien, les fils portent leur attente.
class AddressArbiter final : public Object {};

} // namespace ravenemu::n3ds
