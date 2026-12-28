#pragma once

#include <libretro.h>

#include <cstdint>
#include <span>
#include <string>

// Ce que le frontend donne à un cœur Libretro de RavenCore (RavenGBC, RavenGBA,
// RavenNDS, RavenN64, Raven3DS) : ses fonctions de rappel, les messages au journal et à
// l'écran, l'envoi du son. Chaque bibliothèque a les siens.
namespace ravenemu::libretro {

inline retro_environment_t env_cb = nullptr;
inline retro_video_refresh_t video_cb = nullptr;
inline retro_audio_sample_t sample_cb = nullptr;
inline retro_audio_sample_batch_t batch_cb = nullptr;
inline retro_input_poll_t poll_cb = nullptr;
inline retro_input_state_t input_cb = nullptr;
inline retro_log_printf_t log_cb = nullptr;

// Nom du cœur dans le journal et les messages : chaque adaptateur le définit.
const char* core_name() noexcept;

void log_line(retro_log_level level, const std::string& text);
// For exception handlers at the C ABI: allocates nothing, so an exhausted
// memory cannot throw again on the way out.
void log_failure(retro_log_level level, const char* what, const char* why) noexcept;
// A message on screen, for a few seconds.
void show_message(const std::string& text);
// The frontend only says that the game did not load: the reason goes in the
// log and on screen.
void report_load_failure(const std::string& reason);
// Un code de triche refusé dit pourquoi, au journal et à l'écran. `index` : son
// rang dans le menu, à partir de 0.
void report_refused_cheat(unsigned index, const char* why) noexcept;
// What the frontend will use of this frame: it skips the image or the sound
// of the frames it runs ahead or fast-forwards. Without an answer, both.
int wanted_av();
// Envoie du son stéréo, gauche et droite alternées, par lots si le frontend sait
// les prendre.
void send_audio(std::span<const std::int16_t> samples);

} // namespace ravenemu::libretro
