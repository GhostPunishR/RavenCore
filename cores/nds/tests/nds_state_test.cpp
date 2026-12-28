#include "cartridge/save_memory.hpp"
#include "ppu/geometry/command_fifo.hpp"
#include "ppu/geometry/polygon_assembler.hpp"
#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/lcd_timing.hpp"
#include "ppu/main_memory_display.hpp"
#include "ipc/ipc.hpp"
#include "machine/machine.hpp"
#include "rtc/real_time_clock.hpp"
#include "apu/sound.hpp"
#include "spi/touch_screen.hpp"
#include "ravenemu/ima_adpcm.hpp"
#include "ravenemu/state_archive.hpp"
#include "timers/timers.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <initializer_list>
#include <vector>

// Archives des états instantanés (ravenemu/state_archive.hpp) : chaque type
// écrit puis relu à l'identique, et les états faux refusés sans lecture hors
// des limites.
namespace {

using namespace ravenemu::nds;
namespace state = ravenemu::state;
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
    ravenemu::ima::State adpcm;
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

// Tube puis FIFO de la géométrie : taille sur 4 octets, puis (commande,
// paramètre) par entrée.
std::vector<std::uint8_t> geometry_queue(std::initializer_list<std::uint8_t> pipe, std::initializer_list<std::uint8_t> fifo) {
    std::vector<std::uint8_t> bytes;
    for (const auto& part : {pipe, fifo}) {
        const auto size = static_cast<std::uint32_t>(part.size());
        for (unsigned shift : {24U, 16U, 8U, 0U}) bytes.push_back(static_cast<std::uint8_t>(size >> shift));
        for (const auto command : part) bytes.insert(bytes.end(), {command, 0, 0, 0, 0});
    }
    return bytes;
}

void geometry_checks_test() {
    geometry::PackedCommands idle;
    const auto idle_bytes = bytes_of(idle);
    check(reads(idle, idle_bytes) && refuses_patched(idle, idle_bytes, 8, 4, 1) && refuses_patched(idle, idle_bytes, 12, 4, 1),
          "commandes groupées : ni index ni paramètre attendu sans commande");
    // MTX_MODE seul dans son mot, qui attend son paramètre : commandes, nombre, index, reste.
    geometry::PackedCommands waiting;
    waiting.write(0x10, [](geometry::Entry) {});
    const auto waiting_bytes = bytes_of(waiting);
    check(reads(waiting, waiting_bytes) && refuses_patched(waiting, waiting_bytes, 0, 1, 0x00) &&
              refuses_patched(waiting, waiting_bytes, 8, 4, 1) && refuses_patched(waiting, waiting_bytes, 12, 4, 2) &&
              !refuses_patched(waiting, waiting_bytes, 12, 4, 0),
          "commandes groupées : commande connue, paramètres de la commande en cours seulement");
    // MTX_MODE puis COLOR : une commande inconnue plus loin dans le groupe ;
    // le groupe réduit à MTX_MODE, l'index au-delà, sur COLOR.
    geometry::PackedCommands pair;
    pair.write(0x2010, [](geometry::Entry) {});
    const auto pair_bytes = bytes_of(pair);
    auto single = pair_bytes;
    single[7] = 1;  // nombre de commandes
    check(reads(pair, pair_bytes) && refuses_patched(pair, pair_bytes, 1, 1, 0x00) && reads(pair, single) &&
              refuses_patched(pair, single, 8, 4, 1),
          "commandes groupées : toutes connues, index d'une commande du groupe");
    geometry::CommandFifo fifo;
    check(!throws(geometry_queue({0x10, 0x11, 0x12, 0x15}, {0x72}), fifo) && throws(geometry_queue({0x00}, {}), fifo) &&
              throws(geometry_queue({0x10}, {0x1d}), fifo),
          "file de la géométrie : commandes connues seulement");
    check(throws(geometry_queue({}, {0x10}), fifo), "file de la géométrie : FIFO derrière un tube vide");
}

// Un test qui attend derrière SWAP_BUFFERS : GXSTAT le dit occupé après la
// lecture comme avant, puis libre une fois sa réponse donnée.
void queued_test_test() {
    const auto rom = small_rom();
    const auto busy = [](Machine& machine) { return (machine.bus9.read32(0x0400'0600U) & 1U) != 0; };
    Machine source{rom};
    source.bus9.write32(0x0400'0540U, 0);
    for (unsigned parameter = 0; parameter < 3; ++parameter) source.bus9.write32(0x0400'05c0U, 0);
    const auto saved = source.save_state();
    Machine target{rom};
    check(busy(source) && !busy(target), "BOX_TEST derrière SWAP_BUFFERS : occupé");
    target.load_state(saved);
    check(busy(target), "état relu : le test attend toujours");
    target.run_frame();
    target.run_frame();
    check(!busy(target) && (target.bus9.read32(0x0400'0600U) & 2U) != 0, "après le V-Blank : la réponse, et le moteur libre");
    target.load_state(Machine{rom}.save_state());
    check(!busy(target), "état sans test en file : libre");
}

void timing_checks_test() {
    InterruptController irq9{irq::arm9_bits};
    Timers timers{irq9};
    const auto timer_bytes = bytes_of(timers);  // 4 × (rechargement, contrôle, compteur, reste), puis la date
    check(refuses_patched(timers, timer_bytes, 4, 4, 0x10000) && !refuses_patched(timers, timer_bytes, 4, 4, 0xffff) &&
              refuses_patched(timers, timer_bytes, 8, 8, 1024) && !refuses_patched(timers, timer_bytes, 8, 8, 1023),
          "timers : compteur de 16 bits, reste du prédiviseur sous 1024");
    Sound sound;
    const auto sound_bytes = bytes_of(sound);
    // Fin de l'état : rampe du biais (départ, arrivée, début, pas, en cours), puis la date du son.
    const auto ramp = sound_bytes.size() - 33;
    auto active = sound_bytes;
    active[ramp + 24] = 1;
    check(reads(sound, active) && refuses_patched(sound, active, ramp + 16, 8, 0) &&
              !refuses_patched(sound, sound_bytes, ramp + 16, 8, 0),
          "rampe du biais : un pas nul seulement hors d'une rampe en cours");
    check(refuses_patched(sound, active, ramp, 4, 0x400) && refuses_patched(sound, active, ramp + 4, 4, 0x400) &&
              !refuses_patched(sound, active, ramp, 4, 0x3ff) && !refuses_patched(sound, active, ramp + 4, 4, 0x3ff),
          "rampe du biais : biais de 10 bits");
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

enum class Lag { none, lcd, sound, timers9, timers7, arm9, arm7 };

// Une machine neuve (dates à 0) portée d'un coup à `now` : écran redémarré,
// son, timers et CPU rattrapés, sauf `lag` ; puis `change`. Son état est-il relu ?
template <class Change>
bool dates_accepted(const std::vector<std::uint8_t>& rom, Cycles now, Lag lag, Change change) {
    Machine machine{rom};
    auto& hw = machine.hw;
    hw.now = now;
    if (lag != Lag::lcd) hw.lcd.start(hw.scheduler, now);
    if (lag != Lag::sound) hw.sound.run(now);
    if (lag != Lag::timers9) hw.timers9.advance(now);
    if (lag != Lag::timers7) hw.timers7.advance(now);
    if (lag != Lag::arm9) hw.arm9_cycles = 2 * now;
    if (lag != Lag::arm7) hw.arm7_cycles = now;
    change(hw);
    return !refused(rom, machine.save_state());
}

bool dates_accepted(const std::vector<std::uint8_t>& rom, Cycles now, Lag lag) {
    return dates_accepted(rom, now, lag, [](Hardware&) {});
}

// Dates d'un état : au plus une image de retard sur `now` (un échantillon pour
// le son), l'événement d'écran de la phase en cours dans la ligne qui suit,
// aucune date démesurée.
void dates_test() {
    const auto rom = small_rom();
    constexpr auto frame = LcdTiming::frame_cycles;
    constexpr auto now = 2 * frame;
    check(dates_accepted(rom, now, Lag::none), "dates rattrapées : relu");
    for (const auto lag : {Lag::lcd, Lag::sound, Lag::timers9, Lag::timers7, Lag::arm9, Lag::arm7})
        check(!dates_accepted(rom, now, lag), "date restée deux images en arrière : refusé");
    check(dates_accepted(rom, 1023, Lag::sound) && !dates_accepted(rom, 1024, Lag::sound), "son : moins d'un échantillon de retard");
    const auto timers9 = [](Cycles at) { return [at](Hardware& hw) { hw.timers9.advance(at); }; };
    const auto timers7 = [](Cycles at) { return [at](Hardware& hw) { hw.timers7.advance(at); }; };
    check(dates_accepted(rom, now, Lag::timers9, timers9(now - frame)) && !dates_accepted(rom, now, Lag::timers9, timers9(now - frame - 1)) &&
              dates_accepted(rom, now, Lag::timers7, timers7(now - frame)) && !dates_accepted(rom, now, Lag::timers7, timers7(now - frame - 1)),
          "timers : une image de retard au plus");
    const auto arm9 = [](Cycles cycles) { return [cycles](Hardware& hw) { hw.arm9_cycles = cycles; }; };
    const auto arm7 = [](Cycles cycles) { return [cycles](Hardware& hw) { hw.arm7_cycles = cycles; }; };
    check(dates_accepted(rom, now, Lag::none, arm9(2 * (now - frame))) && !dates_accepted(rom, now, Lag::none, arm9(2 * (now - frame) - 1)) &&
              dates_accepted(rom, now, Lag::none, arm7(now - frame)) && !dates_accepted(rom, now, Lag::none, arm7(now - frame - 1)),
          "CPU : une image de retard au plus");
    const auto lcd = [](Cycles start, Cycles event) {
        return [start, event](Hardware& hw) {
            hw.lcd.start(hw.scheduler, start);
            hw.scheduler.schedule(Event::lcd, event);
        };
    };
    check(dates_accepted(rom, now, Lag::none, lcd(now, now + LcdTiming::line_cycles)) &&
              !dates_accepted(rom, now, Lag::none, lcd(now + 1, now + 1 + LcdTiming::line_cycles)) &&
              !dates_accepted(rom, now, Lag::none, lcd(now - 1, now - 1)) && !dates_accepted(rom, now, Lag::none, lcd(now, now + 1)),
          "écran : l'événement de la phase en cours, dans la ligne qui suit");
    constexpr auto limit = Cycles{1} << 60U;
    check(dates_accepted(rom, now, Lag::none, timers9(limit)) && !dates_accepted(rom, now, Lag::none, timers9(limit + 1)) &&
              dates_accepted(rom, now, Lag::none, timers7(limit)) && !dates_accepted(rom, now, Lag::none, timers7(limit + 1)) &&
              dates_accepted(rom, now, Lag::none, arm9(2 * limit + 1)) && !dates_accepted(rom, now, Lag::none, arm9(2 * limit + 2)) &&
              dates_accepted(rom, now, Lag::none, arm7(limit)) && !dates_accepted(rom, now, Lag::none, arm7(limit + 1)),
          "dates en avance : sous 2^60 cycles");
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
    geometry_checks_test();
    queued_test_test();
    timing_checks_test();
    layouts_test();
    dates_test();
    audio_test();
    round_trip_test();
    rejection_test();
    return 0;
}
