#include "gameboy/audio.hpp"

#include <array>
#include <cstdint>

namespace ravenemu::libretro {

// Only player 1 is heard. The other consoles' samples, and those of a frame
// whose sound the frontend does not want, are drained all the same, or they
// would pile up for the next one.
void refresh_audio(bool deliver) {
    std::array<std::int16_t, 4096> pcm{};
    for (std::size_t index = 0; index < players.size(); ++index) {
        const bool heard = deliver && index == 0;
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            const auto count = players[index].core->read_audio(pcm);
            if (count < 2) break;
            const auto frames = count / 2;
            if (heard && batch_cb) batch_cb(pcm.data(), frames);
            else if (heard && sample_cb) for (std::size_t i = 0; i < frames; ++i)
                sample_cb(pcm[2 * i], pcm[2 * i + 1]);
            if (count < pcm.size()) break;
        }
    }
}

} // namespace ravenemu::libretro
