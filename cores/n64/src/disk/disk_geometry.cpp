#include "disk/disk_geometry.hpp"

#include <algorithm>
#include <bitset>

namespace ravenemu::n64 {
namespace {

constexpr std::size_t band_count = 8;
constexpr std::array<std::size_t, band_count + 1> band_start{0, 158, 316, 465, 614, 763, 912, 1061, DiskGeometry::track_count};
// Chaque bande a douze pistes de réserve. Les disques vierges de développement
// n'en listent que dix : les deux autres sont alors les dernières de la bande.
constexpr std::size_t spare_tracks = 12;
constexpr std::array<std::size_t, 9> sector_sizes{232, 216, 208, 192, 176, 160, 144, 128, 112};

constexpr std::size_t band_of(std::size_t track) noexcept {
    std::size_t band = 0;
    while (track >= band_start[band + 1]) ++band;
    return band;
}

} // namespace

// Les zones figées d'abord, du bord vers le centre sur la face 0 puis du centre
// vers le bord sur la face 1 ; ensuite les zones à écrire, de même.
DiskGeometry::DiskGeometry(unsigned disk_type, std::span<const std::uint8_t> description) noexcept {
    for (auto& head : blocks_)
        for (auto& track : head) track.fill(unnumbered);
    const std::size_t frozen_zones = 3U + std::min(disk_type, last_type); // zones 0 à 2, et une de plus par type
    const std::size_t outer = std::min(frozen_zones, band_count);         // bandes figées de la face 0
    const std::size_t inner = frozen_zones - 1;                           // et de la face 1, qui commence à la zone 1
    for (std::size_t band = 0; band < outer; ++band) number_band(0, band, description);
    for (std::size_t band = inner; band-- > 0;) number_band(1, band, description);
    first_writable_ = numbered_;
    for (std::size_t band = outer; band < band_count; ++band) number_band(0, band, description);
    for (std::size_t band = band_count; band-- > inner;) number_band(1, band, description);
}

// Les défauts sont donnés par leur rang dans la bande, sur les deux faces. La
// face 1 se lit à l'envers, de la dernière piste saine de la bande à la première.
void DiskGeometry::number_band(std::size_t head, std::size_t band, std::span<const std::uint8_t> description) noexcept {
    const std::size_t list = head * band_count + band;
    const std::size_t first = list == 0 ? 0 : description[defect_bounds + list - 1];
    const std::size_t last = std::min<std::size_t>(description[defect_bounds + list], first + spare_tracks);
    std::bitset<256> defective;
    for (std::size_t at = first; at < last && defect_list + at < description.size(); ++at) defective.set(description[defect_list + at]);

    const std::size_t tracks = band_start[band + 1] - band_start[band];
    const std::size_t healthy = tracks - spare_tracks;
    const std::size_t sector_bytes = zone_sector_size(band + head);
    std::size_t rank = 0;
    for (std::size_t track = 0; rank < healthy; ++track) {
        if (defective.test(track)) continue;
        const std::size_t position = head == 0 ? rank : healthy - 1 - rank;
        const std::size_t block = numbered_ + position * blocks_per_track;
        // D'une piste à l'autre, les deux blocs changent de place : après la fin
        // de l'une, la tête a le temps d'aller au début de l'autre.
        const std::size_t swapped = (block / blocks_per_track) % 2;
        blocks_[head][band_start[band] + track][swapped] = static_cast<std::uint16_t>(block);
        blocks_[head][band_start[band] + track][1 - swapped] = static_cast<std::uint16_t>(block + 1);
        ++rank;
    }
    for (std::size_t block = 0; block < healthy * blocks_per_track; ++block, ++numbered_)
        offsets_[numbered_ + 1] = offsets_[numbered_] + static_cast<std::uint32_t>(sector_bytes * user_sectors);
}

std::optional<std::size_t> DiskGeometry::block_at(std::size_t head, std::size_t track, std::size_t half) const noexcept {
    const auto block = blocks_[head][track][half];
    if (block == unnumbered) return std::nullopt;
    return block;
}

std::size_t DiskGeometry::zone_of(std::size_t head, std::size_t track) noexcept { return band_of(track) + head; }
std::size_t DiskGeometry::zone_sector_size(std::size_t zone) noexcept { return sector_sizes[zone]; }

} // namespace ravenemu::n64
