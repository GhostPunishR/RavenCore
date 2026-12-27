#pragma once

#include "cartridge/save_data.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Une FlashRAM de 1 Mbit : 1024 pages de 128 octets, effacées par secteurs de
// 128 pages. Le jeu la commande par un registre ; elle montre ensuite, à la même
// adresse, ses données, son état, son numéro ou le tampon d'une page.
//
// C'est une MX29L1100, la plus ancienne des puces employées : tous les jeux à
// FlashRAM la connaissent. Elle compte ses adresses en mots de 16 bits, et ses
// opérations sont ici immédiates.
namespace ravenemu::n64 {

class Flash {
public:
    explicit Flash(std::span<std::uint8_t, SaveData::cartridge_size> bytes) noexcept : bytes_(bytes) {}

    // Vrai pour un mot que le registre de commande connaît.
    [[nodiscard]] static bool is_command(std::uint32_t word) noexcept;
    void command(std::uint32_t word) noexcept;

    // Lit à partir de `address`, l'adresse que la console a posée sur le bus.
    void read(std::uint32_t address, std::span<std::uint8_t> target) const noexcept;
    // Remplit le tampon d'une page.
    void write(std::uint32_t address, std::span<const std::uint8_t> source) noexcept;
    // Écrire dans la zone de données efface les bits de réussite.
    void clear_status() noexcept { status_ = 0; }

    template <class Archive>
    void serialize(Archive& archive) {
        archive(mode_, erased_first_, erased_count_, status_, page_);
        archive.require(mode_ <= Mode::page_buffer && erased_first_ < page_count && erased_count_ <= page_count - erased_first_);
    }

private:
    enum class Mode : std::uint8_t { data, status, identity, page_buffer };

    static constexpr std::size_t page_size = 128;
    static constexpr std::uint32_t page_count = SaveData::cartridge_size / page_size;
    static constexpr std::uint32_t sector_pages = 128;
    static constexpr std::uint8_t programmed = 0x04; // la dernière écriture a réussi
    static constexpr std::uint8_t erased = 0x08;     // le dernier effacement aussi

    void erase() noexcept;
    void program(std::uint32_t page) noexcept;

    std::span<std::uint8_t, SaveData::cartridge_size> bytes_;
    Mode mode_ = Mode::data;
    // Pages que la prochaine commande d'effacement concerne.
    std::uint32_t erased_first_ = 0;
    std::uint32_t erased_count_ = 0;
    std::uint8_t status_ = 0;
    std::array<std::uint8_t, page_size> page_{};
};

} // namespace ravenemu::n64
