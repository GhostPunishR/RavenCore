#include "disk/disk.hpp"

#include "ravenemu/core.hpp"
#include "ravenemu/sha256.hpp"
#include "support/big_endian.hpp"

#include <algorithm>
#include <utility>

namespace ravenemu::n64 {
namespace {

constexpr std::uint32_t japan_code = 0xE848D316;
constexpr std::uint32_t america_code = 0x2263EE56;

constexpr std::size_t format_offset = 0x04;
constexpr std::uint8_t disk_format = 0x10;
constexpr std::size_t type_offset = 0x05;
constexpr std::size_t load_count_offset = 0x06;
constexpr std::size_t load_address_offset = 0x1C;

constexpr std::size_t identity_block = 14;
constexpr std::size_t check_block = 12;
constexpr std::size_t development_blocks = 12;       // les premiers blocs, à secteurs
constexpr std::size_t development_sector_size = 192; // plus petits
constexpr std::size_t first_block_size = DiskGeometry::largest_sector * DiskGeometry::user_sectors;

// Une image rangée par pistes peut commencer par des pistes défectueuses.
constexpr std::size_t searched_physical_blocks = 40;

constexpr unsigned type_of(std::uint8_t value) noexcept { return value & 0x0FU; }

struct Description {
    std::size_t offset; // dans l'image
    DiskRegion region;
};

std::optional<Description> description_at(std::span<const std::uint8_t> image, std::size_t block) noexcept {
    const std::size_t offset = block * first_block_size;
    const auto* data = image.data() + offset;
    if (data[format_offset] != disk_format || type_of(data[type_offset]) > DiskGeometry::last_type) return std::nullopt;
    switch (load_big_endian<std::uint32_t>(data)) {
    case japan_code: return Description{offset, DiskRegion::japan};
    case america_code: return Description{offset, DiskRegion::america};
    case 0: return Description{offset, DiskRegion::development};
    default: return std::nullopt;
    }
}

// La description est en plusieurs exemplaires. Leur place dépend du disque, et
// les blocs où elle n'est pas peuvent lui ressembler.
Description find_description(std::span<const std::uint8_t> image) {
    if (image.size() == DiskGeometry::physical_size) {
        for (std::size_t block = 0; block < searched_physical_blocks; ++block)
            if (const auto found = description_at(image, block); found && found->region != DiskRegion::development) return *found;
    } else if (image.size() == DiskGeometry::numbered_size) {
        for (const std::size_t block : {0U, 1U, 8U, 9U})
            if (const auto found = description_at(image, block); found && found->region != DiskRegion::development) return *found;
        for (const std::size_t block : {2U, 3U, 10U, 11U})
            if (const auto found = description_at(image, block); found && found->region == DiskRegion::development) return *found;
    } else {
        throw RomLoadError("Ce fichier n'a pas la taille d'une image de disque 64DD");
    }
    throw RomLoadError("Disque 64DD sans description lisible");
}

// Remet par numéros une image rangée piste par piste, face après face.
std::vector<std::uint8_t> to_numbered_order(std::span<const std::uint8_t> physical, const DiskGeometry& geometry) {
    std::vector<std::uint8_t> image(DiskGeometry::numbered_size);
    std::size_t at = 0;
    for (std::size_t head = 0; head < DiskGeometry::head_count; ++head) {
        for (std::size_t track = 0; track < DiskGeometry::track_count; ++track) {
            const auto size = DiskGeometry::zone_sector_size(DiskGeometry::zone_of(head, track)) * DiskGeometry::user_sectors;
            for (std::size_t half = 0; half < DiskGeometry::blocks_per_track; ++half, at += size) {
                const auto block = geometry.block_at(head, track, half);
                if (block) std::copy_n(physical.data() + at, size, image.data() + geometry.offset(*block));
            }
        }
    }
    return image;
}

} // namespace

Disk::Contents Disk::read(std::vector<std::uint8_t> image) {
    const auto found = find_description(image);
    std::array<std::uint8_t, DiskGeometry::largest_sector> description;
    std::copy_n(image.data() + found.offset, description.size(), description.begin());
    const std::span data{description};
    const auto size = found.region == DiskRegion::development ? development_sector_size : data.size();
    const DiskGeometry geometry{type_of(description[type_offset]), data.first(size)};
    if (image.size() == DiskGeometry::physical_size) image = to_numbered_order(image, geometry);
    return {std::move(image), found.region, description, geometry};
}

Disk::Disk(std::vector<std::uint8_t> image) : Disk(read(std::move(image))) {}
Disk::Disk(Contents contents)
    : image_(std::move(contents.image)), region_(contents.region), description_(contents.description), geometry_(contents.geometry),
      hash_(ravenemu::detail::sha256(std::span<const std::uint8_t>{image_}.first(geometry_.offset(DiskGeometry::system_block_count)))) {}

unsigned Disk::type() const noexcept { return type_of(description_[type_offset]); }
std::uint32_t Disk::region_code() const noexcept { return load_big_endian<std::uint32_t>(description_.data()); }
std::uint32_t Disk::load_address() const noexcept { return load_big_endian<std::uint32_t>(description_.data() + load_address_offset); }
std::size_t Disk::load_count() const noexcept { return load_big_endian<std::uint16_t>(description_.data() + load_count_offset); }
std::span<const std::uint8_t, Disk::identity_size> Disk::identity() const noexcept { return block(identity_block).first<identity_size>(); }

std::span<const std::uint8_t> Disk::block(std::size_t number) const noexcept {
    return std::span{image_}.subspan(geometry_.offset(number), geometry_.offset(number + 1) - geometry_.offset(number));
}

std::size_t Disk::sector_size(std::size_t block) const noexcept {
    return region_ == DiskRegion::development && block < development_blocks ? development_sector_size : geometry_.sector_size(block);
}

bool Disk::readable(std::size_t block) const noexcept {
    if (block >= DiskGeometry::system_block_count) return true;
    if (block >= 16) return false;
    if (block >= development_blocks) return block != check_block || region_ == DiskRegion::development;
    // Les exemplaires de la description vont par paires : 0 et 8 sur un disque du
    // commerce, 2 et 10 sur un disque de développement ; l'autre paire est illisible.
    const std::size_t pair = block % 8;
    if (pair >= 4) return true;
    return (pair < 2) != (region_ == DiskRegion::development);
}

std::span<const std::uint8_t> Disk::sector(std::size_t block, std::size_t index) const noexcept {
    const auto size = sector_size(block);
    return std::span{image_}.subspan(geometry_.offset(block) + index * size, size);
}

void Disk::write_sector(std::size_t block, std::size_t index, std::span<const std::uint8_t> data) noexcept {
    const auto size = sector_size(block);
    const auto offset = geometry_.offset(block) + index * size;
    std::copy_n(data.data(), std::min(size, data.size()), image_.data() + offset);
    if (block < geometry_.first_writable()) return;
    const bool first = changed_from_ == changed_to_;
    changed_from_ = first ? offset : std::min(changed_from_, offset);
    changed_to_ = first ? offset + size : std::max(changed_to_, offset + size);
}

std::span<std::uint8_t> Disk::writable_area() noexcept { return std::span{image_}.subspan(geometry_.offset(geometry_.first_writable())); }

std::optional<Disk::Change> Disk::take_change() noexcept {
    if (changed_from_ == changed_to_) return std::nullopt;
    const Change change{changed_from_ - geometry_.offset(geometry_.first_writable()), changed_to_ - changed_from_};
    changed_from_ = changed_to_ = 0;
    return change;
}

} // namespace ravenemu::n64
