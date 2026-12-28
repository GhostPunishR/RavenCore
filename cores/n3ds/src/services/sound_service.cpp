#include "services/sound_service.hpp"

#include "services/request.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr auto wrong_argument =
    result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::dsp, result::out_of_range_value);

} // namespace

bool SoundService::handle_registers(Request& request) {
    switch (request.command()) {
    case 0x01:  // RecvData : 1 après un arrêt
        request.reply(result::success, 2);
        request.set(2, request.word(1) == 0 && stopped_);
        if (request.word(1) == 0) stopped_ = false;
        return true;
    case 0x02: {  // RecvDataIsReady
        const auto ready = request.word(1) == 0 && stopped_;
        request.reply(result::success, 2);
        request.set(2, ready);
        return true;
    }
    case 0x04:  // SendDataIsEmpty
        request.reply(result::success, 2);
        request.set(2, 1);
        return true;
    case 0x03:  // SendData
    case 0x07:  // SetSemaphore
    case 0x13:  // FlushDataCache : l'hôte voit toujours la même mémoire que le programme
    case 0x14:  // InvalidateDataCache
    case 0x17:  // SetSemaphoreMask
        request.reply(result::success);
        return true;
    default: return false;
    }
}

void SoundService::handle(Request& request) {
    if (handle_registers(request)) return;
    switch (request.command()) {
    case 0x0c: {  // ConvertProcessAddressFromDspDram : de mots de 16 bits en adresse du programme
        const auto address = request.word(1);
        if (address >= SoundProcessor::data_memory_words) return request.reply(wrong_argument);
        request.reply(result::success, 2);
        return request.set(2, SoundProcessor::data_memory_begin + address * 2);
    }
    case 0x0d: return write_pipe(request);
    case 0x10: return read_pipe(request);
    case 0x11: {  // LoadComponent
        const auto descriptor = request.word(4), address = request.word(5);
        processor_.stop();
        answer_.clear();
        stopped_ = false;
        request.reply(result::success, 2, 2);
        request.set(2, 1);  // chargé
        request.set(3, descriptor);
        return request.set(4, address);
    }
    case 0x12:  // UnloadComponent
        processor_.stop();
        answer_.clear();
        return request.reply(result::success);
    case 0x15: return register_event(request);
    case 0x16:  // GetSemaphoreHandle : le programme l'annonce, le processeur sonore n'attend personne
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {semaphore_});
    case 0x1f:  // GetHeadphoneStatus
        request.reply(result::success, 2);
        return request.set(2, 0);
    default: return request.unsupported("dsp::DSP");
    }
}

// Événement signalé à une interruption ; une poignée nulle le retire.
void SoundService::register_event(Request& request) {
    const auto kind = request.word(1), channel = request.word(2);
    if (kind >= interrupt_kinds || channel >= channels) return request.reply(wrong_argument);
    const auto event = request.object<Event>(4);
    if (request.word(4) != 0 && !event) return request.reply(result::invalid_handle);
    events_[kind][channel] = event;
    request.reply(result::success);
}

void SoundService::read_pipe(Request& request) {
    const auto wanted = request.word(3) & 0xffffU;
    const auto buffer = request.reply_buffer(0);
    std::uint32_t count = 0;
    // Tout ou rien : ce qui manque arrivera plus tard.
    if (request.word(1) == sound_channel && wanted <= answer_.size()) {
        count = request.write(buffer, std::span{answer_}.first(wanted));
        answer_.erase(answer_.begin(), answer_.begin() + static_cast<std::ptrdiff_t>(wanted));
    }
    request.reply(result::success, 2, 2);
    request.set(2, count);
    request.set(3, count << 14U | 2U);
    request.set(4, buffer.address);
}

void SoundService::write_pipe(Request& request) {
    const auto channel = request.word(1), size = request.word(2), address = request.word(4);
    if (channel == sound_channel && size >= 2) run_command(kernel_.memory.space().read<std::uint16_t>(address));
    else kernel_.log("dsp::DSP : tube n° " + std::to_string(channel) + " non pris en charge");
    request.reply(result::success);
}

void SoundService::run_command(std::uint32_t command) {
    switch (command) {
    case 0:    // démarrer
    case 2: {  // reprendre après une veille
        processor_.start();
        stopped_ = false;
        const auto zones = SoundProcessor::zones();
        answer_ = {static_cast<std::uint8_t>(zones.size()), 0};
        for (const auto address : zones) {
            answer_.push_back(static_cast<std::uint8_t>(address));
            answer_.push_back(static_cast<std::uint8_t>(address >> 8U));
        }
        return frame_done();
    }
    case 1:  // arrêter
    case 3:  // avant une veille
        processor_.stop();
        stopped_ = true;
        return;
    default: kernel_.log("dsp::DSP : ordre n° " + std::to_string(command) + " inconnu");
    }
}

void SoundService::frame_done() {
    if (const auto& event = events_[pipe_interrupt][sound_channel]; event && processor_.running()) kernel_.signal(*event);
}

} // namespace ravenemu::n3ds
