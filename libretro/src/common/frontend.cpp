#include "common/frontend.hpp"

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
int wanted_av() {
    int flags = 0;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &flags)) return flags;
    return RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
}

} // namespace ravenemu::libretro
