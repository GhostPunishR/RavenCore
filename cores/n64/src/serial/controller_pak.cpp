#include "serial/controller_pak.hpp"

#include "support/big_endian.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace ravenemu::n64 {
namespace {

constexpr std::size_t page_size = 256;
constexpr std::size_t page_count = SaveData::pak_size / page_size;
// Page 0 : l'identité. Pages 1 et 2 : la table des pages et sa copie. Pages 3 et
// 4 : la liste des sauvegardes. Le reste contient les sauvegardes.
constexpr std::size_t first_table = 1;
constexpr std::size_t second_table = 2;
constexpr std::size_t first_free_page = 5;

constexpr std::uint16_t free_page = 3;

// L'identité : un numéro de série, le genre de pak, son nombre de bancs, puis
// deux sommes de contrôle.
std::array<std::uint8_t, 32> identity_block(std::uint8_t serial) noexcept {
    std::array<std::uint8_t, 32> block{};
    block[23] = serial;
    block[25] = 0x01; // un Controller Pak
    block[26] = 0x01; // un seul banc de 32 Kio
    std::uint16_t sum = 0;
    for (std::size_t i = 0; i < 28; i += 2) sum = static_cast<std::uint16_t>(sum + load_big_endian<std::uint16_t>(block.data() + i));
    store_big_endian(block.data() + 28, sum);
    store_big_endian(block.data() + 30, static_cast<std::uint16_t>(0xFFF2U - sum));
    return block;
}

// Une entrée de 16 bits par page. La première porte la somme des autres.
std::array<std::uint8_t, page_size> empty_table() noexcept {
    std::array<std::uint8_t, page_size> table{};
    std::uint8_t sum = 0;
    for (std::size_t page = first_free_page; page < page_count; ++page) {
        store_big_endian(table.data() + page * 2U, free_page);
        sum = static_cast<std::uint8_t>(sum + free_page);
    }
    table[1] = sum;
    return table;
}

} // namespace

void format_controller_pak(std::span<std::uint8_t, SaveData::pak_size> pak, std::uint8_t serial) noexcept {
    std::ranges::fill(pak, std::uint8_t{0});
    const auto identity = identity_block(serial);
    for (const std::size_t copy : {0x20U, 0x60U, 0x80U, 0xC0U}) std::ranges::copy(identity, pak.subspan(copy).begin());
    const auto table = empty_table();
    for (const auto page : {first_table, second_table}) std::ranges::copy(table, pak.subspan(page * page_size).begin());
}

} // namespace ravenemu::n64
