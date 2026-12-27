#include "cartridge/flash.hpp"

#include <algorithm>

namespace ravenemu::n64 {
namespace {

// L'octet haut d'un mot écrit dans le registre de commande ; le bas porte un
// numéro de page.
enum Command : std::uint32_t {
    select_chip = 0x3C,   // effacer toute la puce…
    select_sector = 0x4B, // … ou le secteur de cette page
    start_erase = 0x78,
    program_page = 0xA5, // écrire le tampon dans cette page
    load_page = 0xB4,    // remplir le tampon
    show_status = 0xD2,
    show_identity = 0xE1,
    show_data = 0xF0,
};

// Une mémoire flash, puis le fabricant et le modèle.
constexpr std::array<std::uint8_t, 8> identity_bytes{0x11, 0x11, 0x80, 0x01, 0x00, 0xC2, 0x00, 0x1E};

} // namespace

bool Flash::is_command(std::uint32_t word) noexcept {
    switch (word >> 24U) {
    case select_chip:
    case select_sector:
    case start_erase:
    case program_page:
    case load_page:
    case show_status:
    case show_identity:
    case show_data: return true;
    default: return false;
    }
}

void Flash::command(std::uint32_t word) noexcept {
    const std::uint32_t page = word % page_count;
    switch (word >> 24U) {
    case select_chip:
        erased_first_ = 0;
        erased_count_ = page_count;
        break;
    case select_sector:
        erased_first_ = page - page % sector_pages;
        erased_count_ = sector_pages;
        break;
    case start_erase: erase(); break;
    case program_page: program(page); break;
    case load_page: mode_ = Mode::page_buffer; break;
    case show_status: mode_ = Mode::status; break;
    case show_identity: mode_ = Mode::identity; break;
    case show_data: mode_ = Mode::data; break;
    default: break;
    }
}

void Flash::erase() noexcept {
    std::ranges::fill(bytes_.subspan(erased_first_ * page_size, erased_count_ * page_size), std::uint8_t{0xFF});
    erased_count_ = 0;
    status_ = erased;
    mode_ = Mode::status;
}

// Une flash ne sait que baisser des bits : seul un effacement les relève.
void Flash::program(std::uint32_t page) noexcept {
    const auto target = bytes_.subspan(page * page_size, page_size);
    for (std::size_t i = 0; i < page_size; ++i) target[i] &= page_[i];
    status_ = programmed;
    mode_ = Mode::status;
}

void Flash::read(std::uint32_t address, std::span<std::uint8_t> target) const noexcept {
    // La puce prend l'adresse au début d'une lecture, puis avance toute seule.
    const std::size_t first = std::size_t{address & 0xFFFFU} * 2U;
    for (std::size_t i = 0; i < target.size(); ++i) {
        switch (mode_) {
        case Mode::data: target[i] = bytes_[(first + i) % bytes_.size()]; break;
        case Mode::status: target[i] = (i & 1U) != 0 ? status_ : std::uint8_t{0}; break;
        case Mode::identity: target[i] = identity_bytes[(first + i) % identity_bytes.size()]; break;
        case Mode::page_buffer: target[i] = page_[(first + i) % page_size]; break;
        }
    }
}

void Flash::write(std::uint32_t address, std::span<const std::uint8_t> source) noexcept {
    if (mode_ != Mode::page_buffer) return;
    const std::size_t first = std::size_t{address & 0xFFFFU} * 2U;
    for (std::size_t i = 0; i < source.size(); ++i) page_[(first + i) % page_size] = source[i];
}

} // namespace ravenemu::n64
