#include "cpu/recompiler/code_memory.hpp"

#include <algorithm>

#if defined(__aarch64__) && (defined(__linux__) || defined(__APPLE__))
#define RAVENEMU_RUNS_ARM64_CODE 1
#include <sys/mman.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#if TARGET_OS_OSX
#define RAVENEMU_MAP_JIT 1
#endif
#endif
#endif

namespace ravenemu::n3ds::recompiler {

#if defined(RAVENEMU_RUNS_ARM64_CODE) && (!defined(__APPLE__) || defined(RAVENEMU_MAP_JIT))

namespace {

// macOS garde un droit par fil d'exécution ; ailleurs, chaque page a les siens.
bool open_pages(std::uint32_t* first, std::size_t words, bool writable) noexcept {
#if defined(RAVENEMU_MAP_JIT)
    static_cast<void>(first);
    static_cast<void>(words);
    pthread_jit_write_protect_np(writable ? 0 : 1);
    return true;
#else
    static const auto host_page = static_cast<std::uintptr_t>(sysconf(_SC_PAGESIZE));
    const auto begin = reinterpret_cast<std::uintptr_t>(first) / host_page * host_page;
    const auto end = reinterpret_cast<std::uintptr_t>(first + words);
    return mprotect(reinterpret_cast<void*>(begin), end - begin, PROT_READ | (writable ? PROT_WRITE : PROT_EXEC)) == 0;
#endif
}

} // namespace

bool CodeMemory::supported() noexcept { return true; }

CodeMemory::CodeMemory(std::size_t words) noexcept {
#if defined(RAVENEMU_MAP_JIT)
    constexpr auto protection = PROT_READ | PROT_WRITE | PROT_EXEC;
    constexpr auto flags = MAP_PRIVATE | MAP_ANON | MAP_JIT;
#else
    constexpr auto protection = PROT_READ | PROT_WRITE;
    constexpr auto flags = MAP_PRIVATE | MAP_ANONYMOUS;
#endif
    auto* memory = mmap(nullptr, words * sizeof(std::uint32_t), protection, flags, -1, 0);
    if (memory == MAP_FAILED) return;
    base_ = static_cast<std::uint32_t*>(memory);
    words_ = words;
}

CodeMemory::~CodeMemory() {
    if (base_ != nullptr) munmap(base_, words_ * sizeof(std::uint32_t));
}

bool CodeMemory::write(std::size_t word, std::span<const std::uint32_t> code) noexcept {
    auto* target = base_ + word;
    if (!open_pages(target, code.size(), true)) return false;
    std::ranges::copy(code, target);
    if (!open_pages(target, code.size(), false)) return false;
#if defined(__APPLE__)
    sys_icache_invalidate(target, code.size_bytes());
#else
    __builtin___clear_cache(reinterpret_cast<char*>(target), reinterpret_cast<char*>(target + code.size()));
#endif
    return true;
}

#else

bool CodeMemory::supported() noexcept { return false; }
CodeMemory::CodeMemory(std::size_t) noexcept {}
CodeMemory::~CodeMemory() = default;
bool CodeMemory::write(std::size_t, std::span<const std::uint32_t>) noexcept { return false; }

#endif

} // namespace ravenemu::n3ds::recompiler
