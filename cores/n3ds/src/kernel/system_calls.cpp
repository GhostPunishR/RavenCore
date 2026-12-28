#include "kernel/system_calls.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <utility>

namespace ravenemu::n3ds {

namespace {

// Le programme lui-même et ses limites, que rien ici ne distingue : ce ne sont que
// des poignées à présenter.
class Process final : public WaitObject {
public:
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override {
        static_cast<void>(thread);
        return false;
    }
};
class ResourceLimit final : public Object {};

constexpr std::uint32_t process_id = 0x20;
constexpr std::uint32_t largest_wait = 64;

// Ce que le système accorde à une application, par numéro de ressource : priorité,
// mémoire (voir ProcessMemory), puis nombres d'objets, dont les fils au numéro 2.
constexpr std::array<std::uint32_t, 10> application_limits{0x18, 0, 32, 32, 32, 8, 8, 16, 2, 0};
constexpr std::uint32_t memory_resource = 1;
constexpr std::uint32_t thread_resource = 2;

bool aligned(std::uint32_t value) noexcept { return value % page_size == 0; }

std::string hexadecimal(const char* text, std::uint32_t value) {
    std::array<char, 96> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%s0x%x", text, static_cast<unsigned>(value));
    return buffer.data();
}

} // namespace

void SystemCalls::run(std::uint32_t number) {
    switch (number) {
    case 0x01: return control_memory();
    case 0x02: return query_memory();
    case 0x03: return kernel_.finish();
    case 0x08: return create_thread();
    case 0x09: return kernel_.exit_thread();
    case 0x0a: return kernel_.sleep(nanoseconds(0, 1));
    case 0x0b: return get_thread_priority();
    case 0x0c: return set_thread_priority();
    case 0x0f: return get_ideal_processor();
    case 0x11: r[0] = kernel_.current().processor; return;
    case 0x13: return create_mutex();
    case 0x14: return release_mutex();
    case 0x15: return create_semaphore();
    case 0x16: return release_semaphore();
    case 0x17: return create_event();
    case 0x18: return signal_event();
    case 0x19: return clear_event();
    case 0x1a: return create_timer();
    case 0x1b: return set_timer();
    case 0x1c: return cancel_timer();
    case 0x1d: return clear_timer();
    case 0x1e: return create_memory_block();
    case 0x1f: return map_memory_block();
    case 0x20: return unmap_memory_block();
    case 0x21: return give(std::make_shared<AddressArbiter>());
    case 0x22: return arbitrate_address();
    case 0x23: return close_handle();
    case 0x24: return wait_one();
    case 0x25: return wait_many();
    case 0x27: return duplicate_handle();
    case 0x28: return get_system_tick();
    case 0x2a: return get_system_info();
    case 0x2b: return get_process_info();
    case 0x2d: return connect_to_port();
    case 0x32: return send_request();
    case 0x35: return get_process_id();
    case 0x37: return get_thread_id();
    case 0x38: return get_resource_limit();
    case 0x39: return get_resource_values(true);
    case 0x3a: return get_resource_values(false);
    case 0x3c: return stop_program();
    case 0x3d: return print();
    default: return unsupported(number);
    }
}

void SystemCalls::unsupported(std::uint32_t number) {
    kernel_.log(hexadecimal("appel système non pris en charge : ", number));
    r[0] = result::make(result::Level::usage, result::Summary::not_supported, result::Module::os, result::not_implemented_value);
}

std::shared_ptr<Object> SystemCalls::object(Handle handle) const {
    if (handle == current_thread_handle) return kernel_.current_thread();
    if (handle == current_process_handle) return std::make_shared<Process>();
    return kernel_.handles.find(handle);
}

void SystemCalls::give(std::shared_ptr<Object> object) {
    r[1] = kernel_.handles.add(std::move(object));
    r[0] = r[1] != 0 ? result::success : result::out_of_handles;
}

// --- Mémoire ---

// r0 : opération et région ; r1, r2 : adresses ; r3 : taille ; r4 : droits.
void SystemCalls::control_memory() {
    enum Operation : std::uint32_t { release = 1, allocate = 3, mirror = 4, unmirror = 5, protect = 6 };
    constexpr std::uint32_t linear = 0x10000;
    const auto operation = r[0] & 0xffU;
    const auto size = r[3];
    const auto access = static_cast<Access>(r[4] & 3U);
    auto address = r[1];
    auto& memory = kernel_.memory;
    if (!aligned(address) || !aligned(r[2])) r[0] = result::misaligned_address;
    else if (!aligned(size)) r[0] = result::misaligned_size;
    else if (operation == release) r[0] = memory.release(address, size);
    else if (r[4] > 3U) r[0] = result::invalid_combination;
    else if (operation == allocate && (r[0] & linear) != 0) r[0] = memory.allocate_linear(address, size, access);
    else if (operation == allocate) r[0] = memory.allocate(address, size, access);
    else if (operation == mirror) r[0] = memory.mirror(address, r[2], size, access);
    else if (operation == unmirror) r[0] = memory.unmirror(address, r[2], size);
    else if (operation == protect) r[0] = memory.protect(address, size, access);
    else r[0] = result::invalid_enum;
    r[1] = address;
}

// r2 : adresse. Rend début, taille, droits, usage, puis des drapeaux nuls.
void SystemCalls::query_memory() {
    const auto region = kernel_.memory.query(r[2]);
    r[0] = result::success;
    r[1] = region.begin;
    r[2] = region.size;
    r[3] = static_cast<std::uint32_t>(region.access);
    r[4] = static_cast<std::uint32_t>(region.state);
    r[5] = 0;
}

// r1 : adresse, dans la mémoire du programme ; r2 : taille ; r0 et r3 : droits.
void SystemCalls::create_memory_block() {
    const auto address = r[1];
    const auto size = r[2];
    if (!aligned(address)) r[0] = result::misaligned_address;
    else if (!aligned(size) || size == 0 || size > fcram_size) r[0] = result::misaligned_size;
    else {
        auto block = std::make_shared<MemoryBlock>();
        block->pages = kernel_.memory.pages(address, size);
        if (block->pages.empty()) r[0] = result::invalid_address_state;
        else give(std::move(block));
    }
}

// r0 : poignée ; r1 : adresse ; r2 : droits du programme ; r3 : ceux des autres.
void SystemCalls::map_memory_block() {
    const auto block = object_of<MemoryBlock>(r[0]);
    if (!block) return;
    r[0] = aligned(r[1]) ? kernel_.memory.map_block(*block, r[1], static_cast<Access>(r[2] & 3U)) : result::misaligned_address;
}

void SystemCalls::unmap_memory_block() {
    const auto block = object_of<MemoryBlock>(r[0]);
    if (!block) return;
    r[0] = aligned(r[1]) ? kernel_.memory.unmap_block(*block, r[1]) : result::misaligned_address;
}

// --- Fils ---

// r0 : priorité ; r1 : entrée ; r2 : argument ; r3 : pile ; r4 : processeur, -1 pour
// n'importe lequel, -2 pour celui du programme.
void SystemCalls::create_thread() {
    const auto priority = r[0];
    const auto processor = static_cast<std::int32_t>(r[4]);
    if (priority > Thread::lowest_priority) r[0] = result::out_of_range_priority;
    else if (processor < -2 || processor > 1) r[0] = result::out_of_range;
    else if (kernel_.thread_count() >= application_limits[thread_resource]) r[0] = result::too_many_threads;
    else give(kernel_.create_thread(r[1], r[2], r[3], priority, processor == 1 ? 1U : 0U));
}

void SystemCalls::get_thread_priority() {
    const auto thread = object_of<Thread>(r[1]);
    if (!thread) return;
    r[0] = result::success;
    r[1] = thread->nominal_priority;
}

void SystemCalls::set_thread_priority() {
    const auto thread = object_of<Thread>(r[0]);
    if (!thread) return;
    if (r[1] > Thread::lowest_priority) r[0] = result::out_of_range_priority;
    else {
        kernel_.set_priority(*thread, r[1]);
        r[0] = result::success;
    }
}

void SystemCalls::get_thread_id() {
    const auto thread = object_of<Thread>(r[1]);
    if (!thread) return;
    r[0] = result::success;
    r[1] = thread->id;
}

void SystemCalls::get_ideal_processor() {
    const auto thread = object_of<Thread>(r[1]);
    if (!thread) return;
    r[0] = result::success;
    r[1] = thread->processor;
}

// --- Synchronisation ---

void SystemCalls::create_mutex() {
    auto mutex = std::make_shared<Mutex>();
    if (r[1] != 0) mutex->acquire(kernel_.current());
    give(std::move(mutex));
}

void SystemCalls::release_mutex() {
    if (const auto mutex = object_of<Mutex>(r[0])) r[0] = kernel_.release_mutex(*mutex);
}

void SystemCalls::create_semaphore() {
    const auto initial = static_cast<std::int32_t>(r[1]);
    const auto largest = static_cast<std::int32_t>(r[2]);
    if (initial < 0 || initial > largest) r[0] = result::invalid_combination;
    else give(std::make_shared<Semaphore>(initial, largest));
}

// Rend le compte d'avant.
void SystemCalls::release_semaphore() {
    const auto semaphore = object_of<Semaphore>(r[1]);
    if (!semaphore) return;
    const auto count = static_cast<std::int32_t>(r[2]);
    if (count < 0 || count > semaphore->maximum - semaphore->available) {
        r[0] = result::out_of_range;
        return;
    }
    r[0] = result::success;
    r[1] = static_cast<std::uint32_t>(semaphore->available);
    semaphore->available += count;
    kernel_.notify(*semaphore);
}

void SystemCalls::create_event() {
    if (r[1] > 2U) r[0] = result::invalid_enum;
    else give(std::make_shared<Event>(static_cast<Reset>(r[1])));
}

void SystemCalls::signal_event() {
    const auto event = object_of<Event>(r[0]);
    if (!event) return;
    r[0] = result::success;
    kernel_.signal(*event);
}

void SystemCalls::clear_event() {
    const auto event = object_of<Event>(r[0]);
    if (!event) return;
    event->signaled = false;
    r[0] = result::success;
}

void SystemCalls::create_timer() {
    if (r[1] > 2U) r[0] = result::invalid_enum;
    else give(std::make_shared<Timer>(static_cast<Reset>(r[1])));
}

// r0 : poignée ; r2 et r3 : premier délai ; r1 et r4 : intervalle.
void SystemCalls::set_timer() {
    const auto timer = object_of<Timer>(r[0]);
    if (!timer) return;
    const auto initial = nanoseconds(2, 3);
    const auto interval = nanoseconds(1, 4);
    if (initial < 0 || interval < 0) {
        r[0] = result::out_of_range;
        return;
    }
    r[0] = result::success;
    kernel_.set_timer(timer, initial, interval);
}

void SystemCalls::cancel_timer() {
    const auto timer = object_of<Timer>(r[0]);
    if (!timer) return;
    timer->deadline = never;
    r[0] = result::success;
}

void SystemCalls::clear_timer() {
    const auto timer = object_of<Timer>(r[0]);
    if (!timer) return;
    timer->signaled = false;
    r[0] = result::success;
}

// r1 : adresse ; r2 : opération ; r3 : valeur ; r4 et r5 : délai.
void SystemCalls::arbitrate_address() {
    enum Operation : std::uint32_t { signal, wait, decrement_and_wait, wait_for_a_time, decrement_and_wait_for_a_time };
    if (!object_of<AddressArbiter>(r[0])) return;
    const auto address = r[1];
    const auto operation = r[2];
    const auto value = static_cast<std::int32_t>(r[3]);
    if (operation > decrement_and_wait_for_a_time) {
        r[0] = result::invalid_enum;
        return;
    }
    r[0] = result::success;
    if (operation == signal) {
        kernel_.arbitrate_signal(address, value < 0 ? -1 : value);
        return;
    }
    auto& space = kernel_.memory.space();
    const auto present = static_cast<std::int32_t>(space.read<std::uint32_t>(address));
    if (present >= value) return;
    if (operation == decrement_and_wait || operation == decrement_and_wait_for_a_time)
        space.write(address, static_cast<std::uint32_t>(present) - 1U);
    kernel_.arbitrate_wait(address, operation >= wait_for_a_time ? nanoseconds(4, 5) : -1);
}

// r0 : poignée ; r2 et r3 : délai.
void SystemCalls::wait_one() {
    if (auto target = object_of<WaitObject>(r[0])) kernel_.wait({std::move(target)}, false, nanoseconds(2, 3), false);
}

// r1 : poignées ; r2 : nombre ; r3 : toutes ; r0 et r4 : délai.
void SystemCalls::wait_many() {
    const auto count = r[2];
    if (count > largest_wait) {
        r[0] = result::out_of_range;
        return;
    }
    const auto delay = nanoseconds(0, 4);
    std::vector<std::shared_ptr<WaitObject>> targets;
    for (std::uint32_t index = 0; index < count; ++index) {
        auto target = object_of<WaitObject>(kernel_.memory.space().read<std::uint32_t>(r[1] + index * 4U));
        if (!target) return;
        targets.push_back(std::move(target));
    }
    kernel_.wait(std::move(targets), r[3] != 0, delay, true);
}

// --- Poignées, sessions et renseignements ---

void SystemCalls::close_handle() { r[0] = kernel_.handles.remove(r[0]) ? result::success : result::invalid_handle; }

void SystemCalls::duplicate_handle() {
    if (auto found = object(r[1])) give(std::move(found));
    else r[0] = result::invalid_handle;
}

// r1 : nom du port, onze caractères au plus.
void SystemCalls::connect_to_port() {
    std::string name;
    for (std::uint32_t index = 0; index < 12; ++index) {
        const auto character = kernel_.memory.space().read<std::uint8_t>(r[1] + index);
        if (character == 0) break;
        name += static_cast<char>(character);
    }
    auto service = kernel_.ports ? kernel_.ports(name) : nullptr;
    if (service) give(std::make_shared<Session>(std::move(service)));
    else {
        kernel_.log("port inconnu : " + name);
        r[0] = result::port_not_found;
    }
}

void SystemCalls::send_request() {
    const auto session = object_of<Session>(r[0]);
    if (!session) return;
    r[0] = result::success;
    Request request{kernel_, kernel_.current()};
    session->service->handle(request);
}

void SystemCalls::get_system_tick() {
    const auto now = kernel_.now();
    r[0] = static_cast<std::uint32_t>(now);
    r[1] = static_cast<std::uint32_t>(now >> 32U);
}

// r1 : renseignement ; r2 : précision. Seule la mémoire occupée est connue.
void SystemCalls::get_system_info() {
    if (r[1] != 0) {
        r[0] = result::invalid_enum;
        return;
    }
    r[0] = result::success;
    r[1] = kernel_.memory.used();
    r[2] = 0;
}

// r1 : poignée ; r2 : renseignement. 0 et 2 : mémoire occupée ; 20 : écart entre
// une adresse linéaire et son adresse physique.
void SystemCalls::get_process_info() {
    if (!object_of<WaitObject>(r[1])) return;
    const auto kind = r[2];
    if (kind == 0 || kind == 2) r[1] = kernel_.memory.used();
    else if (kind == 20) r[1] = fcram_begin - kernel_.memory.linear_begin();
    else {
        r[0] = result::invalid_enum;
        return;
    }
    r[0] = result::success;
    r[2] = 0;
}

void SystemCalls::get_process_id() {
    r[0] = result::success;
    r[1] = process_id;
}

void SystemCalls::get_resource_limit() { give(std::make_shared<ResourceLimit>()); }

// r0 : valeurs de 64 bits à écrire ; r1 : poignée ; r2 : noms ; r3 : nombre.
void SystemCalls::get_resource_values(bool limits) {
    if (!object_of<ResourceLimit>(r[1])) return;
    auto& space = kernel_.memory.space();
    for (std::uint32_t index = 0; index < r[3]; ++index) {
        const auto name = space.read<std::uint32_t>(r[2] + index * 4U);
        if (name >= application_limits.size()) {
            r[0] = result::invalid_enum;
            return;
        }
        std::uint32_t value = 0;
        if (name == memory_resource) value = limits ? kernel_.memory.limit() : kernel_.memory.used();
        else if (limits) value = application_limits[name];
        space.write(r[0] + index * 8U, value);
        space.write(r[0] + index * 8U + 4U, 0U);
    }
    r[0] = result::success;
}

void SystemCalls::stop_program() { throw ProgramStopped(hexadecimal("arrêt demandé par le programme, motif ", r[0])); }

// r0 : texte ; r1 : taille.
void SystemCalls::print() {
    const auto size = std::min<std::uint32_t>(r[1], 1024);
    std::string text(size, '\0');
    kernel_.memory.space().read_bytes(r[0], {reinterpret_cast<std::uint8_t*>(text.data()), text.size()});
    kernel_.log(text);
    r[0] = result::success;
}

} // namespace ravenemu::n3ds
