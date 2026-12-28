#pragma once

#include "ppu/raster/drawing_settings.hpp"
#include "ppu/raster/triangle.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// Triangles prêts à peindre, avec les réglages de chacun. Aucun ne relit ce qu'un autre
// du lot dessine : l'image se peint donc par bandes, dans n'importe quel ordre, pourvu
// que chaque bande suive celui des triangles.
namespace ravenemu::n3ds {

class DrawingBatch {
public:
    static constexpr std::int64_t band_rows = 8;  // un pavé de haut

    DrawingBatch() {
        settings_.reserve(settings_limit);
        triangles_.reserve(triangle_limit);
    }

    void clear() noexcept {
        settings_.clear();
        triangles_.clear();
        work_ = 0;
        begin_ = std::numeric_limits<std::int64_t>::max();
        end_ = 0;
    }
    // Les triangles suivants emploient ces réglages.
    void add(const DrawingSettings& settings) { settings_.push_back(settings); }
    // `work` : pixels à peindre, à peu près.
    void add(const PreparedTriangle& triangle, std::uint64_t work) {
        triangles_.push_back({triangle, &settings_.back()});
        work_ += work;
        begin_ = std::min(begin_, triangle.begin);
        end_ = std::max(end_, triangle.end);
    }

    [[nodiscard]] bool empty() const noexcept { return triangles_.empty(); }
    [[nodiscard]] bool has_settings() const noexcept { return !settings_.empty(); }
    [[nodiscard]] bool takes_settings() const noexcept { return settings_.size() < settings_limit; }
    // Assez de travail pour ne plus attendre d'autres triangles.
    [[nodiscard]] bool full() const noexcept { return triangles_.size() == triangle_limit || work_ >= work_limit; }
    [[nodiscard]] std::uint64_t work() const noexcept { return work_; }

    [[nodiscard]] std::int64_t first_band() const noexcept { return begin_ / band_rows; }
    [[nodiscard]] std::int64_t last_band() const noexcept { return empty() ? 0 : (end_ - 1) / band_rows + 1; }  // exclue
    // Peint tout ce que le lot dessine dans une bande.
    template <class Painter>
    void paint_band(std::int64_t band, Painter& painter) const {
        const auto top = band * band_rows, bottom = top + band_rows;
        for (const auto& [triangle, settings] : triangles_)
            if (triangle.begin < bottom && triangle.end > top)
                painter.paint(*settings, triangle, std::max(triangle.begin, top), std::min(triangle.end, bottom));
    }

    std::uint32_t texture_age{};  // les textures lues pour un autre âge ont pu changer

private:
    static constexpr std::size_t settings_limit = 64;
    static constexpr std::size_t triangle_limit = 512;
    static constexpr std::uint64_t work_limit = 48U * 1024U;  // une moitié d'écran

    struct Command {
        PreparedTriangle triangle;
        const DrawingSettings* settings;
    };
    // Places réservées d'avance : un réglage ne change jamais d'adresse.
    std::vector<DrawingSettings> settings_;
    std::vector<Command> triangles_;
    std::uint64_t work_{};
    std::int64_t begin_{std::numeric_limits<std::int64_t>::max()}, end_{};
};

} // namespace ravenemu::n3ds
