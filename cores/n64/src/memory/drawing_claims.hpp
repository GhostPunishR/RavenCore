#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Les blocs de la mémoire centrale que des tracés confiés à un autre fil vont
// encore lire ou écrire. Le reste de la console s'en sert librement, sauf de
// ceux-là : y toucher attend les tracés concernés. Tout se passe donc comme
// si chaque commande du RDP s'exécutait à l'instant où elle est lue.
//
// Une commande est désignée par son rang ; elles s'exécutent dans l'ordre. Les
// blocs sont petits : un jeu garde souvent ses variables à quelques octets
// d'une texture ou d'une image, et ne doit pas attendre pour elles.
namespace ravenemu::n64 {

using DrawingRank = std::uint64_t;

// Celui qui sait attendre un tracé.
class DrawingWaiter {
public:
    // Rend le rang du dernier tracé fini, au moins `rank`.
    virtual DrawingRank wait_for(DrawingRank rank) noexcept = 0;

protected:
    ~DrawingWaiter() = default;
};

class DrawingClaims {
public:
    static constexpr std::uint32_t block_size = 256;

    explicit DrawingClaims(std::size_t bytes) : blocks_(bytes / block_size), changed_(bytes / block_size, true), drawn_pages_(bytes / page_size) {}

    void set_waiter(DrawingWaiter* waiter) noexcept { waiter_ = waiter; }

    // Réserve des octets à la suite ; l'adresse se replie sur 16 Mio.
    void claim(std::uint32_t address, std::uint32_t bytes, bool written, DrawingRank rank) noexcept {
        const std::uint32_t last = (address + bytes - 1U) / block_size;
        for (std::uint32_t block = address / block_size; block <= last; ++block) {
            const std::uint32_t index = block & (address_space / block_size - 1U);
            if (index >= blocks_.size()) continue;
            blocks_[index].used = rank;
            if (written) {
                blocks_[index].written = rank;
                changed_[index] = true;
                drawn_pages_[index / (page_size / block_size)] = rank;
            }
        }
        latest_ = rank;
    }

    // À appeler avant de toucher à un octet, ou à plusieurs du même bloc.
    void before_read(std::size_t address) noexcept { settle(blocks_[address / block_size].written); }
    void before_write(std::size_t address) noexcept {
        const std::size_t block = address / block_size;
        settle(blocks_[block].used);
        changed_[block] = true;
    }
    // Vrai si un tracé doit encore écrire dans la page de 4 Kio de cet octet.
    [[nodiscard]] bool is_page_drawn(std::size_t address) noexcept {
        const DrawingRank rank = drawn_pages_[address / page_size];
        if (rank > finished_) [[unlikely]] finished_ = waiter_->wait_for(finished_);
        return rank > finished_;
    }
    // Attend tous les tracés.
    void finish() noexcept { settle(latest_); }

    // Appelle `visit(adresse)` pour chaque bloc écrit depuis la dernière fois,
    // sauf ceux où l'on dessine encore : ils viendront plus tard.
    template <class Visit>
    void visit_changes(Visit visit) {
        if (waiter_ != nullptr) finished_ = waiter_->wait_for(finished_);
        for (std::size_t block = 0; block < blocks_.size(); ++block) {
            if (changed_[block] == 0 || blocks_[block].written > finished_) continue;
            changed_[block] = false;
            visit(block * block_size);
        }
    }
    void mark_all_changed() noexcept { std::fill(changed_.begin(), changed_.end(), std::uint8_t{true}); }

private:
    static constexpr std::uint32_t address_space = 0x01000000;
    static constexpr std::uint32_t page_size = 4096;

    struct Block {
        DrawingRank written = 0; // dernier tracé qui y écrit
        DrawingRank used = 0;    // dernier tracé qui y lit ou y écrit
    };

    void settle(DrawingRank rank) noexcept {
        if (rank > finished_) [[unlikely]] finished_ = waiter_->wait_for(rank);
    }

    std::vector<Block> blocks_;
    std::vector<std::uint8_t> changed_;
    std::vector<DrawingRank> drawn_pages_; // dernier tracé qui écrit dans chaque page
    DrawingRank latest_ = 0;
    DrawingRank finished_ = 0; // le dernier que l'on sait fini
    DrawingWaiter* waiter_ = nullptr;
};

} // namespace ravenemu::n64
