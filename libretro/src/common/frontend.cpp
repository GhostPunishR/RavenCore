#include "common/frontend.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>

namespace ravenemu::libretro {

void log_line(retro_log_level level, const std::string& text) {
    if (log_cb) log_cb(level, "[%s] %s\n", core_name(), text.c_str());
}
void log_failure(retro_log_level level, const char* what, const char* why) noexcept {
    if (log_cb) log_cb(level, "[%s] %s : %s\n", core_name(), what, why);
}
void show_message(const std::string& text) {
    if (!env_cb) return;
    retro_message message{text.c_str(), 300};
    env_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
}
void report_load_failure(const std::string& reason) {
    log_line(RETRO_LOG_ERROR, "jeu refusé : " + reason);
    show_message(std::string(core_name()) + " : jeu refusé (" + reason + ")");
}
void report_refused_cheat(unsigned index, const char* why) noexcept {
    try {
        const auto number = std::to_string(index + 1);
        log_line(RETRO_LOG_WARN, "code de triche " + number + " refusé : " + why);
        show_message(std::string(core_name()) + " : code de triche " + number + " refusé (" + why + ")");
    } catch (const std::exception&) {
        // Plus de mémoire pour le message : le code reste refusé.
    }
}
int wanted_av() {
    int flags = 0;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &flags)) return flags;
    return RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
}
void send_audio(std::span<const std::int16_t> samples) {
    const auto frames = samples.size() / 2;
    if (batch_cb) {
        for (std::size_t done = 0; done < frames;) {
            const auto taken = batch_cb(samples.data() + 2 * done, frames - done);
            if (taken == 0) break;
            done += std::min(taken, frames - done);
        }
    } else if (sample_cb) {
        for (std::size_t index = 0; index < frames; ++index) sample_cb(samples[2 * index], samples[2 * index + 1]);
    }
}

} // namespace ravenemu::libretro
