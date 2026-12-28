#include "check.hpp"
#include "service_client.hpp"

#include <cstdint>
#include <memory>

/** Le microphone : le silence arrive au rythme choisi, dans la mémoire du programme. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t size = 0x3000;
constexpr std::uint32_t position = buffer + size - 4;

struct Recorder {
    Client client;
    std::shared_ptr<Service> mic = client.open("mic:u");
    std::shared_ptr<Event> full;

    Recorder() {
        const auto block = std::make_shared<MemoryBlock>();
        block->pages = client.kernel().memory.pages(buffer, size);
        check(client.send(*mic, 0x1, {size, 0, client.kernel().handles.add(block)}) == result::success, "mémoire donnée");
        check(client.send(*mic, 0x7) == result::success, "événement");
        full = client.object<Event>(3);
        for (std::uint32_t offset = 0; offset < size; offset += 4) client.write(buffer + offset, 0x5555'5555);
    }
    void frames(int count) {
        for (int frame = 0; frame < count; ++frame) client.console().run_frame({});
    }
};

void loop_test() {
    Recorder recorder;
    auto& client = recorder.client;
    check(client.send(*recorder.mic, 0x3, {0, 0, 0, 0x800, 1}) == 0, "début, PCM 8 bits en boucle");
    recorder.frames(2);
    const auto reached = client.read(position);
    check(reached >= 800 && reached <= 1300 && reached % 160 == 0, "position");
    check(client.read(buffer) == 0x8080'8080 && client.read(buffer + reached - 4) == 0x8080'8080, "silence sans signe");
    check(client.read(buffer + reached) == 0x5555'5555 && !recorder.full->signaled, "rien au-delà");
    recorder.frames(3);
    check(recorder.full->signaled && client.read(position) < 0x800 && client.read(buffer + 0x800) == 0x5555'5555, "tour suivant");
    check(client.send(*recorder.mic, 0x6) == 0 && client.word(2) == 1, "enregistre toujours");
    check(client.send(*recorder.mic, 0x5) == 0 && client.send(*recorder.mic, 0x6) == 0 && client.word(2) == 0, "arrêt");
}

void single_test() {
    Recorder recorder;
    auto& client = recorder.client;
    // Le quart de la fréquence : 137 échantillons de 16 bits par image, environ.
    check(client.send(*recorder.mic, 0x3, {3, 3, 0xf00, 0x200, 0}) == 0, "début, PCM 16 bits");
    recorder.frames(1);
    const auto reached = client.read(position);
    check(reached > 0xf00 && reached < 0x1100, "position dans la zone choisie");
    recorder.frames(2);
    check(client.read(position) == 0x1100 && recorder.full->signaled, "zone pleine");
    check(client.read(buffer + 0xf00) == 0 && client.read(buffer + 0x10fc) == 0, "silence avec signe, sur deux pages");
    check(client.read(buffer + 0xefc) == 0x5555'5555 && client.read(buffer + 0x1100) == 0x5555'5555, "zone respectée");
    check(client.send(*recorder.mic, 0x6) == 0 && client.word(2) == 0, "fin sans boucle");
}

void refusal_test() {
    Client client;
    const auto mic = client.open("mic:u");
    check(result::failed(client.send(*mic, 0x3, {0, 0, 0, 0x100, 1})), "sans mémoire");
    check(result::failed(client.send(*mic, 0x1, {0x1000, 0, 0x1234})), "poignée fausse");
    const auto block = std::make_shared<MemoryBlock>();
    block->pages = client.kernel().memory.pages(buffer, 0x1000);
    const auto handle = client.kernel().handles.add(block);
    check(result::failed(client.send(*mic, 0x1, {0x1004, 0, handle})) && result::failed(client.send(*mic, 0x1, {4, 0, handle})), "tailles fausses");
    check(client.send(*mic, 0x1, {0x1000, 0, handle}) == 0, "bonne taille");
    check(result::failed(client.send(*mic, 0x3, {0, 0, 0xffc, 4, 1})), "la position a sa place");
    check(result::failed(client.send(*mic, 0x3, {1, 0, 1, 0x100, 1})), "échantillon coupé");
    check(result::failed(client.send(*mic, 0x3, {4, 0, 0, 0x100, 1})) && result::failed(client.send(*mic, 0x3, {0, 4, 0, 0x100, 1})), "réglages inconnus");
    check(result::failed(client.send(*mic, 0x3, {0, 0, 4, 0xffff'ffff, 1})), "taille qui déborde");
    check(client.send(*mic, 0x8, {40}) == 0 && client.send(*mic, 0x9) == 0 && client.word(2) == 40, "gain");
}

} // namespace

int main() {
    loop_test();
    single_test();
    refusal_test();
    return 0;
}
