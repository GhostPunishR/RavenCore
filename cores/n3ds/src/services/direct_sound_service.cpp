#include "services/direct_sound_service.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t largest_memory = 0x4'0000;
constexpr std::uint32_t command_size = 0x20;
constexpr std::uint32_t last_command = 0xffff;
// Les huit premiers canaux sont gardés par la console.
constexpr std::uint32_t program_channels = 0xffff'ff00;
constexpr std::uint32_t channel_state_size = 0xc;
constexpr std::uint32_t capture_state_size = 8;

constexpr Result refused(std::uint32_t description) noexcept {
    return result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::csnd, description);
}

// La gauche est dans la moitié basse, d'après libctru.
constexpr DirectChannel::Volume volume(std::uint32_t word) noexcept {
    return {static_cast<std::uint16_t>(std::min(word & 0xffffU, direct_loudest)), static_cast<std::uint16_t>(std::min(word >> 16U, direct_loudest))};
}
constexpr ravenemu::ima::State decoder_state(std::uint32_t sample, std::uint32_t index) noexcept {
    return {static_cast<std::int16_t>(sample), static_cast<int>(std::min(index & 0x7fU, 88U))};
}

} // namespace

std::uint32_t DirectSoundService::read(std::uint32_t offset) {
    std::uint32_t value = 0;
    if (offset % 4 != 0 || offset >= size_ || size_ - offset < 4) return 0;
    std::memcpy(&value, kernel_.memory.physical().range(memory_->pages[offset / page_size] + offset % page_size, 4).data(), 4);
    return value;
}

void DirectSoundService::write(std::uint32_t offset, std::uint32_t value) {
    if (offset % 4 != 0 || offset >= size_ || size_ - offset < 4) return;
    std::memcpy(kernel_.memory.physical().range(memory_->pages[offset / page_size] + offset % page_size, 4).data(), &value, 4);
}

// Taille de la mémoire partagée, puis places de quatre zones : drapeaux du processeur
// sonore, état des canaux, état des captures, et entrée d'une commande absente ici.
void DirectSoundService::initialize(Request& request) {
    const auto size = request.word(1);
    if (size < command_size || size > largest_memory) return request.reply(refused(result::out_of_range_value));
    if (memory_->pages.size() * page_size < size) {
        const auto count = (size + page_size - 1) / page_size;
        const auto begin = kernel_.memory.allocate_system(count * page_size);
        memory_->pages.clear();
        for (std::uint32_t page = 0; page < count; ++page) memory_->pages.push_back(begin + page * page_size);
    }
    size_ = size;
    channel_state_ = request.word(3);
    capture_state_ = request.word(4);
    mixer_.reset();
    request.reply(result::success, 1, 3);
    request.set_handles(2, {mutex_, memory_});
}

// Commandes chaînées de 32 octets : place de la suivante, numéro, fin, paramètres.
bool DirectSoundService::execute(std::uint32_t offset) {
    for (auto left = size_ / command_size; offset != last_command && left != 0; --left) {
        if (offset % 4 != 0 || offset >= size_ || size_ - offset < command_size) return false;
        Parameters parameters{};
        for (std::uint32_t index = 0; index < parameters.size(); ++index) parameters[index] = read(offset + 8 + index * 4);
        const auto head = read(offset);
        run(head >> 16U, parameters);
        write(offset + 4, read(offset + 4) | 1U);
        offset = head & 0xffffU;
    }
    return true;
}

void DirectSoundService::run(std::uint32_t command, const Parameters& parameters) {
    switch (command >> 8U) {
    case 0: return run_channel(command, parameters);
    case 1: return run_capture(command, parameters);
    case 2: return;  // drapeaux du processeur sonore : ils restent à zéro
    case 3: return write_state();
    default: kernel_.log("csnd:SND : commande inconnue"); return;
    }
}

void DirectSoundService::run_channel(std::uint32_t command, const Parameters& parameters) {
    const auto number = parameters[0] & 31U;
    auto& channel = mixer_.channels[number];
    const auto value = parameters[1];
    const bool on = (value & 0xffU) != 0;
    switch (command) {
    case 0x00:  // marche, ou arrêt en oubliant les réglages
        if (!on) channel = {};
        [[fallthrough]];
    case 0x01: return on ? channel.start(number) : channel.stop();
    case 0x02: channel.encoding = static_cast<DirectChannel::Encoding>(value & 3U); return;
    case 0x03: channel.loop = {value, parameters[2]}; return;
    case 0x04: channel.repeat = static_cast<DirectChannel::Repeat>(value & 3U); return;
    case 0x05: channel.holds = on; return;
    case 0x06: channel.interpolates = on; return;
    case 0x07: channel.duty = static_cast<std::uint8_t>(value & 7U); return;
    case 0x08: channel.set_period(value & 0xffffU); return;
    case 0x09:
        channel.volume = volume(value);
        channel.capture_volume = volume(parameters[2]);
        return;
    case 0x0a: channel.first = {value, parameters[2]}; return;
    case 0x0b: channel.first_state = decoder_state(value, parameters[2]); return;
    case 0x0c: channel.loop_state = decoder_state(value, parameters[2]); return;
    case 0x0d: channel.reloads_state = on; return;
    case 0x0e:    // tous les réglages d'un son en mémoire,
    case 0x0f:    // d'un créneau
    case 0x10: {  // ou d'un bruit
        const auto flags = parameters[0], address = parameters[3], loop = parameters[4], size = parameters[5];
        channel.stop();
        channel.interpolates = (flags >> 6U & 1U) != 0;
        channel.holds = (flags >> 7U & 1U) != 0;
        channel.repeat = static_cast<DirectChannel::Repeat>(flags >> 10U & 3U);
        channel.encoding = command == 0x0e ? static_cast<DirectChannel::Encoding>(flags >> 12U & 3U) : DirectChannel::Encoding::generated;
        channel.set_period(flags >> 16U);
        channel.volume = volume(value);
        channel.capture_volume = volume(parameters[2]);
        if (command == 0x0f) channel.duty = static_cast<std::uint8_t>(parameters[3] & 7U);
        if (command == 0x0e) {
            channel.first = {address, size};
            // Une boucle qui commence dans le son finit avec lui.
            channel.loop = {loop, loop - address < size ? size - (loop - address) : size};
        }
        if ((flags >> 14U & 1U) != 0) channel.start(number);
        return;
    }
    default: kernel_.log("csnd:SND : commande inconnue"); return;
    }
}

void DirectSoundService::run_capture(std::uint32_t command, const Parameters& parameters) {
    auto& capture = mixer_.captures[parameters[0] & 1U];
    const auto value = parameters[1];
    const bool on = (value & 0xffU) != 0;
    switch (command) {
    case 0x100: return on ? capture.start() : capture.stop();
    case 0x101: capture.repeats = !on; return;
    case 0x102: capture.eight_bits = on; return;
    case 0x103: return;  // rôle inconnu
    case 0x104: capture.set_period(value & 0xffffU); return;
    case 0x105:
        capture.address = value;
        capture.size = parameters[2] & 0xff'ffffU;
        return;
    case 0x106:  // tous les réglages, la période dans la moitié haute comme pour un canal
        capture.repeats = (value & 1U) == 0;
        capture.eight_bits = (value & 2U) != 0;
        capture.set_period(value >> 16U);
        capture.address = parameters[2];
        capture.size = parameters[3] & 0xff'ffffU;
        return (value >> 15U & 1U) != 0 ? capture.start() : capture.stop();
    default: kernel_.log("csnd:SND : commande inconnue"); return;
    }
}

void DirectSoundService::write_state() {
    auto place = channel_state_;
    for (std::uint32_t number = 0; number < mixer_.channels.size(); ++number) {
        if ((program_channels >> number & 1U) == 0) continue;
        const auto& channel = mixer_.channels[number];
        write(place, channel.active());
        write(place + 4, static_cast<std::uint16_t>(channel.state().pcm) | static_cast<std::uint32_t>(channel.state().index) << 16U);
        write(place + 8, 0);
        place += channel_state_size;
    }
    for (std::uint32_t number = 0; number < mixer_.captures.size(); ++number)
        write(capture_state_ + number * capture_state_size, mixer_.captures[number].active());
}

void DirectSoundService::handle(Request& request) {
    switch (request.command()) {
    case 0x1: return initialize(request);
    case 0x2:  // Shutdown
        mixer_.reset();
        return request.reply(result::success);
    case 0x3:  // ExecuteCommands
        return request.reply(execute(request.word(1)) ? result::success : refused(result::invalid_address_value));
    case 0x5:  // AcquireSoundChannels
        request.reply(result::success, 2);
        return request.set(2, program_channels);
    case 0x6:  // ReleaseSoundChannels
        for (auto& channel : mixer_.channels) channel = {};
        return request.reply(result::success);
    case 0x7: {  // AcquireCapUnit
        const std::uint32_t unit = (taken_captures_ & 1U) != 0 ? 1 : 0;
        if ((taken_captures_ >> unit & 1U) != 0)
            return request.reply(result::make(result::Level::status, result::Summary::out_of_resource, result::Module::csnd, result::not_found_value));
        taken_captures_ |= 1U << unit;
        request.reply(result::success, 2);
        return request.set(2, unit);
    }
    case 0x8:  // ReleaseCapUnit
        if (request.word(1) > 1) return request.reply(refused(result::out_of_range_value));
        taken_captures_ &= ~(1U << request.word(1));
        mixer_.captures[request.word(1)].stop();
        return request.reply(result::success);
    case 0x9:  // FlushDataCache : l'hôte voit toujours la même mémoire que le programme
    case 0xa:  // StoreDataCache
    case 0xb:  // InvalidateDataCache
        return request.reply(result::success);
    case 0xc:  // Reset
        mixer_.reset();
        return request.reply(result::success);
    default: return request.unsupported("csnd:SND");
    }
}

} // namespace ravenemu::n3ds
