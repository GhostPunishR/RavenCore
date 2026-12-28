#include "kernel/thread.hpp"

#include "kernel/synchronization.hpp"

namespace ravenemu::n3ds {

Thread::~Thread() {
    for (auto* mutex : mutexes) mutex->owner = nullptr;
}

} // namespace ravenemu::n3ds
