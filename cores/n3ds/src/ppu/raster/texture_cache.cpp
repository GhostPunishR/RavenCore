#include "ppu/raster/texture_cache.hpp"

#include <algorithm>
#include <cstring>

namespace ravenemu::n3ds {

void TextureCache::invalidate() noexcept {
    if (++generation_ != 0) return;
    for (auto& entry : entries_) entry.generation = 0;
    generation_ = 1;
}

void TextureCache::load(Entry& entry, std::uint32_t address, TextureFormat format) {
    const auto bytes = memory_.range(address, tile_bytes(format));
    const bool known = entry.generation != 0 && entry.address == address && entry.format == format;
    entry.address = address;
    entry.format = format;
    // Hors de la mémoire, rien n'est retenu : l'entrée se vérifie à chaque lecture.
    entry.generation = bytes.empty() ? 0 : generation_;
    if (bytes.empty()) {
        entry.tile = {};
        return;
    }
    if (known && std::memcmp(entry.bytes.data(), bytes.data(), bytes.size()) == 0) return;
    std::memcpy(entry.bytes.data(), bytes.data(), bytes.size());
    auto& [texels, uniform] = entry.tile;
    decode_tile(format, bytes.data(), texels);
    uniform = std::ranges::all_of(texels, [&](const Color& texel) { return texel == texels[0]; });
}

} // namespace ravenemu::n3ds
