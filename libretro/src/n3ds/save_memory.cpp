#include "n3ds/save_memory.hpp"

#include "cartridge/file_view.hpp"

#include <algorithm>

namespace ravenemu::libretro {

namespace {
constexpr std::size_t header = 4;
} // namespace

bool SaveMemory::restore(ravenemu::n3ds::Storage& storage) {
    const auto size = ravenemu::n3ds::little_endian<std::uint32_t>(bytes_, 0);
    const auto readable = size == 0 || (size <= capacity - header && storage.load_save(std::span{bytes_}.subspan(header, size)));
    revision_ = storage.save_revision();
    return readable;
}

bool SaveMemory::update(const ravenemu::n3ds::Storage& storage) {
    const auto revision = storage.save_revision();
    if (revision == revision_) return true;
    revision_ = revision;
    const auto save = storage.save_bytes();
    if (save.size() > capacity - header) return false;
    for (std::size_t index = 0; index < header; ++index) bytes_[index] = static_cast<std::uint8_t>(save.size() >> (8U * index));
    const auto end = std::ranges::copy(save, bytes_.begin() + header).out;
    std::fill(end, bytes_.end(), std::uint8_t{0});
    return true;
}

} // namespace ravenemu::libretro
