#include "kernel/kernel.hpp"
#include "memory/page_allocator.hpp"
#include "services/service.hpp"

#include "call_program.hpp"
#include "check.hpp"

#include <string>

/** Le noyau : fils, attente, synchronisation, mémoire et appels système. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t millisecond = 1'000'000;             // en nanosecondes
constexpr Ticks one_second = clock_frequency;
constexpr std::uint32_t forever = 0xffff'ffff;

// Un noyau, son programme d'essai et le journal des lettres écrites.
struct Fixture {
    PhysicalMemory physical;
    Kernel kernel{physical};
    std::string text;

    explicit Fixture(std::initializer_list<CallList> lists) {
        kernel.logger = [this](std::string_view message) { text += message; };
        kernel.start(make_call_program(lists));
    }
    std::shared_ptr<Thread> thread(std::uint32_t list, std::uint32_t priority, unsigned processor = 0) {
        return kernel.create_thread(call::entry, call::list(list), heap_end, priority, processor);
    }
    // Objet créé par le test ; le programme reçoit sa poignée.
    template <class T, class... Arguments>
    std::shared_ptr<T> object(Handle& handle, Arguments... arguments) {
        auto made = std::make_shared<T>(arguments...);
        handle = kernel.handles.add(made);
        return made;
    }
    void write(std::uint32_t address, std::uint32_t value) { kernel.memory.space().write(address, value); }
    [[nodiscard]] std::uint32_t read(std::uint32_t address) { return kernel.memory.space().read<std::uint32_t>(address); }
    // Change un registre d'un appel : une poignée connue après la création.
    void set(std::uint32_t list, std::uint32_t index, std::uint32_t reg, std::uint32_t value) {
        write(call::list(list) + index * call::call_size + 4U + reg * 4U, value);
    }
    [[nodiscard]] std::uint32_t result(std::uint32_t list, std::uint32_t index, std::uint32_t reg = 0) {
        return returned(kernel, list, index, reg);
    }
};

Call wait_one(std::uint32_t nanoseconds) { return {0x24, {0, 0, nanoseconds, nanoseconds == forever ? forever : 0}}; }
Call wait_many(std::uint32_t count, bool all, std::uint32_t nanoseconds) {
    return {0x25, {nanoseconds, call::scratch, count, all, nanoseconds == forever ? forever : 0}};
}

void priorities_test() {
    // Le fil 1, plus urgent, prend la main dès sa création ; le fil 2, égal au
    // principal, attend que celui-ci la cède.
    const auto create = [](std::uint32_t list, std::uint32_t priority) {
        return Call{0x08, {priority, call::entry, call::list(list), heap_end, 0}};
    };
    Fixture test{{create(1, 0x20), create(2, 0x30), call::print('A'), call::sleep(0), call::print('B')},
                 {call::print('1')},
                 {call::print('2')}};
    test.kernel.run_until(one_second);
    check(test.text == "1A2B", "ordre des fils selon leur priorité : " + test.text);
    check(test.kernel.finished(), "programme fini avec son dernier fil");
    check(test.result(0, 0) == 0 && test.kernel.handles.find(test.result(0, 0, 1)) != nullptr, "poignée du fil créé");
}

void sleep_test() {
    Fixture test{{call::sleep(3 * millisecond), call::print('A'), {0x28}},
                 {call::sleep(1 * millisecond), call::print('1'), call::sleep(1 * millisecond), call::print('2')}};
    test.thread(1, 0x31);
    test.kernel.run_until(one_second);
    check(test.text == "12A", "réveils dans l'ordre des échéances");
    const auto woken = std::uint64_t{test.result(0, 2, 1)} << 32U | test.result(0, 2, 0);
    const auto expected = duration(3 * millisecond);
    check(woken >= expected && woken < expected + 1000, "instant du réveil");
}

void second_processor_test() {
    // Une boucle sans fin sur le premier processeur ne retient pas le second.
    Fixture test{{}, {{0x11}, call::print('1')}};
    test.thread(1, 0x3f, 1);
    test.kernel.run_until(one_second / 100);
    check(test.text == "1" && test.result(1, 0) == 1, "fil du second processeur");
}

void thread_calls_test() {
    Fixture test{{{0x37, {0, current_thread_handle}}, {0x0b, {0, current_thread_handle}}, {0x0c, {current_thread_handle, 0x18}},
                  {0x0b, {0, current_thread_handle}}, {0x0c, {current_thread_handle, 64}}, {0x0b, {0, 0x1234}},
                  {0x08, {64, call::entry}}, {0x35, {0, current_process_handle}}, {0x7f}}};
    test.kernel.run_until(one_second);
    check(test.result(0, 0, 1) == 1, "numéro du fil");
    check(test.result(0, 1, 1) == 0x30 && test.result(0, 3, 1) == 0x18, "priorité lue et changée");
    check(test.result(0, 4) == result::out_of_range_priority, "priorité trop grande");
    check(test.result(0, 5) == result::invalid_handle, "poignée inconnue");
    check(test.result(0, 6) == result::out_of_range_priority, "fil de priorité trop grande");
    check(test.result(0, 7) == 0 && test.result(0, 7, 1) != 0, "numéro du programme");
    check(result::failed(test.result(0, 8)), "appel système inconnu");
}

void limits_test() {
    // Le fil principal crée des fils qui attendent, jusqu'à la limite du système.
    CallList creations(31, Call{0x08, {0x3f, call::entry, call::list(1), heap_end, 0}});
    Fixture test{creations, {call::sleep(millisecond)}};
    test.thread(1, 0x3f);
    test.kernel.run_until(duration(millisecond / 2));
    check(test.result(0, 29) == 0 && test.result(0, 30) == result::too_many_threads, "32 fils au plus");
    check(test.kernel.thread_count() == 31, "fil principal fini, les autres attendent");
}

void events_test(Reset reset, const std::string& expected, bool left) {
    Fixture test{{call::sleep(millisecond), {0x18}, call::sleep(millisecond), call::print('.')},
                 {wait_one(forever), call::print('1')},
                 {wait_one(forever), call::print('2')}};
    Handle handle{};
    const auto event = test.object<Event>(handle, reset);
    test.set(0, 1, 0, handle);
    test.set(1, 0, 0, handle);
    test.set(2, 0, 0, handle);
    test.thread(1, 0x32);
    test.thread(2, 0x31);
    test.kernel.run_until(one_second);
    check(test.text == expected, "fils réveillés par l'événement : " + test.text);
    check(event->signaled == left, "événement effacé ou gardé");
}

void mutex_test() {
    // Le fil 1 (peu urgent) tient le mutex que le 2 (urgent) attend : il en hérite
    // la priorité, et passe devant le 3 quand un événement les réveille ensemble.
    Fixture test{{call::sleep(millisecond), {0x18}, call::sleep(millisecond)},
                 {wait_one(forever), wait_one(forever), wait_one(forever), call::print('1'), {0x14}, {0x14},
                  call::print('b'), {0x14}},
                 {call::sleep(millisecond / 2), wait_one(forever), call::print('2')},
                 {wait_one(forever), call::print('3')}};
    Handle event{};
    test.object<Event>(event, Reset::sticky);
    for (const auto& [list, index] : {std::pair{0U, 1U}, {1U, 2U}, {3U, 0U}}) test.set(list, index, 0, event);
    Handle mutex{};
    const auto object = test.object<Mutex>(mutex);
    for (const auto& [list, index] : {std::pair{1U, 0U}, {1U, 1U}, {1U, 4U}, {1U, 5U}, {1U, 7U}, {2U, 1U}}) test.set(list, index, 0, mutex);
    const auto owner = test.thread(1, 0x3a);
    test.thread(2, 0x20);
    test.thread(3, 0x30);
    test.kernel.run_until(duration(millisecond * 3 / 4));
    check(object->owner == owner.get() && object->count == 2, "mutex pris deux fois par le même fil");
    check(owner->priority == 0x20 && owner->nominal_priority == 0x3a, "priorité héritée");
    test.kernel.run_until(one_second);
    check(test.text == "123b", "passage du mutex : " + test.text);
    check(owner->priority == 0x3a, "priorité rendue");
    check(test.result(1, 7) == result::not_mutex_owner, "mutex rendu par un autre fil");
    check(object->owner == nullptr, "mutex d'un fil fini rendu au suivant");
}

void semaphore_test() {
    Fixture test{{call::sleep(millisecond), {0x16, {0, 0, 2}}, {0x16, {0, 0, 9}}, {0x15, {0, 3, 2}}},
                 {wait_one(forever), call::print('1')},
                 {wait_one(forever), call::print('2')},
                 {wait_one(forever), call::print('3')}};
    Handle handle{};
    const auto semaphore = test.object<Semaphore>(handle, 1, 5);
    test.set(0, 1, 1, handle);
    test.set(0, 2, 1, handle);
    for (const auto list : {1U, 2U, 3U}) {
        test.set(list, 0, 0, handle);
        test.thread(list, 0x20 + list);
    }
    test.kernel.run_until(one_second);
    check(test.text == "123" && semaphore->available == 0, "trois places, trois fils");
    check(test.result(0, 1) == 0 && test.result(0, 1, 1) == 0, "compte d'avant");
    check(result::failed(test.result(0, 2)), "sémaphore au-delà de son maximum");
    check(result::failed(test.result(0, 3)), "sémaphore créé au-delà de son maximum");
}

void timer_test() {
    // Premier délai de 2 ms, puis toutes les millisecondes.
    Fixture test{{{0x1b, {0, millisecond, 2 * millisecond, 0, 0}}, wait_one(forever), {0x28}, wait_one(forever), {0x28}, {0x1c},
                  wait_one(4 * millisecond), {0x1b, {0, 0, 0, forever, 0}}}};
    Handle handle{};
    test.object<Timer>(handle, Reset::one_shot);
    for (const auto index : {0U, 1U, 3U, 5U, 6U, 7U}) test.set(0, index, 0, handle);
    test.kernel.run_until(one_second);
    check(test.result(0, 2) / (clock_frequency / 1000) == 2, "premier délai");
    check(test.result(0, 4) / (clock_frequency / 1000) == 3, "intervalle");
    check(test.result(0, 6) == result::timeout, "minuterie arrêtée");
    check(result::failed(test.result(0, 7)), "délai négatif");
}

void wait_many_test() {
    Fixture test{{wait_many(2, false, forever), wait_many(2, true, millisecond), wait_many(2, true, forever),
                  wait_many(2, false, 0), wait_many(3, false, 0), wait_many(65, false, 0)},
                 {call::sleep(millisecond), {0x18}, call::sleep(3 * millisecond), {0x18}, {0x18}}};
    Handle first{};
    Handle second{};
    test.object<Event>(first, Reset::one_shot);
    test.object<Event>(second, Reset::one_shot);
    test.write(call::scratch, first);
    test.write(call::scratch + 4, second);
    test.set(1, 1, 0, second);
    test.set(1, 3, 0, second);
    test.set(1, 4, 0, first);
    test.thread(1, 0x20);
    test.kernel.run_until(one_second);
    check(test.result(0, 0) == 0 && test.result(0, 0, 1) == 1, "indice de l'objet obtenu");
    check(test.result(0, 1) == result::timeout, "délai écoulé avant tous les objets");
    check(test.result(0, 2) == 0, "tous les objets");
    check(test.result(0, 3) == result::timeout, "attente nulle : les deux ont été pris");
    check(test.result(0, 4) == result::invalid_handle, "poignée invalide parmi d'autres");
    check(result::failed(test.result(0, 5)), "trop d'objets");
}

void join_test() {
    Fixture test{{wait_one(forever), call::print('A')}, {call::sleep(millisecond), call::print('1')}};
    test.set(0, 0, 0, test.kernel.handles.add(test.thread(1, 0x31)));
    test.kernel.run_until(one_second);
    check(test.text == "1A", "attente de la fin d'un fil");
}

void arbiter_test() {
    const auto arbitrate = [](std::uint32_t operation, std::uint32_t value, std::uint32_t nanoseconds = 0) {
        return Call{0x22, {0, call::scratch, operation, value, nanoseconds, 0}};
    };
    Fixture test{{arbitrate(1, 0), arbitrate(3, 6, millisecond), arbitrate(2, 6), call::print('A'), arbitrate(5, 0)},
                 {call::sleep(3 * millisecond), arbitrate(0, 1), call::sleep(millisecond), arbitrate(0, forever)},
                 {call::sleep(2 * millisecond), arbitrate(1, 6), call::print('2')},
                 {call::sleep(2 * millisecond), arbitrate(1, 6), call::print('3')}};
    Handle handle{};
    test.object<AddressArbiter>(handle);
    test.write(call::scratch, 5);
    for (const auto& [list, index] : {std::pair{0U, 0U}, {0U, 1U}, {0U, 2U}, {0U, 4U}, {1U, 1U}, {1U, 3U}, {2U, 1U}, {3U, 1U}})
        test.set(list, index, 0, handle);
    test.thread(1, 0x20);
    test.thread(2, 0x31);
    test.thread(3, 0x32);
    test.kernel.run_until(one_second);
    check(test.result(0, 0) == 0 && test.result(0, 1) == result::timeout, "valeur suffisante, puis délai écoulé");
    check(test.read(call::scratch) == 4, "valeur baissée une seule fois");
    check(test.text == "A23", "un fil réveillé, puis tous : " + test.text);
    check(test.result(0, 4) == result::invalid_enum, "opération inconnue");
}

void memory_calls_test() {
    constexpr std::uint32_t read_write = 3;
    constexpr std::uint32_t linear = 0x10000;
    const auto control = [](std::uint32_t operation, std::uint32_t address, std::uint32_t other, std::uint32_t size,
                            std::uint32_t access) { return Call{0x01, {operation, address, other, size, access}}; };
    Fixture test{{control(3, heap_begin, 0, 0x3000, read_write), {0x02, {0, 0, heap_begin + 0x1234}},
                  control(3, heap_begin + 0x2000, 0, 0x1000, read_write), control(1, heap_begin + 0x1000, 0, 0x1000, 0),
                  control(3, heap_begin + 0x800, 0, 0x1000, read_write), control(3, heap_begin, 0, 0x800, read_write),
                  control(3 | linear, 0, 0, 0x2000, read_write), control(3 | linear, 0, 0, 0x1000, read_write),
                  control(4, 0x0020'0000, heap_begin, 0x1000, read_write), control(1, heap_begin, 0, 0x1000, 0),
                  control(5, 0x0020'0000, heap_begin, 0x1000, 0), control(6, heap_begin, 0, 0x1000, 1),
                  control(3, 0x0a00'0000, 0, 0x0400'0000, read_write), control(9, heap_begin, 0, 0x1000, 0),
                  {0x02, {0, 0, 0xffff'0000}}, call::sleep(millisecond)}};
    test.kernel.run_until(duration(millisecond / 2));
    check(test.result(0, 0) == 0 && test.result(0, 0, 1) == heap_begin, "tas réservé");
    check(test.result(0, 1, 1) == heap_begin && test.result(0, 1, 2) == 0x3000 && test.result(0, 1, 3) == read_write &&
              test.result(0, 1, 4) == static_cast<std::uint32_t>(PageState::exclusive), "région du tas");
    check(test.result(0, 2) == result::invalid_address_state, "place déjà prise");
    check(test.result(0, 3) == 0, "page rendue");
    check(test.result(0, 4) == result::misaligned_address && test.result(0, 5) == result::misaligned_size, "pages entières");
    check(test.result(0, 6, 1) == new_linear_begin && test.result(0, 7, 1) == new_linear_begin + 0x2000, "mémoire linéaire");
    check(test.kernel.memory.physical_address(new_linear_begin + 0x2004) == fcram_begin + 0x2004, "adresse physique d'une adresse linéaire");
    check(test.result(0, 8) == 0 && test.result(0, 9) == result::invalid_address_state, "page prêtée, non libérable");
    check(test.result(0, 10) == 0 && test.kernel.memory.query(0x0020'0000).state == PageState::free, "page reprise");
    check(test.result(0, 11) == 0 && !test.kernel.memory.space().writable(heap_begin, 1), "page en lecture seule");
    check(test.result(0, 12) == result::out_of_memory, "mémoire épuisée");
    check(result::failed(test.result(0, 13)), "opération inconnue");
    check(test.result(0, 14) == 0, "région hors du programme");
}

void shared_memory_test() {
    Fixture test{{{0x1f, {0, shared_area_begin, 1, 0}}, {0x1f, {0, 0x3000'0000, 3, 0}}, {0x20, {0, shared_area_begin}},
                  {0x20, {0, shared_area_begin}}, {0x1e, {0, call::lists, 0x1000, 3}}, {0x1e, {0, 0, 0x1000, 3}}}};
    Handle handle{};
    const auto block = test.object<MemoryBlock>(handle);
    block->pages = {test.kernel.memory.allocate_system(page_size)};
    for (const auto index : {0U, 1U, 2U, 3U}) test.set(0, index, 0, handle);
    test.kernel.run_until(one_second);
    check(test.result(0, 0) == 0 && result::failed(test.result(0, 1)), "mémoire partagée placée");
    check(test.result(0, 2) == 0 && result::failed(test.result(0, 3)), "mémoire partagée ôtée une fois");
    check(test.result(0, 4) == 0 && result::failed(test.result(0, 5)), "mémoire du programme partagée");
}

void resources_test() {
    Fixture test{{{0x38, {0, current_process_handle}}, {0x39, {call::scratch + 16, 0, call::scratch, 1}},
                  {0x3a, {call::scratch + 24, 0, call::scratch, 1}}, {0x39, {call::scratch + 16, 0, call::scratch + 4, 1}}}};
    test.write(call::scratch, 1);       // mémoire
    test.write(call::scratch + 4, 77);  // inconnu
    test.kernel.run_until(1);
    // La poignée n'est connue qu'après le premier appel : c'est la première donnée.
    for (const auto index : {1U, 2U, 3U}) test.set(0, index, 1, 1U << 15U);
    test.kernel.run_until(one_second);
    check(test.result(0, 0, 1) == 1U << 15U, "première poignée");
    check(test.read(call::scratch + 16) == 64U << 20U, "mémoire accordée");
    check(test.read(call::scratch + 24) == 6 * page_size, "mémoire occupée : code, données et pile");
    check(result::failed(test.result(0, 3)), "limite inconnue");
}

void handles_test() {
    HandleTable table;
    const auto first = table.add(std::make_shared<Mutex>());
    check(table.remove(first) && !table.remove(first) && table.find(first) == nullptr, "poignée fermée");
    const auto second = table.add(std::make_shared<Mutex>());
    check(second != first && table.find(first) == nullptr && table.find(second) != nullptr, "case reprise sous un autre numéro");
    for (int index = 0; index < 100'000; ++index) table.remove(table.add(std::make_shared<Mutex>()));
    const auto last = table.add(std::make_shared<Mutex>());
    check((last >> 31U) == 0 && table.find(last) != nullptr, "poignée jamais négative");
    std::size_t count = 2;
    while (table.add(std::make_shared<Mutex>()) != 0) ++count;
    check(count == HandleTable::capacity && table.find(second) != nullptr, "table pleine");
}

void ports_test() {
    struct Echo final : Service {
        void handle(Request&) override { ++count; }
        int count = 0;
    };
    Fixture test{{{0x2d, {0, call::letters + 'A'}}, {0x32, {1U << 15U}}, {0x23, {1U << 15U}}, {0x32, {1U << 15U}},
                  {0x2d, {0, call::letters + 'B'}}}};
    const auto echo = std::make_shared<Echo>();
    test.kernel.ports = [&echo](std::string_view name) -> std::shared_ptr<Service> {
        return name.starts_with("ABC") && name.size() == 12 ? echo : nullptr;
    };
    test.kernel.run_until(one_second);
    check(test.result(0, 0) == 0 && test.result(0, 1) == 0 && echo->count == 1, "message reçu par le port");
    check(test.result(0, 2) == 0 && test.result(0, 3) == result::invalid_handle, "lien fermé");
    check(test.result(0, 4) == result::port_not_found, "port inconnu");
}

bool stops(Call last, std::string_view reason) {
    Fixture test{{last, call::print('A')}};
    try {
        test.kernel.run_until(one_second);
    } catch (const ProgramStopped& stopped) {
        return std::string_view{stopped.what()}.find(reason) != std::string_view::npos && test.text.empty();
    }
    return false;
}

void stop_test() {
    check(stops({0x3c, {2}}, "motif 0x2"), "arrêt demandé par le programme");
    check(stops({0x3d, {0x0700'0000, 4}}, "instruction 0x"), "texte hors de la mémoire");
    Fixture test{{{0x03}, call::print('A')}, {call::sleep(millisecond), call::print('1')}};
    test.thread(1, 0x20);
    test.kernel.run_until(one_second);
    check(test.kernel.finished() && test.text.empty(), "fin du programme, tous fils compris");
}

void page_allocator_test() {
    PageAllocator pages{0x2000'0000, 0x10000};
    check(pages.allocate(0x4000) == 0x2000'0000U && pages.allocate(0x1000) == 0x2000'4000U, "en partant du bas");
    const auto scattered = pages.allocate_scattered(0x2000);
    check(scattered.size() == 1 && scattered[0].begin == 0x2000'e000, "en partant du haut");
    pages.release(0x2000'0000, 0x4000);
    check(!pages.allocate(0xa000) && !pages.reserve(0x2000'4000, 0x1000) && pages.reserve(0x2000'1000, 0x1000), "place libre par morceaux");
    const auto pieces = pages.allocate_scattered(0xb000);
    check(pieces.size() == 2 && pages.available() == 0x1000, "plusieurs morceaux");
    check(pages.allocate_scattered(0x2000).empty() && pages.available() == 0x1000, "trop demandé : rien n'est pris");
    pages.release(0x2000'1000, 0x1000);
    pages.release(0x2000'4000, 0x1000);
    pages.release(0x2000'e000, 0x2000);
    for (const auto& piece : pieces) pages.release(piece.begin, piece.size);
    check(pages.allocate(0x10000) == 0x2000'0000U, "voisins réunis");
}

} // namespace

int main() {
    page_allocator_test();
    handles_test();
    priorities_test();
    sleep_test();
    second_processor_test();
    thread_calls_test();
    limits_test();
    events_test(Reset::one_shot, "2.", false);
    events_test(Reset::sticky, "21.", true);
    events_test(Reset::pulse, "21.", false);
    mutex_test();
    semaphore_test();
    timer_test();
    wait_many_test();
    join_test();
    arbiter_test();
    memory_calls_test();
    shared_memory_test();
    resources_test();
    ports_test();
    stop_test();
    return 0;
}
