#include "cartridge/save_memory.hpp"
#include "gpu/geometry/command_fifo.hpp"
#include "gpu/geometry/polygon_assembler.hpp"
#include "gpu/geometry/polygon_ram.hpp"
#include "gpu/lcd_timing.hpp"
#include "gpu/main_memory_display.hpp"
#include "ipc/ipc.hpp"
#include "machine/machine.hpp"
#include "rtc/real_time_clock.hpp"
#include "sound/adpcm.hpp"
#include "spi/touch_screen.hpp"
#include "state/state_archive.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <vector>

// Archives des états instantanés (state/state_archive.hpp) : chaque type
// écrit puis relu à l'identique, et les états faux refusés sans lecture hors
// des limites.
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;

enum class Mode : std::uint8_t { first, second, third };

struct Sample {
    bool flag{};
    std::uint8_t byte{};
    std::int16_t half{};
    std::uint32_t word{};
    std::int64_t wide{};
    Mode mode{};
    std::array<std::uint8_t, 5> bytes{};
    std::array<std::int32_t, 3> words{};
    std::vector<std::uint8_t> buffer = std::vector<std::uint8_t>(4);
    std::vector<std::uint16_t> halves = std::vector<std::uint16_t>(3);
    std::deque<std::uint32_t> queue;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(flag, byte, half, word, wide, mode, bytes, words, buffer, halves);
        archive.dynamic(queue, 4);
    }
};

// Un tampon de taille fixe seul.
struct Buffer {
    std::vector<std::uint8_t> bytes;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(bytes);
    }
};

// La lecture de `bytes` lève-t-elle SaveStateError ?
template <class T>
bool throws(const std::vector<std::uint8_t>& bytes, T& value) {
    ravenemu::detail::BinaryReader in{bytes};
    state::Reader reader{in};
    try {
        reader(value);
    } catch (const ravenemu::SaveStateError&) {
        return true;
    }
    return false;
}

std::vector<std::uint8_t> save(Sample& sample) {
    ravenemu::detail::BinaryWriter out;
    state::Writer writer{out};
    writer(sample);
    return std::move(out).take();
}

bool load(const std::vector<std::uint8_t>& bytes, Sample& sample) {
    ravenemu::detail::BinaryReader in{bytes};
    state::Reader reader{in};
    try {
        reader(sample);
    } catch (const ravenemu::SaveStateError&) {
        return false;
    }
    return in.exhausted();
}

void round_trip_test() {
    Sample sample;
    sample.flag = true;
    sample.byte = 0xab;
    sample.half = -1234;
    sample.word = 0xdead'beefU;
    sample.wide = -0x1234'5678'9abcLL;
    sample.mode = Mode::third;
    sample.bytes = {1, 2, 3, 4, 5};
    sample.words = {-1, 0x7fff'ffff, 42};
    sample.buffer = {9, 8, 7, 6};
    sample.halves = {0xffff, 0x1234, 1};
    sample.queue = {10, 20, 30};
    const auto bytes = save(sample);
    Sample copy;
    check(load(bytes, copy), "état relu en entier");
    check(copy.flag && copy.byte == 0xab && copy.half == -1234 && copy.word == 0xdead'beefU && copy.wide == -0x1234'5678'9abcLL &&
              copy.mode == Mode::third,
          "entiers, booléen et énumération relus à l'identique");
    check(copy.bytes == sample.bytes && copy.words == sample.words && copy.buffer == sample.buffer && copy.halves == sample.halves &&
              copy.queue == sample.queue,
          "tableaux, vecteurs et file relus à l'identique");
    // Gros-boutiste, taille fixe : 1 + 1 + 2 + 4 + 8 + 1 + 5 + 12 + (4 + 4) + (4 + 6) + (4 + 12).
    check(bytes.size() == 68 && bytes[4] == 0xde && bytes[7] == 0xef, "format : tailles fixes, gros-boutiste");
}

void rejection_test() {
    Sample sample;
    sample.queue = {1, 2, 3};
    auto bytes = save(sample);
    Buffer four{std::vector<std::uint8_t>(4, 7)};
    ravenemu::detail::BinaryWriter buffer_out;
    state::Writer buffer_writer{buffer_out};
    buffer_writer(four);
    Buffer three{std::vector<std::uint8_t>(3)};
    check(throws(std::move(buffer_out).take(), three), "vecteur de taille fixe : une autre taille est refusée");
    Sample longer;
    longer.queue = {1, 2, 3, 4, 5};
    const auto too_long = save(longer);
    Sample target;
    check(!load(too_long, target), "file plus longue que son maximum refusée");
    bytes.pop_back();
    check(!load(bytes, target), "état tronqué refusé");

    geometry::PolygonRam ram;
    ram.vertices.resize(1);
    geometry::Polygon polygon;
    polygon.count = 3;
    polygon.vertices = {0, 0, 5};  // le sommet 5 n'existe pas
    ram.polygons.push_back(polygon);
    ravenemu::detail::BinaryWriter out;
    state::Writer writer{out};
    writer(ram);
    const auto ram_bytes = std::move(out).take();
    const auto rejects = [](const std::vector<std::uint8_t>& data) {
        ravenemu::detail::BinaryReader in{data};
        state::Reader reader{in};
        geometry::PolygonRam loaded;
        try {
            reader(loaded);
        } catch (const ravenemu::SaveStateError&) {
            return true;
        }
        return false;
    };
    check(rejects(ram_bytes), "polygone qui désigne un sommet absent refusé");
    ram.vertices.resize(20);  // assez de sommets pour qu'un onzième indice lu hors du tableau passe
    ram.polygons[0].vertices = {0, 0, 0};
    ram.polygons[0].count = 11;
    ravenemu::detail::BinaryWriter out2;
    state::Writer writer2{out2};
    writer2(ram);
    check(rejects(std::move(out2).take()), "polygone de plus de 10 sommets refusé");
}

// Les index (Archive::index) s'écrivent sur `index_bytes` octets : 8 par
// défaut, comme sur une construction 64 bits, pour des décalages fixes partout.
template <class T>
std::vector<std::uint8_t> bytes_of(T& value, unsigned index_bytes = 8) {
    ravenemu::detail::BinaryWriter out;
    state::Writer writer{out, index_bytes};
    writer(value);
    return std::move(out).take();
}

// L'état `pristine` de `value`, avec un entier de `size` octets remplacé à
// `offset` (gros-boutiste), est-il refusé ? Les octets d'origine sont pris
// avant toute lecture : un refus laisse `value` à moitié relu.
template <class T>
bool refuses_patched(T& value, const std::vector<std::uint8_t>& pristine, std::size_t offset, unsigned size, std::uint64_t field,
                     unsigned index_bytes = 8) {
    auto bytes = pristine;
    for (unsigned index = 0; index < size; ++index)
        bytes[offset + index] = static_cast<std::uint8_t>(field >> (8U * (size - 1U - index)));
    ravenemu::detail::BinaryReader in{bytes};
    state::Reader reader{in, index_bytes};
    try {
        reader(value);
    } catch (const ravenemu::SaveStateError&) {
        return true;
    }
    return false;
}

// `bytes`, tel quel, est-il relu ?
template <class T>
bool reads(T& value, const std::vector<std::uint8_t>& bytes, unsigned index_bytes = 8) {
    return !refuses_patched(value, bytes, 0, 0, 0, index_bytes);
}

std::vector<std::uint8_t> small_rom() {
    std::vector<std::uint8_t> rom(0x800);
    for (std::size_t at : {0x20U, 0x30U}) {  // ARM9 et ARM7 : 4 octets à 0x200, chargés en RAM
        const std::uint32_t words[] = {0x200, 0x0200'0000U, 0x0200'0000U, 4};
        for (unsigned index = 0; index < 4; ++index)
            for (unsigned byte = 0; byte < 4; ++byte) rom[at + index * 4 + byte] = static_cast<std::uint8_t>(words[index] >> (8U * byte));
    }
    rom[0x200] = 0xfe;  // b .
    rom[0x201] = 0xff;
    rom[0x202] = 0xff;
    rom[0x203] = 0xea;
    const auto crc = crc16(std::span<const std::uint8_t>{rom}.first(0x15e));
    rom[0x15e] = static_cast<std::uint8_t>(crc);
    rom[0x15f] = static_cast<std::uint8_t>(crc >> 8U);
    return rom;
}

void field_checks_test() {
    TouchScreen touch;
    const auto touch_bytes = bytes_of(touch);
    check(refuses_patched(touch, touch_bytes, 1, 4, 300) && refuses_patched(touch, touch_bytes, 11, 4, 3),
          "point touché hors de l'écran, réponse au-delà de 2 octets");
    RealTimeClock clock;
    check(refuses_patched(clock, bytes_of(clock), 12, 4, 8), "horloge : 8 bits par octet");
    InterruptController irq9{irq::arm9_bits};
    InterruptController irq7{irq::arm7_bits};
    LcdTiming lcd{irq9, irq7};
    const auto lcd_bytes = bytes_of(lcd);
    check(refuses_patched(lcd, lcd_bytes, 18, 4, LcdTiming::lines) && refuses_patched(lcd, lcd_bytes, 30, 4, 3), "balayage : ligne et phase connues");
    adpcm::State adpcm;
    const auto adpcm_bytes = bytes_of(adpcm);
    check(refuses_patched(adpcm, adpcm_bytes, 4, 4, 89) && refuses_patched(adpcm, adpcm_bytes, 4, 4, 0xffff'ffffU), "ADPCM : index de 0 à 88");
    MainMemoryDisplay display;
    const auto display_bytes = bytes_of(display);
    check(refuses_patched(display, display_bytes, 1024, 8, MainMemoryDisplay::capacity) &&
              refuses_patched(display, display_bytes, 1032, 8, MainMemoryDisplay::capacity + 1),
          "FIFO de la RAM principale : tête et taille dans la file");
    Ipc ipc{irq9, irq7};
    const auto ipc_bytes = bytes_of(ipc);
    check(refuses_patched(ipc, ipc_bytes, 88, 8, 16) && refuses_patched(ipc, ipc_bytes, 96, 8, 17), "FIFO de l'IPC : tête et taille dans la file");
    SaveMemory save;
    const auto save_bytes = bytes_of(save);
    check(refuses_patched(save, save_bytes, 0, 1, 0xff) && refuses_patched(save, save_bytes, 0, 1, static_cast<unsigned>(SaveType::flash_256k)),
          "sauvegarde : type connu, données de sa taille");
    geometry::PackedCommands packed;
    geometry::PolygonAssembler assembler;
    check(refuses_patched(packed, bytes_of(packed), 4, 4, 5) && refuses_patched(assembler, bytes_of(assembler), 48, 4, 4),
          "géométrie : commandes groupées, primitive de 0 à 3");
    // Tube de 5 commandes, écrit en entier : refusé par la seule borne de 4.
    std::vector<std::uint8_t> pipe(4 + 5 * 5 + 4);  // taille 5, 5 × (commande, paramètre), FIFO vide
    pipe[3] = 5;
    for (unsigned entry = 0; entry < 5; ++entry) pipe[4 + entry * 5] = 0x10;
    geometry::CommandFifo fifo;
    check(throws(pipe, fifo), "géométrie : tube de 4 commandes au plus");
    Machine machine{small_rom()};
    check(refuses_patched(machine.bus9, bytes_of(machine.bus9), 0, 1, 11) && refuses_patched(machine.bus7, bytes_of(machine.bus7), 0, 1, 11),
          "bus : région mémoire connue");
}

// Index sur 4 octets (constructions 32 bits) : 4 octets de moins par index,
// mêmes bornes, même contenu une fois relu.
void index_width_test() {
    MainMemoryDisplay display;
    const auto narrow = bytes_of(display, 4);
    check(narrow.size() + 8 == bytes_of(display).size() && refuses_patched(display, narrow, 1024, 4, MainMemoryDisplay::capacity, 4) &&
              refuses_patched(display, narrow, 1028, 4, MainMemoryDisplay::capacity + 1, 4) &&
              !refuses_patched(display, narrow, 1028, 4, MainMemoryDisplay::capacity, 4),
          "FIFO de la RAM principale, index sur 4 octets");
    InterruptController irq9{irq::arm9_bits};
    InterruptController irq7{irq::arm7_bits};
    Ipc ipc{irq9, irq7};
    const auto wide = bytes_of(ipc);
    const auto ipc_narrow = bytes_of(ipc, 4);
    check(ipc_narrow.size() + 16 == wide.size() && refuses_patched(ipc, ipc_narrow, 88, 4, 16, 4) &&
              refuses_patched(ipc, ipc_narrow, 92, 4, 17, 4),
          "FIFO de l'IPC, index sur 4 octets");
    check(reads(ipc, ipc_narrow, 4) && bytes_of(ipc) == wide, "relu sur 4 octets, réécrit sur 8 à l'identique");
}

bool refused(const std::vector<std::uint8_t>& rom, const std::vector<std::uint8_t>& state) {
    Machine machine{rom};
    try {
        machine.load_state(state);
    } catch (const ravenemu::SaveStateError&) {
        return true;
    }
    return false;
}

// Format v1 : les six index de l'IPC et de la RAM principale sur 8 octets
// (constructions 64 bits) ou sur 4 (32 bits). Toute construction relit les deux.
void layouts_test() {
    const auto rom = small_rom();
    Machine machine{rom};
    machine.bus9.write32(0x0400'0184U, 0x8008U);  // FIFO de l'IPC : deux mots vers l'ARM7
    machine.bus9.write32(0x0400'0188U, 0x1234'5678U);
    machine.bus9.write32(0x0400'0188U, 0x9abc'def0U);
    machine.run_frame();
    machine.run_for(1234);
    const auto wide = machine.save_state(8);
    const auto narrow = machine.save_state(4);
    check(narrow.size() + 24 == wide.size() && machine.save_state() == (sizeof(std::size_t) == 8 ? wide : narrow),
          "six index : 24 octets de moins sur 4 octets ; la disposition native par défaut");
    Machine from_narrow{rom};
    from_narrow.load_state(narrow);
    Machine from_wide{rom};
    from_wide.load_state(wide);
    check(from_narrow.save_state(8) == wide && from_wide.save_state(4) == narrow, "les deux dispositions relues à l'identique");
    machine.run_frame();
    from_narrow.run_frame();
    from_wide.run_frame();
    check(from_narrow.save_state() == machine.save_state() && from_wide.save_state() == machine.save_state(), "même suite");
    auto truncated = narrow;
    truncated.pop_back();
    auto padded = wide;
    padded.push_back(0);
    check(refused(rom, truncated) && refused(rom, padded), "ni l'une ni l'autre : refusé");
}

void audio_test() {
    const auto rom = small_rom();
    Machine source{rom};
    const auto saved = source.save_state();
    Machine target{rom};
    target.bus7.write32(0x0400'0500U, 0x807fU);
    target.run_frame();
    const auto produced = !target.audio().empty();
    target.load_state(saved);
    check(produced && target.audio().empty(), "chargement : le son pas encore retiré est vidé");
}

} // namespace

int main() {
    field_checks_test();
    index_width_test();
    layouts_test();
    audio_test();
    round_trip_test();
    rejection_test();
    return 0;
}
