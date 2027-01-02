#include "apu/adpcm_decoder.hpp"
#include "apu/sample_queue.hpp"
#include "apu/sound_processor.hpp"
#include "apu/voice_filter.hpp"
#include "check.hpp"
#include "service_client.hpp"
#include "state_copy.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <vector>

/** Le son : décodage, tampons, filtres, voix et dialogue avec le processeur sonore. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

void adpcm_test() {
    check(AdpcmDecoder::bytes(0) == 0 && AdpcmDecoder::bytes(1) == 2 && AdpcmDecoder::bytes(2) == 2 && AdpcmDecoder::bytes(3) == 3 &&
              AdpcmDecoder::bytes(14) == 8 && AdpcmDecoder::bytes(15) == 10,
          "place des échantillons compressés");
    AdpcmDecoder decoder;
    // Sans prévision, seuls comptent le code et l'échelle : ici 1 << 4.
    const std::array<std::uint8_t, 16> flat{0x04, 0x17, 0x8f, 0, 0, 0, 0, 0, 0x10, 0x11, 0, 0, 0, 0, 0, 0};
    const std::array expected{16, 7 * 16, -8 * 16, -16, 0};
    for (std::uint32_t index = 0; index < expected.size(); ++index)
        check(decoder.next(flat, index) == expected[index], "écart n° " + std::to_string(index));
    // Deuxième prévision : 1 × le précédent, soit une somme qui repart de l'historique.
    std::array<std::int16_t, 16> coefficients{};
    coefficients[2] = 2048;
    decoder.set_coefficients(coefficients);
    decoder.set_history({100, 0});
    check(decoder.next(flat, 14) == 101 && decoder.next(flat, 15) == 102 && decoder.next(flat, 16) == 102, "somme depuis l'historique");
    coefficients[2] = 0;
    coefficients[3] = -2048;  // l'opposé de l'avant-dernier
    decoder.set_coefficients(coefficients);
    decoder.set_history({0, 1000});
    check(decoder.next(flat, 16) == -1000, "avant-dernier échantillon");
    // La valeur la plus forte s'arrête aux bornes de 16 bits.
    coefficients[2] = 0x7fff;
    decoder.set_coefficients(coefficients);
    decoder.set_history({0x7fff, 0});
    check(decoder.next(flat, 16) == 0x7fff, "valeur bornée");
}

// Suite d'échantillons de 16 bits en mémoire, à partir d'une adresse physique.
void place(PhysicalMemory& memory, std::uint32_t address, const std::vector<std::int16_t>& samples) {
    const auto bytes = memory.range(address, static_cast<std::uint32_t>(samples.size() * 2));
    std::memcpy(bytes.data(), samples.data(), bytes.size());
}

std::vector<int> left_samples(SampleQueue& queue, std::size_t count) {
    std::vector<int> values;
    for (std::size_t index = 0; index < count; ++index) {
        const auto sample = queue.next();
        if (!sample) break;
        values.push_back(sample->left);
    }
    return values;
}

void queue_test() {
    PhysicalMemory memory;
    place(memory, fcram_begin, {10, 20, 30, 40, 50, 60});
    SampleQueue queue{memory};
    queue.set_format(0x5);  // un canal, 16 bits
    check(!queue.next() && queue.empty(), "file vide");
    queue.start({fcram_begin, 2, {}, false, 1});
    // Ajoutés dans le désordre : ils se jouent selon leur numéro.
    queue.add({fcram_begin + 8, 2, {}, false, 3});
    queue.add({fcram_begin + 4, 2, {}, false, 2});
    check(queue.current_id() == 1 && left_samples(queue, 3) == std::vector{10, 20, 30} && queue.current_id() == 2 && queue.last_id() == 1 &&
              queue.position() == 1,
          "tampon suivant");
    check(left_samples(queue, 9) == std::vector{40, 50, 60} && queue.empty() && queue.last_id() == 3, "fin des tampons");

    queue.set_format(0x6);  // deux canaux, 16 bits
    queue.start({fcram_begin, 3, {}, true, 4});
    const auto first = queue.next();
    check(first && first->left == 10 && first->right == 20 && left_samples(queue, 4) == std::vector{30, 50, 10, 30}, "stéréo en boucle");
    const auto moves = queue.moves();
    queue.clear();
    check(queue.empty() && queue.last_id() == 0 && queue.moves() != moves, "file vidée");

    queue.set_format(0x1);  // un canal, 8 bits
    memory.range(fcram_begin, 2)[0] = 0x80;
    queue.start({fcram_begin, 1, {}, false, 1});
    check(left_samples(queue, 2) == std::vector{-32768}, "8 bits");
    // Hors de la mémoire, vide ou démesuré : passé sans être joué.
    queue.start({0x1234, 10, {}, false, 2});
    queue.add({fcram_begin, 0, {}, false, 3});
    queue.add({fcram_begin, 0xffff'ffff, {}, false, 4});
    check(queue.empty() && !queue.next() && queue.last_id() == 4, "tampons impossibles");
    queue.start({fcram_begin + fcram_size - 4, 4, {}, false, 0xffff});
    queue.set_format(0x5);  // le même tampon dépasse maintenant la mémoire
    check(queue.empty() && !queue.next(), "format changé en cours de tampon");
    queue.add({fcram_begin, 1, {}, false, 0xfffe});
    queue.add({fcram_begin + 2, 1, {}, false, 1});
    queue.add({fcram_begin + 4, 1, {}, false, 0xffff});
    check(left_samples(queue, 9) == std::vector{0x80 + 0, 30, 20}, "les numéros tournent");
}

void filter_test() {
    VoiceFilter filter;
    filter.set_simple({0x4000, 0x4000});  // la moitié de l'entrée et de la sortie d'avant
    filter.set_second_order({0, 0, 0x4000, 0, 0});  // l'entrée d'il y a deux échantillons
    check(filter.apply(0, 1000) == 1000, "filtres éteints");
    filter.enable(true, false);
    check(filter.apply(0, 1000) == 500 && filter.apply(0, 1000) == 750 && filter.apply(1, 1000) == 500, "filtre simple, par canal");
    filter.clear();
    filter.enable(false, true);
    check(filter.apply(0, 7) == 0 && filter.apply(0, 8) == 0 && filter.apply(0, 9) == 7 && filter.apply(0, 9) == 8, "second ordre");
    filter.set_second_order({0, 0x7fff, 0, 0, 0x4000});
    filter.clear();
    for (int index = 0; index < 20; ++index) static_cast<void>(filter.apply(0, 30000));
    check(filter.apply(0, 30000) == 0x7fff, "sortie bornée");
}

// Un programme qui joue du son, comme le fait libctru.
class SoundClient {
public:
    SoundClient() : dsp_(client.open("dsp::DSP")) {
        event = std::make_shared<Event>(Reset::sticky);
        const auto handle = client.kernel().handles.add(event);
        check(client.send(*dsp_, 0x11, {0x300, 0xff, 0xff, 0x300 << 4U | 0xaU, buffer}) == 0 && client.word(2) == 1, "programme chargé");
        check(client.send(*dsp_, 0x15, {2, 2, 0, handle}) == 0, "événement inscrit");
        check(client.send(*dsp_, 0x16) == 0 && client.object<Event>(3) != nullptr, "sémaphore");
        order(0);
        check(event->signaled, "réponse annoncée");
        client.expect_reply(buffer, 2);
        check(client.send(*dsp_, 0x10, {2, 0, 2}) == 0 && client.word(2) == 2, "nombre de zones");
        const auto count = client.read(buffer) & 0xffffU;
        client.expect_reply(buffer, count * 2);
        check(count == 15, "pas plus d'adresses qu'un jeu n'a de place");
        check(client.send(*dsp_, 0x10, {2, 0, count * 2}) == 0 && client.word(2) == count * 2, "adresses des zones");
        for (std::uint32_t index = 0; index < 7; ++index) {
            const auto address = client.read(buffer + (index & ~1U) * 2U) >> (index % 2 * 16U) & 0xffffU;
            for (const std::uint32_t half : {0U, 0x1'0000U}) {
                check(client.send(*dsp_, 0xc, {address | half}) == 0, "adresse convertie");
                zones_[index][half != 0] = client.word(2);
            }
        }
        check(client.send(*dsp_, 0x10, {2, 0, 2}) == 0 && client.word(2) == 0, "tube vide");
    }

    void order(std::uint32_t command) {
        client.write(buffer, command);
        check(client.send(*dsp_, 0xd, {2, 4, 4 << 14U | 0x402U, buffer}) == 0, "ordre");
    }
    [[nodiscard]] std::uint32_t zone(SoundZone which) const { return zones_[static_cast<std::size_t>(which)][frame % 2]; }
    [[nodiscard]] std::uint32_t voice(std::size_t offset) const { return zone(SoundZone::voices) + static_cast<std::uint32_t>(offset); }
    void write16(std::uint32_t address, std::uint32_t value) {
        client.kernel().memory.space().write(address, static_cast<std::uint16_t>(value));
    }
    [[nodiscard]] std::uint32_t read16(std::uint32_t address) { return client.kernel().memory.space().read<std::uint16_t>(address); }
    void change(std::uint32_t changes) { client.write(voice(0), client.read(voice(0)) | changes); }

    void set_volumes(float left, float right, float back_left = 0) {
        client.write(voice(voice_field::volumes), std::bit_cast<std::uint32_t>(left));
        client.write(voice(voice_field::volumes) + 4, std::bit_cast<std::uint32_t>(right));
        client.write(voice(voice_field::volumes) + 8, std::bit_cast<std::uint32_t>(back_left));
        change(voice_change::direct_volumes);
    }
    void set_rate(float rate, std::uint32_t interpolation) {
        client.write(voice(voice_field::rate), std::bit_cast<std::uint32_t>(rate));
        client.kernel().memory.space().write(voice(voice_field::interpolation), static_cast<std::uint8_t>(interpolation));
        change(voice_change::rate | voice_change::interpolation);
    }
    void play(std::uint32_t physical, std::uint32_t count, std::uint32_t id, std::uint32_t options = 0) {
        client.write(voice(voice_field::first_buffer), std::rotl(physical, 16));
        client.write(voice(voice_field::first_buffer) + 4, std::rotl(count, 16));
        write16(voice(voice_field::format), 0x5);
        write16(voice(voice_field::first_options), options);
        write16(voice(voice_field::first_id), id);
        write16(voice(voice_field::playing), 1);
        change(voice_change::first_buffer | voice_change::format | voice_change::playing);
    }
    // Ajoute un tampon à la suite, dans la place n° `slot`.
    void add(std::uint32_t slot, std::uint32_t physical, std::uint32_t count, std::uint32_t id) {
        const auto entry = voice(voice_field::buffers) + slot * static_cast<std::uint32_t>(buffer_field::size);
        client.write(entry, std::rotl(physical, 16));
        client.write(entry + 4, std::rotl(count, 16));
        write16(entry + 0x10, id);
        write16(voice(voice_field::new_buffers), read16(voice(voice_field::new_buffers)) | 1U << slot);
        change(voice_change::queue);
    }
    // Donne ses réglages au processeur sonore.
    void submit() {
        write16(zone(SoundZone::counter), frame);
        ++frame;
    }
    [[nodiscard]] std::uint32_t status(std::size_t offset) {
        return read16(zone(SoundZone::voice_status) + static_cast<std::uint32_t>(offset));
    }
    [[nodiscard]] Service& service() { return *dsp_; }

    Client client;
    std::shared_ptr<Event> event;
    std::uint32_t frame{4};

private:
    std::shared_ptr<Service> dsp_;
    std::array<std::array<std::uint32_t, 2>, 7> zones_{};
};

// Une console, un programme, et le processeur sonore conduit trame par trame.
struct Player {
    SoundClient program;
    SoundProcessor processor{program.client.kernel().memory.physical()};
    Player() { processor.start(); }
};

constexpr std::uint32_t samples_at = fcram_begin + 0x10'0000;

void voice_test() {
    Player player;
    auto& program = player.program;
    std::vector<std::int16_t> ramp(400);
    for (std::size_t index = 0; index < ramp.size(); ++index) ramp[index] = static_cast<std::int16_t>(index + 1);
    place(program.client.kernel().memory.physical(), samples_at, ramp);

    check(player.processor.render()[0].left == 0 && program.status(voice_status::flags) == 0, "rien avant la première trame");
    program.set_volumes(1, 2, 0.5F);
    program.set_rate(1, 2);
    program.play(samples_at, 200, 1);
    program.add(0, samples_at + 400, 200, 2);
    program.submit();
    auto frame = player.processor.render();
    check(frame[0].left == 1 && frame[0].right == 2 && frame[9].left == 15 && frame[9].right == 20 && frame[159].left == 240,
          "volumes et voie arrière");
    check(program.status(voice_status::flags) == (voice_status::playing | voice_status::moved) && program.status(voice_status::current_id) == 1,
          "état : joue le premier tampon");
    check(program.read16(program.zone(SoundZone::output) + 36) == 15 && program.read16(program.zone(SoundZone::output) + 38) == 20,
          "son rendu au programme");
    program.submit();
    frame = player.processor.render();
    check(frame[0].right == 322 && frame[39].right == 400 && frame[40].right == 402 && frame[159].right == 640, "tampons enchaînés");
    check(program.status(voice_status::flags) == (voice_status::playing | voice_status::moved) && program.status(voice_status::current_id) == 2 &&
              program.status(voice_status::last_id) == 1,
          "état : passé au suivant");
    program.submit();
    frame = player.processor.render();
    check(frame[79].right == 800 && frame[80].right == 0, "fin du son");
    check(program.status(voice_status::flags) == voice_status::moved && program.status(voice_status::current_id) == 0 &&
              program.status(voice_status::last_id) == 2,
          "état : fini");
    // Sans nouvelle trame du programme, l'annonce reste : il ne l'a pas encore lue.
    static_cast<void>(player.processor.render());
    check(program.status(voice_status::flags) == voice_status::moved, "annonce gardée");
    program.submit();
    static_cast<void>(player.processor.render());
    check(program.status(voice_status::flags) == 0, "annonce lue");

    // Un tampon plus court qu'une trame commence et finit entre deux lectures.
    program.play(samples_at, 10, 3);
    program.submit();
    static_cast<void>(player.processor.render());
    check(program.status(voice_status::flags) == voice_status::moved && program.status(voice_status::last_id) == 3, "tampon court annoncé");
}

void generation_test() {
    Player player;
    auto& program = player.program;
    place(program.client.kernel().memory.physical(), samples_at, std::vector<std::int16_t>(4000, 1000));
    program.set_volumes(1, 1);
    program.set_rate(1, 1);
    program.play(samples_at, 4000, 1);
    program.submit();
    check(player.processor.render()[100].left == 1000, "la voix joue");
    // Le programme oublie ses tampons : la voix se tait, et rend la nouvelle génération.
    program.write16(program.voice(voice_field::generation), 7);
    program.write16(program.voice(voice_field::playing), 0);
    program.change(voice_change::generation | voice_change::playing);
    program.submit();
    check(player.processor.render()[0].left == 0 && program.status(voice_status::generation) == 7 &&
              (program.status(voice_status::flags) & 0xffU) == 0,
          "tampons oubliés");
    // Retour aux valeurs de départ : la génération reste, les volumes sont nuls.
    program.play(samples_at, 4000, 1);
    program.change(voice_change::reset);
    program.submit();
    check(player.processor.render()[100].left == 0 && program.status(voice_status::generation) == 7 &&
              program.status(voice_status::current_id) == 1,
          "voix remise à neuf");
}

void master_test() {
    Player player;
    auto& program = player.program;
    place(program.client.kernel().memory.physical(), samples_at, std::vector<std::int16_t>(4000, 1000));
    const auto set_master = [&](float volume, std::uint32_t mode) {
        const auto master = program.zone(SoundZone::master);
        program.client.write(master + 4, std::bit_cast<std::uint32_t>(volume));
        program.write16(master + 0x16, mode);
        program.client.write(master, master_field::volume_changed | master_field::output_mode_changed);
    };
    program.set_volumes(1, 3);
    program.set_rate(0.5F, 1);
    program.play(samples_at, 4000, 1);
    set_master(0.5F, 1);
    program.submit();
    auto frame = player.processor.render();
    check(frame[50].left == 500 && frame[50].right == 1500, "volume général");
    check(program.client.read(program.zone(SoundZone::master)) == 0, "réglages de l'autre moitié intacts");
    set_master(0.5F, 0);
    program.submit();
    frame = player.processor.render();
    check(frame[50].left == 1000 && frame[50].right == 1000, "un seul haut-parleur");
    set_master(200, 1);
    program.submit();
    check(player.processor.render()[50].left == 0x7fff, "son borné");
    set_master(std::numeric_limits<float>::quiet_NaN(), 1);
    program.submit();
    check(player.processor.render()[50].left == 0, "volume qui n'est pas un nombre");
}

// Un son grave lu à une autre vitesse garde sa forme.
void interpolation_test() {
    for (const std::uint32_t kind : {0U, 1U, 2U}) {
        Player player;
        auto& program = player.program;
        std::vector<std::int16_t> wave(2000);
        const auto value = [](double position) { return 20000 * std::sin(position * 0.05); };
        for (std::size_t index = 0; index < wave.size(); ++index) wave[index] = static_cast<std::int16_t>(std::lround(value(static_cast<double>(index))));
        place(program.client.kernel().memory.physical(), samples_at, wave);
        program.set_volumes(1, 1);
        program.set_rate(0.75F, kind);
        program.play(samples_at, 2000, 1);
        program.submit();
        const auto frame = player.processor.render();
        double worst = 0;
        // Avant le son, il n'y a que du silence : la courbe s'en ressent au premier point.
        for (std::size_t index = 2; index < frame.size(); ++index)
            worst = std::max(worst, std::abs(frame[index].left - value(static_cast<double>(index) * 0.75)));
        check(worst < std::array{4.0, 10.0, 1010.0}[kind], "interpolation n° " + std::to_string(kind) + " : " + std::to_string(worst));
    }
}

void hostile_test() {
    Player player;
    auto& program = player.program;
    auto& space = program.client.kernel().memory.space();
    // Une moitié entière de n'importe quoi, puis les vitesses extrêmes.
    std::uint32_t state = 0x1234'5678;
    for (int round = 0; round < 40; ++round) {
        for (std::uint32_t offset = 0; offset < 24 * voice_field::size; offset += 4) {
            state = state * 1'664'525U + 1'013'904'223U;
            space.write(program.voice(offset), state ^ state >> 13U);
        }
        program.submit();
        static_cast<void>(player.processor.render());
    }
    for (const float rate : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0F, 0.0F, 1.0e30F}) {
        program.set_rate(rate, 0);
        program.play(samples_at, 3, 1, 2);
        program.submit();
        static_cast<void>(player.processor.render());
    }
    auto& dsp = program.service();
    check(result::failed(program.client.send(dsp, 0xc, {0x2'0000})), "adresse hors de la mémoire du processeur sonore");
    check(result::failed(program.client.send(dsp, 0x15, {3, 2, 0, 0})) && result::failed(program.client.send(dsp, 0x15, {2, 8, 0, 0})),
          "interruption inconnue");
    check(result::failed(program.client.send(dsp, 0x15, {2, 2, 0, 0x1234})), "poignée inconnue");
    check(result::failed(program.client.send(dsp, 0x999)), "commande inconnue");
}

void stop_test() {
    SoundClient program;
    auto& dsp = program.service();
    check(program.client.send(dsp, 0x2, {0}) == 0 && program.client.word(2) == 0, "pas encore arrêté");
    program.event->signaled = false;
    program.client.console().run_frame({});
    check(program.event->signaled, "fin de trame annoncée");
    program.order(1);
    check(program.client.send(dsp, 0x2, {0}) == 0 && program.client.word(2) == 1, "arrêt annoncé");
    check(program.client.send(dsp, 0x1, {0}) == 0 && program.client.word(2) == 1, "arrêt confirmé");
    program.event->signaled = false;
    program.client.console().run_frame({});
    check(!program.event->signaled, "plus de trame après l'arrêt");
    check(program.client.send(dsp, 0x15, {2, 2, 0, 0}) == 0 && program.client.send(dsp, 0x12) == 0, "programme retiré");
}

// Par la console entière : chaque image a sa part de son, sans trou.
void console_test() {
    SoundClient program;
    place(program.client.kernel().memory.physical(), samples_at, std::vector<std::int16_t>(4000, 1000));
    program.set_volumes(1, 1);
    program.set_rate(1, 1);
    program.play(samples_at, 4000, 1);
    program.submit();
    std::size_t total = 0, loud = 0;
    for (int image = 0; image < 200; ++image) {
        program.client.console().run_frame({});
        const auto& sound = program.client.console().sound();
        check(sound.size() == 547 || sound.size() == 548, "son d'une image");
        total += sound.size();
        for (const auto& sample : sound) loud += sample.left != 0;
    }
    check(total == 200 * Console::cycles_per_frame / 8192 && loud >= 4000 && loud < 4003, "son de deux cents images");
}

void homebrew_file_test() {
    const FilePath path{u"3ds", u"dspfirm.cdc"};
    auto program = idle_program();
    Settings settings;
    settings.storage = std::make_shared<Storage>();
    { const Console console{program, settings}; }
    check(settings.storage->card().find(path) == nullptr, "rien sur la carte d'un jeu");
    program.homebrew = true;
    { const Console console{program, settings}; }
    const auto file = settings.storage->card().find(path);
    check(file && file->bytes.size() == 0x300 && file->bytes[0x100] == 'D' && file->bytes[0x105] == 3, "fichier de remplacement");
    file->bytes = {1, 2, 3};
    { const Console console{program, settings}; }
    check(settings.storage->card().find(path)->bytes.size() == 3, "fichier du joueur gardé");
}

// Au milieu d'un tampon, un autre en attente.
void state_test() {
    Player player;
    auto& program = player.program;
    auto& memory = program.client.kernel().memory.physical();
    std::vector<std::int16_t> ramp(2000);
    for (std::size_t index = 0; index < ramp.size(); ++index) ramp[index] = static_cast<std::int16_t>(index * 7 + 1);
    place(memory, samples_at, ramp);
    program.set_volumes(1, 0.5F, 0.25F);
    program.set_rate(1.3F, 0);
    program.play(samples_at, 600, 1);
    program.add(0, samples_at + 1200, 200, 2);
    program.submit();
    static_cast<void>(player.processor.render());

    SoundProcessor copy{memory};
    copy_state(player.processor, copy);
    for (int frame = 0; frame < 4; ++frame) {
        const auto expected = player.processor.render();
        const auto status = program.status(voice_status::flags);
        const auto found = copy.render();
        check(frame != 0 || status == (voice_status::playing | voice_status::moved), "le début du tampon, annoncé et pas encore lu");
        check(program.status(voice_status::flags) == status, "même annonce au programme");
        check(std::ranges::equal(expected, found, [](const auto& a, const auto& b) { return a.left == b.left && a.right == b.right; }), "même son par l'état");
        check(frame != 0 || expected[100].left != 0, "le son continue");
    }
}

} // namespace

int main() {
    state_test();
    adpcm_test();
    queue_test();
    filter_test();
    voice_test();
    generation_test();
    master_test();
    interpolation_test();
    hostile_test();
    stop_test();
    console_test();
    homebrew_file_test();
}
