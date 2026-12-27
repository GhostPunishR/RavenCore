#pragma once

#include "memory/memory.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <vector>

// Les neuf banques de VRAM (656 Kio) et leur projection par VRAMCNT_A à
// VRAMCNT_I (GBATEK, « DS Memory Control - VRAM »), par pages de 16 Kio.
// Deux banques projetées au même endroit : la lecture combine leurs octets
// (OU) et l'écriture va dans les deux. Les palettes étendues, les textures
// et leurs palettes ne sont vues que par les moteurs 2D et 3D, hors de
// l'espace du CPU.
namespace ravenemu::nds {

class Vram {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(storage_, control_);
        if constexpr (Archive::loading) remap();
    }
    // Zones vues par le CPU et les moteurs 2D, puis palettes étendues des
    // moteurs (4 emplacements de 8 Kio pour les fonds, 8 Kio pour les objets),
    // et, pour la 3D, les textures (4 emplacements de 128 Kio) et leurs
    // palettes (6 emplacements de 16 Kio).
    enum Area : unsigned {
        lcdc, bg_a, obj_a, bg_b, obj_b, arm7, bg_ext_a, obj_ext_a, bg_ext_b, obj_ext_b, texture, texture_palette, area_count
    };
    static constexpr std::size_t page_size = 16 * 1024;
    static constexpr std::array<unsigned, 9> bank_pages{8, 8, 8, 8, 4, 1, 1, 2, 1};       // A à I
    // 656, 512, 256, 128, 128, 256 Kio ; 32 et 16 Kio (8 Kio servent) par palette étendue ;
    // 512 Kio de textures, 96 Kio de palettes de textures.
    static constexpr std::array<unsigned, area_count> area_pages{41, 32, 16, 8, 8, 16, 2, 1, 2, 1, 32, 6};

    Vram() {
        unsigned offset = 0;
        for (unsigned bank = 0; bank < 9; ++bank) {
            bank_offset_[bank] = offset;
            offset += bank_pages[bank];
        }
        storage_.resize(std::size_t{offset} * page_size);
    }

    // Révisions, hors état instantané : `mapping_revision` change avec la
    // projection des banques, seule façon de changer les textures et les
    // palettes étendues ; `screen_revision`, avec elle et avec toute écriture
    // dans les fonds et les objets du moteur A (`main`) ou B.
    [[nodiscard]] std::uint64_t mapping_revision() const noexcept { return mapping_revision_; }
    [[nodiscard]] std::uint64_t screen_revision(bool main) const noexcept {
        return mapping_revision_ + (main ? writes_[bg_a] + writes_[obj_a] : writes_[bg_b] + writes_[obj_b]);
    }

    [[nodiscard]] std::uint8_t control(unsigned bank) const noexcept { return control_[bank]; }
    void set_control(unsigned bank, std::uint8_t value) noexcept {
        control_[bank] = value;
        remap();
    }

    // Lecture et écriture dans une zone, à `offset` depuis son début
    // (les miroirs sont déjà repliés par l'appelant).
    // Une page vue par une seule banque, le cas courant, se lit directement ;
    // sinon les banques superposées se combinent par OU.
    [[nodiscard]] std::uint32_t read(Area area, std::uint32_t offset, unsigned width) const noexcept {
        const auto page = offset / page_size;
        if (page >= area_pages[area]) return 0;
        if (const auto start = single_[area][page]; start != shared) return load(&storage_[start + offset % page_size], width);
        unsigned banks = pages_[area][page];
        std::uint32_t value = 0;
        while (banks != 0) {
            const auto bank = static_cast<unsigned>(std::countr_zero(banks));
            banks &= banks - 1U;
            value |= load(at(bank, page, offset), width);
        }
        return value;
    }
    void write(Area area, std::uint32_t offset, std::uint32_t value, unsigned width) noexcept {
        const auto page = offset / page_size;
        if (page >= area_pages[area]) return;
        ++writes_[area];
        if (const auto start = single_[area][page]; start != shared) return store(&storage_[start + offset % page_size], value, width);
        unsigned banks = pages_[area][page];
        while (banks != 0) {
            const auto bank = static_cast<unsigned>(std::countr_zero(banks));
            banks &= banks - 1U;
            store(at(bank, page, offset), value, width);
        }
    }

    // Les `size` octets d'une zone depuis `offset`, quand ils se suivent dans
    // une seule banque, sans superposition ; nullptr sinon.
    [[nodiscard]] const std::uint8_t* direct(Area area, std::uint32_t offset, std::uint32_t size) const noexcept {
        const auto first = offset / page_size;
        const auto last = (offset + size - 1U) / page_size;
        if (last >= area_pages[area]) return nullptr;
        const auto start = single_[area][first];
        if (start == shared) return nullptr;
        for (auto page = first + 1U; page <= last; ++page)
            if (single_[area][page] != start + (page - first) * page_size) return nullptr;
        return &storage_[start + offset % page_size];
    }

    // Contenu brut d'une banque (affichage de la VRAM, mode 2).
    [[nodiscard]] std::uint16_t bank_halfword(unsigned bank, std::uint32_t offset) const noexcept {
        const auto size = bank_pages[bank] * page_size;
        return static_cast<std::uint16_t>(load(&storage_[bank_offset_[bank] * page_size + (offset % size)], 2));
    }
    // VRAMSTAT de l'ARM7 : banques C et D qui lui sont données.
    [[nodiscard]] std::uint8_t arm7_status() const noexcept {
        return static_cast<std::uint8_t>((area_[2] == arm7 ? 1U : 0U) | (area_[3] == arm7 ? 2U : 0U));
    }

private:
    static constexpr unsigned none = area_count;
    static constexpr std::uint32_t shared = 0xffff'ffffU;  // aucune banque, ou plusieurs

    [[nodiscard]] std::uint8_t* at(unsigned bank, std::size_t page, std::uint32_t offset) noexcept {
        return &storage_[(bank_offset_[bank] + page - first_page_[bank]) * page_size + (offset % page_size)];
    }
    [[nodiscard]] const std::uint8_t* at(unsigned bank, std::size_t page, std::uint32_t offset) const noexcept {
        return &storage_[(bank_offset_[bank] + page - first_page_[bank]) * page_size + (offset % page_size)];
    }

    // Zone et première page de chaque banque, d'après son MST et son OFS.
    void place(unsigned bank, unsigned mst, unsigned ofs) noexcept {
        static constexpr std::array<unsigned, 9> lcdc_page{0, 8, 16, 24, 32, 36, 37, 38, 40};
        const auto small_page = (ofs & 1U) + 4U * (ofs >> 1U);  // F, G : 16 Kio × OFS.0 + 64 Kio × OFS.1
        auto set = [&](unsigned area, unsigned page) {
            area_[bank] = area;
            first_page_[bank] = page;
        };
        if (mst == 0) return set(lcdc, lcdc_page[bank]);
        switch (bank) {
        case 0:
        case 1:
            if (mst == 1) set(bg_a, ofs * 8);
            else if (mst == 2) set(obj_a, (ofs & 1U) * 8);
            else if (mst == 3) set(texture, ofs * 8);  // emplacement de texture OFS
            break;
        case 2:
        case 3:
            if (mst == 1) set(bg_a, ofs * 8);
            else if (mst == 2) set(arm7, (ofs & 1U) * 8);
            else if (mst == 3) set(texture, ofs * 8);
            else if (mst == 4) set(bank == 2 ? bg_b : obj_b, 0);
            break;
        case 4:  // E : palettes étendues des fonds, 32 Kio bas seuls
            if (mst == 1) set(bg_a, 0);
            else if (mst == 2) set(obj_a, 0);
            else if (mst == 3) set(texture_palette, 0);  // emplacements 0 à 3
            else if (mst == 4) set(bg_ext_a, 0);
            break;
        case 5:
        case 6:  // F, G : emplacements 0-1 (OFS = 0) ou 2-3 (OFS = 1)
            if (mst == 1) set(bg_a, small_page);
            else if (mst == 2) set(obj_a, small_page);
            else if (mst == 3) set(texture_palette, small_page);  // emplacement 0, 1, 4 ou 5
            else if (mst == 4) set(bg_ext_a, ofs & 1U);
            else if (mst == 5) set(obj_ext_a, 0);
            break;
        case 7:
            if (mst == 1) set(bg_b, 0);
            else if (mst == 2) set(bg_ext_b, 0);
            break;
        default:  // I
            if (mst == 1) set(bg_b, 2);
            else if (mst == 2) set(obj_b, 0);
            else if (mst == 3) set(obj_ext_b, 0);
            break;
        }
    }

    void remap() noexcept {
        ++mapping_revision_;
        for (auto& pages : pages_) pages.fill(0);
        for (unsigned bank = 0; bank < 9; ++bank) {
            area_[bank] = none;
            const auto value = control_[bank];
            if ((value & 0x80U) == 0) continue;
            const auto mst = value & (bank <= 1 || bank >= 7 ? 3U : 7U);  // MST sur 2 bits pour A, B, H, I
            place(bank, mst, (value >> 3U) & 3U);
            if (area_[bank] == none) continue;
            for (unsigned page = 0; page < bank_pages[bank]; ++page) {
                const auto target = first_page_[bank] + page;
                if (target < area_pages[area_[bank]]) pages_[area_[bank]][target] |= static_cast<std::uint16_t>(1U << bank);
            }
        }
        for (unsigned area = 0; area < area_count; ++area) {
            for (unsigned page = 0; page < area_pages[area]; ++page) {
                const unsigned banks = pages_[area][page];
                single_[area][page] = shared;
                if (std::popcount(banks) != 1) continue;
                const auto bank = static_cast<unsigned>(std::countr_zero(banks));
                single_[area][page] = static_cast<std::uint32_t>((bank_offset_[bank] + page - first_page_[bank]) * page_size);
            }
        }
    }

    std::vector<std::uint8_t> storage_;
    std::uint64_t mapping_revision_{};
    std::array<std::uint64_t, area_count> writes_{};
    std::array<unsigned, 9> bank_offset_{};  // en pages
    std::array<std::uint8_t, 9> control_{};
    std::array<unsigned, 9> area_{none, none, none, none, none, none, none, none, none};
    std::array<unsigned, 9> first_page_{};
    std::array<std::array<std::uint16_t, 41>, area_count> pages_{};
    // Début dans storage_ de la page vue par une seule banque, ou `shared` ;
    // déduit de pages_ par remap, hors état instantané.
    std::array<std::array<std::uint32_t, 41>, area_count> single_ = [] {
        std::array<std::array<std::uint32_t, 41>, area_count> table{};
        for (auto& pages : table) pages.fill(shared);
        return table;
    }();
};

} // namespace ravenemu::nds
