#pragma once

#include "ppu/engine2d.hpp"

#include <array>
#include <cstdint>

// Lignes d'un moteur 2D déjà à l'écran, et ce dont chacune dépend : ses
// registres et ses points de référence, la VRAM, les palettes, l'OAM et
// l'image 3D. Rien n'a changé depuis l'image précédente ? La ligne y est
// encore, identique : la machine ne la redessine pas. Un jeu à 30 images par
// seconde s'épargne ainsi une image sur deux. Hors état instantané.
namespace ravenemu::nds {

class DrawnLines {
public:
    struct Source {
        Engine2d::LineSource engine;
        // Somme des révisions des mémoires lues : elles ne font que croître,
        // et la somme ne se répète donc que si aucune n'a bougé.
        std::uint64_t revision{};
        bool on_top{};

        bool operator==(const Source&) const = default;
    };

    // Vrai si la ligne à l'écran vient de ces sources ; les retient sinon,
    // pour la ligne que l'appelant va dessiner.
    [[nodiscard]] bool holds(unsigned line, const Source& source) noexcept {
        auto& drawn = lines_[line];
        if (known_[line] && drawn == source) return true;
        drawn = source;
        known_[line] = true;
        return false;
    }
    // Les registres de la ligne que `holds` vient de retenir.
    [[nodiscard]] const Engine2d::LineSource& engine(unsigned line) const noexcept { return lines_[line].engine; }
    // La ligne à l'écran vient d'ailleurs.
    void forget(unsigned line) noexcept { known_[line] = false; }
    void forget() noexcept { known_.fill(false); }

private:
    std::array<Source, 192> lines_{};
    std::array<bool, 192> known_{};
};

} // namespace ravenemu::nds
