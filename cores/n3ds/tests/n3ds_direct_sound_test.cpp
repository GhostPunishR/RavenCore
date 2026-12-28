#include "apu/direct_mixer.hpp"
#include "check.hpp"
#include "service_client.hpp"
#include "state_copy.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

/** Canaux directs et captures, puis « csnd:SND » demandé comme par un programme. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t native = direct_ticks_per_sample;  // un échantillon lu par échantillon rendu
using Encoding = DirectChannel::Encoding;
using Repeat = DirectChannel::Repeat;

struct Sound {
    Sound() : memory(std::make_unique<PhysicalMemory>()) {}
    void put16(std::uint32_t address, std::initializer_list<int> values) {
        for (const auto value : values) {
            const auto bytes = memory->range(address, 2);
            bytes[0] = static_cast<std::uint8_t>(value);
            bytes[1] = static_cast<std::uint8_t>(value >> 8);
            address += 2;
        }
    }
    // Le premier échantillon rendu précède le son.
    std::vector<int> play(DirectChannel& channel, std::size_t count, unsigned number = 20) {
        channel.start(number);
        check(channel.next(*memory) == 0, "avant le son");
        return more(channel, count);
    }
    std::vector<int> more(DirectChannel& channel, std::size_t count) {
        std::vector<int> result;
        while (result.size() < count) result.push_back(channel.next(*memory));
        return result;
    }
    std::unique_ptr<PhysicalMemory> memory;
};

void samples_test() {
    Sound sound;
    sound.put16(fcram_begin, {100, -200, 300, 32767});
    DirectChannel channel;
    channel.encoding = Encoding::pcm16;
    channel.repeat = Repeat::once;
    channel.first = {fcram_begin, 8};
    channel.set_period(native);
    check(sound.play(channel, 6) == std::vector{100, -200, 300, 32767, 0, 0} && !channel.active(), "une fois");
    channel.holds = true;
    check(sound.play(channel, 6) == std::vector{100, -200, 300, 32767, 32767, 32767}, "dernier échantillon tenu");
    channel.stop();
    check(channel.next(*sound.memory) == 0, "arrêté");
    channel.holds = false;
    channel.set_period(native * 2);
    check(sound.more(channel, 1)[0] == 0, "toujours arrêté");
    channel.start(20);
    static_cast<void>(sound.more(channel, 2));
    check(sound.more(channel, 4) == std::vector{100, 100, -200, -200}, "deux fois plus lent");
    channel.interpolates = true;
    channel.start(20);
    static_cast<void>(sound.more(channel, 4));
    check(sound.more(channel, 4) == std::vector{100, -50, -200, 50}, "interpolé");

    // Une boucle, dont le second bloc peut changer pendant le son.
    channel = {};
    channel.encoding = Encoding::pcm8;
    channel.repeat = Repeat::loop;
    channel.first = {fcram_begin + 0x100, 3};
    channel.loop = {fcram_begin + 0x101, 2};
    channel.set_period(native);
    const std::array<int, 6> bytes{1, 2, 3, -4, -5, -6};
    for (std::size_t index = 0; index < bytes.size(); ++index) sound.memory->range(fcram_begin + 0x100, 6)[index] = static_cast<std::uint8_t>(bytes[index]);
    check(sound.play(channel, 6) == std::vector{256, 512, 768, 512, 768, 512}, "boucle");
    channel.loop = {fcram_begin + 0x103, 3};
    check(sound.more(channel, 5) == std::vector{768, -1024, -1280, -1536, -1024}, "boucle changée");
    channel.repeat = Repeat::manual;
    check(sound.more(channel, 3) == std::vector{-1280, -1536, 0}, "sans fin");
    channel.first = {0, 0xffff'ffff};
    check(sound.play(channel, 2) == std::vector{0, 0} && channel.active(), "hors de la mémoire");
    channel.repeat = Repeat::loop;
    channel.first = channel.loop = {};
    check(sound.play(channel, 1)[0] == 0 && !channel.active(), "boucle vide");
}

void adpcm_test() {
    Sound sound;
    const auto bytes = sound.memory->range(fcram_begin, 2);
    bytes[0] = 0x71;
    bytes[1] = 0x90;
    DirectChannel channel;
    channel.encoding = Encoding::adpcm;
    channel.repeat = Repeat::loop;
    channel.first = channel.loop = {fcram_begin, 2};
    channel.first_state = {1000, 10};
    channel.loop_state = {-1000, 10};
    channel.reloads_state = true;
    channel.set_period(native);
    ravenemu::ima::State state{1000, 10};
    std::vector<int> expected;
    for (int loop = 0; loop < 2; ++loop) {
        for (const unsigned nibble : {1U, 7U, 0U, 9U}) {
            ravenemu::ima::decode(state, nibble);
            expected.push_back(state.pcm);
        }
        state = {-1000, 10};
    }
    check(sound.play(channel, 8) == expected, "son compressé, état repris à la boucle");
    channel.reloads_state = false;
    const auto played = sound.play(channel, 5);
    check(played[3] == expected[3] && played[4] != expected[4], "état gardé à la boucle");
}

void generator_test() {
    Sound sound;
    DirectChannel channel;
    channel.encoding = Encoding::generated;
    channel.set_period(native);
    for (const auto& [duty, high] : {std::pair{0, 4}, {3, 16}, {6, 28}, {7, 0}}) {
        channel.duty = static_cast<std::uint8_t>(duty);
        const auto wave = sound.play(channel, 32, 8);
        check(std::ranges::count(wave, 0x7fff) == high && std::ranges::is_sorted(wave), "créneau");
    }
    const auto noise = sound.play(channel, 6, 15);
    check(noise == std::vector{-0x7fff, -0x7fff, -0x7fff, -0x7fff, -0x7fff, -0x7fff}, "début du bruit");
    const auto more = sound.more(channel, 1000);
    check(std::ranges::count(more, 0x7fff) > 400 && std::ranges::count(more, 0x7fff) < 600, "bruit");
    check(sound.play(channel, 2, 20) == std::vector{0, 0}, "canal sans générateur");
}

void mixer_test() {
    Sound sound;
    DirectMixer mixer{*sound.memory};
    sound.put16(fcram_begin, {8000, 30000});
    for (const unsigned number : {8U, 9U}) {
        auto& channel = mixer.channels[number];
        channel.encoding = Encoding::pcm16;
        channel.repeat = Repeat::loop_too;
        channel.first = channel.loop = {fcram_begin, 4};
        channel.set_period(native);
        channel.volume = {0x8000, 0x4000};
        channel.capture_volume = {0x4000, 0};
        channel.start(number);
    }
    auto& capture = mixer.captures[0];
    capture.address = fcram_begin + 0x100;
    capture.size = 8;
    capture.repeats = false;
    capture.set_period(native);
    capture.start();
    std::array<StereoSample, 5> frame{};
    frame[1] = {10, 20};
    mixer.mix_into(frame);
    check(frame[0].left == 0 && frame[1].left == 16010 && frame[1].right == 8020 && frame[2].left == 32767 && frame[2].right == 30000, "mélange borné");
    const auto taken = sound.memory->range(fcram_begin + 0x100, 10);
    const auto word = [&taken](std::size_t index) { return static_cast<std::int16_t>(taken[index * 2] | taken[index * 2 + 1] << 8U); };
    check(word(0) == 0 && word(1) == 8000 && word(2) == 30000 && word(3) == 8000 && word(4) == 0 && !capture.active(), "capture");
    mixer.reset();
    frame = {};
    mixer.mix_into(frame);
    check(std::ranges::all_of(frame, [](const StereoSample& sample) { return sample.left == 0 && sample.right == 0; }), "tout arrêté");
}

// Commandes écrites dans la mémoire partagée, à la façon de libctru.
class Commands {
public:
    static constexpr std::uint32_t shared = shared_area_begin, size = 0x24cc;
    Commands() : service(client.open("csnd:SND")) {
        check(client.send(*service, 0x1, {size, 0x2000, 0x2008, 0x2188, 0x2198}) == 0, "ouverture");
        check(client.object<Mutex>(3) != nullptr, "mutex");
        const auto block = client.object<MemoryBlock>(4);
        check(block != nullptr && client.kernel().memory.map_block(*block, shared, Access::read_write) == result::success, "mémoire partagée");
        check(client.send(*service, 0x5) == 0 && client.word(2) == 0xffff'ff00, "canaux du programme");
    }
    void add(std::uint32_t command, std::initializer_list<std::uint32_t> parameters) {
        if (end_ != begin_) client.write(shared + end_ - 0x20, (client.read(shared + end_ - 0x20) & 0xffff'0000U) | end_);
        client.write(shared + end_, command << 16U | 0xffffU);
        client.write(shared + end_ + 4, 0);
        auto place = shared + end_ + 8;
        for (const auto value : parameters) {
            client.write(place, value);
            place += 4;
        }
        end_ += 0x20;
    }
    void run() {
        check(client.send(*service, 0x3, {begin_}) == 0 && (client.read(shared + begin_ + 4) & 0xffU) != 0, "commandes faites");
        begin_ = end_;
    }
    bool playing(std::uint32_t channel) {
        add(0x300, {});
        run();
        return (client.read(shared + 0x2008 + (channel - 8) * 0xc) & 0xffU) != 0;
    }

    Client client;
    std::shared_ptr<Service> service;

private:
    std::uint32_t begin_{}, end_{};
};

void service_test() {
    Commands commands;
    auto& client = commands.client;
    const auto physical = client.kernel().memory.physical_address(linear);
    for (std::uint32_t index = 0; index < 0x400; ++index) client.write(linear + index * 4, 0x2000'2000);
    commands.add(0x0e, {12U | 2U << 10U | 1U << 12U | 1U << 14U | native << 16U, 0x4000'8000, 0, physical, 0, 0x1000});
    commands.run();
    check(commands.playing(12) && !commands.playing(13), "son lancé");
    std::int64_t left = 0, right = 0;
    for (int frame = 0; frame < 6; ++frame) {
        client.console().run_frame({});
        for (const auto& sample : client.console().sound()) {
            left += sample.left;
            right += sample.right;
        }
    }
    check(left == 0x800 * 0x2000 && right == left / 2 && !commands.playing(12), "deux mille échantillons, puis le silence");

    // Le même son réglé pièce par pièce, en boucle, puis arrêté.
    commands.add(0x02, {12, 1});
    commands.add(0x0a, {12, physical, 0x100});
    commands.add(0x03, {12, physical, 0x100});
    commands.add(0x04, {12, 1});
    commands.add(0x08, {12, native});
    commands.add(0x09, {12, 0x8000'8000, 0x8000});
    commands.add(0x105, {0, physical + 0x2000, 0x100});
    commands.add(0x104, {0, native});
    commands.add(0x100, {0, 1});
    commands.add(0x01, {12, 1});
    commands.run();
    for (int frame = 0; frame < 3; ++frame) client.console().run_frame({});
    check(commands.playing(12) && (client.read(Commands::shared + 0x2188) & 0xffU) == 1, "boucle et capture en marche");
    check(client.read(linear + 0x2080) == 0x2000'2000, "son capturé");
    commands.add(0x00, {12, 0});
    commands.add(0x100, {0, 0});
    commands.run();
    check(!commands.playing(12) && (client.read(Commands::shared + 0x2188) & 0xffU) == 0, "arrêtés");

    // Créneau, bruit, et son compressé avec ses états.
    commands.add(0x0f, {8U | 1U << 14U | native << 16U, 0x8000'8000, 0, 3});
    commands.add(0x10, {14U | 1U << 14U | native << 16U, 0x8000'8000, 0});
    commands.add(0x0b, {20, 0x8001, 88});
    commands.add(0x0e, {20U | 1U << 10U | 2U << 12U | 1U << 14U | native << 16U, 0, 0, physical, physical + 8, 0x100});
    commands.run();
    check(commands.playing(8) && commands.playing(14) && commands.playing(20), "trois sortes de sons");
    check(client.read(Commands::shared + 0x2008 + 12 * 0xc + 4) == 0x0058'8001, "état du son compressé");
    check(client.send(*commands.service, 0x6) == 0 && !commands.playing(8), "canaux rendus");
}

void refusals_test() {
    Commands commands;
    auto& client = commands.client;
    auto& service = *commands.service;
    check(client.send(service, 0x7) == 0 && client.word(2) == 0 && client.send(service, 0x7) == 0 && client.word(2) == 1, "deux captures");
    check(result::failed(client.send(service, 0x7)) && client.send(service, 0x8, {0}) == 0 && result::failed(client.send(service, 0x8, {2})), "pas de troisième");
    check(result::failed(client.send(service, 0x3, {Commands::size - 0x10})) && result::failed(client.send(service, 0x3, {2})), "commande hors de la mémoire");
    client.write(Commands::shared, 0x0300'0000);  // une commande suivie d'elle-même
    check(client.send(service, 0x3, {0}) == 0, "chaîne sans fin");
    for (const std::uint32_t size : {0U, 0x1fU, 0x4'0001U, 0xffff'ffffU}) check(result::failed(client.send(service, 0x1, {size, 0, 0, 0, 0})), "taille refusée");
    check(client.send(service, 0x1, {0x20, 0, 0xffff'fff0, 0xffff'fffc, 0}) == 0, "zones hors de la mémoire");
    client.write(Commands::shared, 0x0300'ffff);
    check(client.send(service, 0x3, {0}) == 0 && client.send(service, 0x2) == 0 && client.send(service, 0xc) == 0, "rien d'écrit");
}

void state_test() {
    Sound sound;
    std::ranges::fill(sound.memory->range(fcram_begin, 0x100), std::uint8_t{0x35});
    DirectMixer mixer{*sound.memory}, copy{*sound.memory};
    for (const unsigned number : {3U, 9U, 15U}) {
        auto& channel = mixer.channels[number];
        channel.encoding = number == 3 ? Encoding::adpcm : Encoding::generated;
        channel.repeat = Repeat::loop;
        channel.first = channel.loop = {fcram_begin, 0x100};
        channel.volume = {0x3000, 0x2000};
        channel.capture_volume = {0x4000, 0x4000};
        channel.duty = 2;
        channel.set_period(700 + number);
        channel.start(number);
    }
    auto& capture = mixer.captures[1];
    capture.address = fcram_begin + 0x1000;
    capture.size = 0x80;
    capture.set_period(3000);
    capture.start();
    std::array<StereoSample, 100> frame{};
    mixer.mix_into(frame);
    copy_state(mixer, copy);
    std::array<StereoSample, 100> expected{}, found{};
    mixer.mix_into(expected);
    copy.mix_into(found);
    check(std::ranges::equal(expected, found, [](const auto& a, const auto& b) { return a.left == b.left && a.right == b.right; }), "même mélange par l'état");
    check(std::ranges::any_of(expected, [](const auto& sample) { return sample.left != 0; }), "un son joue");
    check(copy.captures[1].active() && copy.captures[1].size == 0x80, "capture en cours");
}

} // namespace

int main() {
    state_test();
    samples_test();
    adpcm_test();
    generator_test();
    mixer_test();
    service_test();
    refusals_test();
    return 0;
}
