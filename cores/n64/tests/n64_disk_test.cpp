#include "check.hpp"
#include "disk/disk.hpp"
#include "ravenemu/core.hpp"
#include "test_disk.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <iostream>
#include <vector>

// Un disque 64DD : la place de chaque bloc, les pistes défectueuses, les deux
// formats d'image, ce qui se lit et ce qui s'écrit.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

// Une description sans défaut noté.
constexpr std::array<std::uint8_t, 0xC0> no_defects{};

void each_type_has_its_writable_part() {
    // Premier bloc et taille de la partie à écrire, publiés pour chaque type.
    constexpr std::array<std::size_t, 7> first{1442, 1990, 2538, 3086, 3634, 4112, 4316};
    constexpr std::array<std::size_t, 7> size{38'444'480, 29'501'120, 21'303'040, 13'850'240, 7'142'720, 1'942'080, 0};
    for (unsigned type = 0; type < 7; ++type) {
        const DiskGeometry geometry{type, no_defects};
        check(geometry.offset(DiskGeometry::block_count) == disk_image_size, "taille d'un disque");
        check(geometry.first_writable() == first[type], "premier bloc à écrire");
        check(disk_image_size - geometry.offset(geometry.first_writable()) == size[type], "taille de la partie à écrire");
    }
}

void every_block_has_one_place() {
    for (unsigned type = 0; type < 7; ++type) {
        const DiskGeometry geometry{type, no_defects};
        std::vector<unsigned> seen(DiskGeometry::block_count);
        std::size_t spare = 0;
        for (std::size_t head = 0; head < 2; ++head) {
            for (std::size_t track = 0; track < DiskGeometry::track_count; ++track) {
                for (std::size_t half = 0; half < 2; ++half) {
                    const auto block = geometry.block_at(head, track, half);
                    if (!block) {
                        ++spare;
                        continue;
                    }
                    ++seen[*block];
                    const auto zone = DiskGeometry::zone_of(head, track);
                    check(geometry.sector_size(*block) == DiskGeometry::zone_sector_size(zone), "un bloc a la taille de sa zone");
                    check(DiskGeometry::zone_writable(zone, type) == (*block >= geometry.first_writable()), "et sa protection");
                }
            }
        }
        check(std::ranges::all_of(seen, [](unsigned count) { return count == 1; }), "chaque bloc a une place, et une seule");
        check(spare == 16 * 12 * 2, "douze pistes de réserve par bande");
    }
}

void blocks_follow_the_published_order() {
    const DiskGeometry geometry{0, no_defects};
    check(geometry.block_at(0, 0, 0) == 0U && geometry.block_at(0, 0, 1) == 1U, "première piste");
    check(geometry.block_at(0, 1, 0) == 3U && geometry.block_at(0, 1, 1) == 2U, "blocs échangés sur la suivante");
    check(geometry.block_at(0, 145, 1) == 290U && !geometry.block_at(0, 146, 0) && !geometry.block_at(0, 157, 1), "les dernières pistes sont en réserve");
    check(geometry.block_at(0, 158, 0) == 292U, "la bande suivante continue la numérotation");
    // La face 1 commence par la zone 2 d'un disque de type 0, et par sa fin.
    check(geometry.block_at(1, 158 + 145, 0) == 859U && geometry.block_at(1, 158 + 145, 1) == 858U, "la face 1 se lit à l'envers");
    check(geometry.block_at(1, 158 + 144, 0) == 860U, "vers le bord du disque");
    check(geometry.block_at(1, 158, 1) == 1149U || geometry.block_at(1, 158, 0) == 1149U, "jusqu'au début de la bande");
    check(geometry.block_at(1, 145, 0) == 1150U || geometry.block_at(1, 145, 1) == 1150U, "puis la zone 1");
}

void defective_tracks_are_skipped() {
    const auto image = build_disk();
    const Disk disk{image};
    const auto& geometry = disk.geometry();
    check(!geometry.block_at(0, 1, 0) && !geometry.block_at(0, 34, 1) && !geometry.block_at(1, 158 + 4, 0), "rien sur une piste défectueuse");
    check(geometry.block_at(0, 0, 0) == 0U && geometry.block_at(0, 2, 1) == 2U && geometry.block_at(0, 3, 0) == 4U, "les blocs sautent à la suivante");
    check(geometry.block_at(0, 157, 1).has_value(), "jusqu'à la dernière piste de la bande");
    check(geometry.block_at(1, 158 + 157, 1) == 858U, "sur la face 1 aussi");

    // Chaque bande a sa propre liste, qui finit où commence la suivante.
    std::array<std::uint8_t, 0xE8> uneven{};
    uneven[0x08] = 1;
    for (std::size_t band = 1; band < 16; ++band) uneven[0x08 + band] = 3;
    uneven[0x20] = 5;
    uneven[0x21] = 0;
    uneven[0x22] = 2;
    const DiskGeometry own_lists{0, uneven};
    check(!own_lists.block_at(0, 5, 0) && own_lists.block_at(0, 0, 0) == 0U, "un défaut dans la première bande");
    check(!own_lists.block_at(0, 158, 0) && own_lists.block_at(0, 159, 0) == 292U && !own_lists.block_at(0, 160, 0), "deux dans la suivante");
    check(own_lists.block_at(0, 163, 0).has_value() && own_lists.block_at(0, 316, 0).has_value(), "sans ceux des autres bandes");

    // Une liste folle ne fait perdre aucun bloc.
    std::array<std::uint8_t, 0xE8> nonsense;
    nonsense.fill(0xFF);
    const DiskGeometry spoiled{3, nonsense};
    check(spoiled.offset(DiskGeometry::block_count) == disk_image_size && spoiled.block_at(0, 0, 0) == 0U, "description abîmée");
    for (std::size_t i = 0x20; i < nonsense.size(); ++i) nonsense[i] = static_cast<std::uint8_t>(i - 0x20);
    const DiskGeometry overfull{3, nonsense};
    check(!overfull.block_at(0, 11, 0) && overfull.block_at(0, 12, 0) == 0U && overfull.block_at(0, 157, 0).has_value(), "jamais plus de défauts que de pistes de réserve");
}

void images_are_recognised() {
    const Disk japanese{build_disk()};
    check(japanese.region() == DiskRegion::japan && japanese.type() == 0 && japanese.region_code() == japanese_disk, "disque japonais");
    check(japanese.identity()[0] == 'D' && japanese.identity()[3] == 'J', "son identité");
    check(japanese.load_address() == disk_program_address && japanese.load_count() == 2, "son programme");
    check(Disk{build_disk(american_disk)}.region() == DiskRegion::america, "disque américain");

    // Un exemplaire abîmé : le suivant sert.
    auto damaged = build_disk();
    std::fill_n(damaged.begin(), 3 * 232 * 85, std::uint8_t{0});
    check(Disk{damaged}.region() == DiskRegion::japan, "description de secours");

    expect_failure<ravenemu::RomLoadError>([] { Disk{std::vector<std::uint8_t>(1000)}; }, "fichier trop court");
    expect_failure<ravenemu::RomLoadError>([] { Disk{std::vector<std::uint8_t>(disk_image_size)}; }, "disque vide");
    expect_failure<ravenemu::RomLoadError>([] { Disk{std::vector<std::uint8_t>(DiskGeometry::physical_size)}; }, "disque vide, par pistes");
    auto development = build_disk(development_disk);
    std::fill_n(development.begin() + 2 * 232 * 85, 2 * 232 * 85, std::uint8_t{0});
    check(Disk{development}.region() == DiskRegion::development, "de secours aussi sur un disque de développement");
    auto unknown = build_disk(0x12345678);
    expect_failure<ravenemu::RomLoadError>([&] { Disk{unknown}; }, "région inconnue");
    // La description d'un disque de développement à la place de celle d'un disque du commerce.
    auto misplaced = build_disk();
    for (const std::size_t block : {0U, 1U, 8U, 9U}) std::fill_n(misplaced.begin() + static_cast<std::ptrdiff_t>(block * 232 * 85), 4, std::uint8_t{0});
    expect_failure<ravenemu::RomLoadError>([&] { Disk{misplaced}; }, "exemplaire mal placé");
}

void protected_blocks_do_not_read() {
    const Disk retail{build_disk()};
    const Disk development{build_disk(development_disk)};
    check(development.region() == DiskRegion::development, "disque de développement");
    for (const std::size_t block : {0U, 1U, 8U, 9U}) check(retail.readable(block) && !development.readable(block), "description du commerce");
    for (const std::size_t block : {2U, 3U, 10U, 11U}) check(!retail.readable(block) && development.readable(block), "de développement");
    check(!retail.readable(12) && development.readable(12), "le bloc qui distingue les deux");
    for (const auto* disk : {&retail, &development}) {
        for (const std::size_t block : {4U, 7U, 13U, 14U, 15U, 24U, 4315U}) check(disk->readable(block), "blocs communs");
        for (std::size_t block = 16; block < 24; ++block) check(!disk->readable(block), "blocs illisibles");
    }
    check(retail.sector_size(2) == 232 && development.sector_size(2) == 192 && development.sector_size(12) == 232, "taille des secteurs");
    check(development.sector(2, 84)[4] == 0x10, "dernier secteur de la description");
}

void a_track_ordered_image_is_reordered() {
    const Disk numbered{build_disk()};
    const auto& geometry = numbered.geometry();
    std::vector<std::uint8_t> physical;
    physical.reserve(DiskGeometry::physical_size);
    for (std::size_t head = 0; head < 2; ++head) {
        for (std::size_t track = 0; track < DiskGeometry::track_count; ++track) {
            for (std::size_t half = 0; half < 2; ++half) {
                const auto size = DiskGeometry::zone_sector_size(DiskGeometry::zone_of(head, track)) * 85;
                const auto block = geometry.block_at(head, track, half);
                if (block) {
                    const auto data = numbered.block(*block);
                    physical.insert(physical.end(), data.begin(), data.end());
                } else {
                    physical.insert(physical.end(), size, std::uint8_t{0x5A});
                }
            }
        }
    }
    check(physical.size() == DiskGeometry::physical_size, "taille d'une image par pistes");
    const Disk reordered{physical};
    for (std::size_t block = 0; block < DiskGeometry::block_count; ++block)
        check(std::ranges::equal(numbered.block(block), reordered.block(block)), "mêmes blocs");
    check(numbered.hash() == reordered.hash(), "même disque");
    // Un premier exemplaire qui n'est pas d'un disque du commerce : le suivant sert.
    std::fill_n(physical.begin(), 4, std::uint8_t{0});
    check(Disk{physical}.region() == DiskRegion::japan, "description de secours");
}

void writes_are_reported() {
    Disk disk{build_disk()};
    check(disk.writable_area().size() == written_size && !disk.take_change(), "rien d'écrit au départ");
    check(disk.writable_area()[5] == disk_byte(first_written_block, 5), "la partie à écrire");
    const std::vector<std::uint8_t> sector(192, 0xA5);
    disk.write_sector(first_written_block, 3, sector);
    disk.write_sector(first_written_block, 5, sector);
    const auto change = disk.take_change();
    check(change && change->offset == 3 * 192 && change->length == 3 * 192, "l'étendue des écritures");
    check(disk.writable_area()[3 * 192] == 0xA5 && disk.writable_area()[6 * 192] == disk_byte(first_written_block, 6 * 192), "et rien à côté");
    check(!disk.take_change(), "une seule fois");
    disk.write_sector(first_written_block, 5, sector);
    disk.write_sector(first_written_block, 3, sector);
    const auto backwards = disk.take_change();
    check(backwards && backwards->offset == 3 * 192 && backwards->length == 3 * 192, "dans n'importe quel ordre");
    const auto before = disk.hash();
    disk.write_sector(100, 0, std::vector<std::uint8_t>(232, 1));
    check(!disk.take_change() && disk.hash() == before, "la partie figée n'est pas gardée");
    check(disk.sector(100, 0)[231] == 1, "même si le lecteur y écrit");
}

} // namespace

int main() {
    try {
        each_type_has_its_writable_part();
        every_block_has_one_place();
        blocks_follow_the_published_order();
        defective_tracks_are_skipped();
        images_are_recognised();
        protected_blocks_do_not_read();
        a_track_ordered_image_is_reordered();
        writes_are_reported();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Disques 64DD : tous les tests passent\n";
    return 0;
}
