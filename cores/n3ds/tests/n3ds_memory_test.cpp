#include "kernel/process_memory.hpp"
#include "memory/address_space.hpp"
#include "memory/physical_memory.hpp"

#include "check.hpp"

#include <array>
#include <vector>

/** La mémoire virtuelle : pages, droits, accès à cheval, fautes. */
namespace {

using namespace ravenemu::n3ds;
using ravenemu::testing::check;

template <class F>
bool faults(F run, std::uint32_t address, Access access) {
    try {
        run();
    } catch (const MemoryFault& fault) {
        return fault.address == address && fault.access == access;
    }
    return false;
}

void pages_test() {
    std::vector<std::uint8_t> first(page_size);
    std::vector<std::uint8_t> second(page_size);
    AddressSpace space;
    space.map(0x0010'0000, first, Access::read_write);
    space.map(0x0010'1000, second, Access::read);
    space.write<std::uint32_t>(0x0010'0ffc, 0x4433'2211U);
    second[0] = 0x55;
    check(space.read<std::uint32_t>(0x0010'0ffd) == 0x5544'3322U, "lecture à cheval sur deux pages dispersées");
    check(faults([&] { space.write<std::uint16_t>(0x0010'0fff, 0); }, 0x0010'1000, Access::write), "seconde page en lecture seule");
    check(faults([&] { space.write<std::uint8_t>(0x0010'1000, 0); }, 0x0010'1000, Access::write), "écriture interdite");
    check(faults([&] { (void)space.fetch<std::uint32_t>(0x0010'0000); }, 0x0010'0000, Access::execute), "exécution interdite");
    check(faults([&] { (void)space.read<std::uint8_t>(0x0010'2000); }, 0x0010'2000, Access::read), "page absente");
    check(faults([&] { (void)space.read<std::uint32_t>(0xffff'fffeU); }, 0xffff'fffeU, Access::read), "adresse hors du programme");
    check(space.readable(0x0010'0800, 0x1800) && !space.readable(0x0010'0800, 0x1801), "plage lisible");
    check(space.writable(0x0010'0000, 0x1000) && !space.writable(0x0010'0000, 0x1001), "plage inscriptible");
    check(!space.readable(0x3fff'f000, 0xffff'ffffU) && space.readable(0, 0), "plage qui déborde, plage vide");
    space.unmap(0x0010'0000, page_size);
    check(faults([&] { (void)space.read<std::uint8_t>(0x0010'0000); }, 0x0010'0000, Access::read), "page retirée");
}

void physical_test() {
    PhysicalMemory memory;
    memory.fcram()[1] = 7;
    check(memory.range(fcram_begin + 1, 1)[0] == 7, "FCRAM");
    check(memory.range(vram_begin + vram_size - 4, 4).size() == 4 && memory.range(vram_begin + vram_size - 4, 5).empty(), "bord de la VRAM");
    check(memory.range(0x1000'0000, 4).empty() && memory.range(fcram_begin, 0xffff'ffffU).empty(), "hors des mémoires");
}

// Des pages vues à une autre adresse ne le sont plus à la leur, jusqu'au retrait.
void mirror_test() {
    constexpr std::uint32_t source = heap_begin + 0x4000, address = 0x0020'0000, size = 2 * page_size;
    PhysicalMemory physical;
    AddressSpace space;
    ProcessMemory memory{physical, space};
    Program program;
    program.application_memory = 64U << 20U;
    memory.load(program);
    check(memory.allocate(source, size, Access::read_write) == result::success, "mémoire du programme");
    space.write<std::uint32_t>(source + 4, 0x1234);
    check(memory.mirror(address, source, size, Access::read_write) == result::success, "pages montrées ailleurs");
    check(space.read<std::uint32_t>(address + 4) == 0x1234 && faults([&] { (void)space.read<std::uint8_t>(source); }, source, Access::read), "d'une seule adresse");
    check(result::failed(memory.mirror(address + size, source, size, Access::read)) && result::failed(memory.release(source, size)), "déjà prises");
    check(memory.protect(address, size, Access::read_execute) == result::success && memory.fixed_code(address), "code que rien ne peut écrire");
    check(result::failed(memory.unmirror(address, source + page_size, page_size)), "retrait d'une autre page");
    check(memory.unmirror(address, source, size) == result::success && !space.readable(address, 1), "pages retirées");
    space.write<std::uint32_t>(source + 4, 0x5678);
    check(memory.release(source, size) == result::success, "pages rendues");
}

} // namespace

int main() {
    pages_test();
    physical_test();
    mirror_test();
    return 0;
}
