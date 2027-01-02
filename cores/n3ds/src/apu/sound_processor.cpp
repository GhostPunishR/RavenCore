#include "apu/sound_processor.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::size_t voice_count = 24;
constexpr std::size_t coefficients_size = 0x20;

// Taille de chaque zone, en octets. Un jeu n'a de place que pour quinze adresses ;
// libctru n'emploie que les sept premières. Les suivantes restent à zéro.
constexpr std::array<std::uint32_t, 15> zone_sizes = [] {
    std::array<std::uint32_t, 15> sizes{};
    sizes.fill(0x1400);
    sizes[static_cast<std::size_t>(SoundZone::counter)] = 0x20;
    sizes[static_cast<std::size_t>(SoundZone::voices)] = voice_count * voice_field::size;
    sizes[static_cast<std::size_t>(SoundZone::voice_status)] = voice_count * voice_status::size;
    sizes[static_cast<std::size_t>(SoundZone::coefficients)] = voice_count * coefficients_size;
    sizes[static_cast<std::size_t>(SoundZone::master)] = 0xe0;
    sizes[static_cast<std::size_t>(SoundZone::processor_status)] = 0x1080;
    sizes[static_cast<std::size_t>(SoundZone::output)] = samples_per_sound_frame * 4;
    return sizes;
}();

constexpr std::uint32_t first_zone = 0x400;  // octets : l'adresse 0 ne désigne rien

constexpr std::uint32_t zone_offset(std::size_t index) noexcept {
    auto offset = first_zone;
    for (std::size_t before = 0; before < index; ++before) offset += zone_sizes[before];
    return offset;
}
static_assert(zone_offset(zone_sizes.size()) <= SoundProcessor::second_half * 2);
static_assert(zone_sizes[static_cast<std::size_t>(SoundZone::master)] >= master_field::size);

} // namespace

SoundProcessor::SoundProcessor(PhysicalMemory& memory) : memory_(memory), voices_(voice_count, Voice{memory}) {}

std::vector<std::uint16_t> SoundProcessor::zones() {
    std::vector<std::uint16_t> addresses;
    for (std::size_t index = 0; index < zone_sizes.size(); ++index)
        addresses.push_back(static_cast<std::uint16_t>(zone_offset(index) / 2));
    return addresses;
}

SoundWords SoundProcessor::zone(SoundZone which, std::size_t half) {
    const auto index = static_cast<std::size_t>(which);
    const auto offset = zone_offset(index) + static_cast<std::uint32_t>(half) * second_half * 2;
    return SoundWords{memory_.range(data_memory_begin + offset, zone_sizes[index])};
}

void SoundProcessor::start() {
    // Au réveil de la console, le programme remet l'état du processeur avant de le relancer.
    for (std::size_t index = 0; index < zone_sizes.size(); ++index)
        if (index != static_cast<std::size_t>(SoundZone::processor_status))
            for (const auto half : {0U, second_half * 2})
                std::ranges::fill(memory_.range(data_memory_begin + zone_offset(index) + half, zone_sizes[index]), std::uint8_t{0});
    voices_.assign(voice_count, Voice{memory_});
    volume_ = 1;
    mono_ = false;
    taken_ = 0;
    running_ = true;
}

std::optional<std::size_t> SoundProcessor::newest() {
    const auto first = zone(SoundZone::counter, 0).half(0);
    const auto second = zone(SoundZone::counter, 1).half(0);
    if (first == 0 && second == 0) return std::nullopt;
    if (first == 0 || second == 0) return first == 0 ? 1 : 0;
    // Les numéros tournent sur 16 bits.
    return static_cast<std::int16_t>(second - first) > 0 ? 1 : 0;
}

void SoundProcessor::take_settings(std::size_t half) {
    const auto voices = zone(SoundZone::voices, half);
    const auto coefficients = zone(SoundZone::coefficients, half);
    auto states = zone(SoundZone::voice_status, half);
    for (std::size_t index = 0; index < voices_.size(); ++index) {
        auto& voice = voices_[index];
        voice.status_read();
        // Un programme en retard relira cet état : il ne doit plus rien annoncer.
        const auto flags = index * voice_status::size + voice_status::flags;
        states.set_half(flags, states.half(flags) & 0xffU);
        voice.configure(voices.part(index * voice_field::size, voice_field::size),
                        coefficients.part(index * coefficients_size, coefficients_size));
    }
    auto master = zone(SoundZone::master, half);
    const auto changes = master.word(master_field::changes);
    master.set_word(master_field::changes, 0);
    if ((changes & master_field::volume_changed) != 0) volume_ = bounded_volume(master.real(master_field::volume));
    if ((changes & master_field::output_mode_changed) != 0) mono_ = master.half(master_field::output_mode) == 0;
}

// Deux haut-parleurs : les voies arrière rejoignent celles de devant. Le son
// « surround » se joue comme le son stéréo.
StereoSample SoundProcessor::mix(const SpeakerSample& speakers) const noexcept {
    auto left = (speakers[0] + speakers[2]) * volume_;
    auto right = (speakers[1] + speakers[3]) * volume_;
    if (mono_) left = right = (left + right) / 2;
    const auto limited = [](float value) { return static_cast<std::int16_t>(std::clamp(value, -32768.0F, 32767.0F)); };
    return {limited(left), limited(right)};
}

SoundProcessor::Frame SoundProcessor::render() {
    Frame frame{};
    if (!running_) return frame;
    const auto half = newest();
    if (!half) return frame;
    if (const auto number = zone(SoundZone::counter, *half).half(0); number != taken_) {
        taken_ = number;
        take_settings(*half);
    }
    SpeakerFrame speakers{};
    for (auto& voice : voices_) voice.render(speakers);

    // Le programme lira l'autre moitié, celle qu'il va remplir.
    auto states = zone(SoundZone::voice_status, 1 - *half);
    for (std::size_t index = 0; index < voices_.size(); ++index)
        voices_[index].write_status(states.part(index * voice_status::size, voice_status::size));
    auto output = zone(SoundZone::output, 1 - *half);
    for (std::size_t index = 0; index < frame.size(); ++index) {
        frame[index] = mix(speakers[index]);
        output.set_half(index * 4, static_cast<std::uint16_t>(frame[index].left));
        output.set_half(index * 4 + 2, static_cast<std::uint16_t>(frame[index].right));
    }
    return frame;
}

} // namespace ravenemu::n3ds
