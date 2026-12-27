#include "common/system_file.hpp"

#include "common/frontend.hpp"

#include <algorithm>
#include <fstream>

namespace ravenemu::libretro {

std::vector<std::uint8_t> read_system_file(std::initializer_list<const char*> files,
                                           std::initializer_list<std::size_t> sizes, const std::string& what) {
    const char* directory = nullptr;
    if (!env_cb || !env_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &directory) || !directory || !*directory)
        return {};
    const auto largest = std::max(sizes);
    for (const char* file : files) {
        const auto path = std::string(directory) + "/" + file;
        std::ifstream input(path, std::ios::binary);
        if (!input) continue;
        std::vector<std::uint8_t> image(largest + 1);
        input.read(reinterpret_cast<char*>(image.data()), static_cast<std::streamsize>(image.size()));
        image.resize(static_cast<std::size_t>(input.gcount()));
        if (std::find(sizes.begin(), sizes.end(), image.size()) != sizes.end()) {
            log_line(RETRO_LOG_INFO, what + " : " + path);
            return image;
        }
        log_line(RETRO_LOG_WARN, what + " : fichier ignoré, taille inattendue : " + path);
    }
    return {};
}

} // namespace ravenemu::libretro
