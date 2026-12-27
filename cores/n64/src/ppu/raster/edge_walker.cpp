#include "ppu/raster/edge_walker.hpp"

#include <algorithm>
#include <limits>

namespace ravenemu::n64 {

std::uint8_t covered_samples(const EdgeRow& row, std::int32_t x) noexcept {
    unsigned samples = 0;
    for (unsigned quarter = 0; quarter < 4; ++quarter) {
        // Colonnes 0 et 2 sur les sous-lignes paires, 1 et 3 sur les autres.
        const std::int32_t first = x * 4 + static_cast<std::int32_t>(quarter & 1U);
        const std::int32_t left = row.left[quarter];
        const std::int32_t right = row.right[quarter];
        samples |= (first >= left && first <= right ? 1U : 0U) << (quarter * 2U);
        samples |= (first + 2 >= left && first + 2 <= right ? 2U : 0U) << (quarter * 2U);
    }
    return static_cast<std::uint8_t>(samples);
}

EdgeWalker::EdgeWalker(const Primitive& primitive, const Scissor& scissor, bool whole_points, Rows rows) noexcept
    : primitive_(primitive), scissor_(scissor), whole_points_(whole_points), rows_(rows), line_(primitive.top >> 2),
      last_line_((std::min(primitive.bottom, scissor.bottom) - 1) >> 2), major_(std::int64_t{primitive.major.x} * 4),
      minor_(std::int64_t{primitive.upper.x} * 4) {
    // Une figure dont le milieu est avant la première ligne n'a que le bord du
    // bas.
    if (primitive.middle < line_ * 4) minor_ = std::int64_t{primitive.lower.x} * 4;
}

bool EdgeWalker::visible_line(std::int32_t y) const noexcept {
    // Le bord haut de la zone de tracé se compte en lignes entières.
    if (y < 0 || y < ((scissor_.top + 3) >> 2)) return false;
    if (scissor_.one_field && ((y & 1) != 0) != scissor_.odd_field) return false;
    if (rows_ == Rows::all) return true;
    return (((scissor_.one_field ? y >> 1 : y) & 1) != 0) == (rows_ == Rows::odd);
}

void EdgeWalker::walk_quarter(std::int32_t y, unsigned quarter, EdgeRow& row) noexcept {
    if (y == primitive_.middle) minor_ = std::int64_t{primitive_.lower.x} * 4;
    row.left[quarter] = 0;
    row.right[quarter] = -1;
    if (y >= primitive_.top && y < primitive_.bottom && y < scissor_.bottom) {
        const std::int64_t left = primitive_.major_on_left ? major_ : minor_;
        const std::int64_t right = primitive_.major_on_left ? minor_ : major_;
        if (right >= left) {
            // À gauche, la zone de tracé se compte en points entiers ; à droite,
            // en quarts de point. Un quart est dans la figure s'il est sur le
            // bord gauche ou après, et strictement avant le bord droit, au
            // dernier bit des bords près. Quand on ne trace que des points
            // entiers, tout point touché compte.
            const std::int64_t edge = whole_points_ ? left >> 16 : (left + 0xFFF8) >> 16;
            const std::int64_t first = std::max<std::int64_t>(edge, (scissor_.left + 3) & ~3);
            const std::int64_t last = whole_points_ ? std::min<std::int64_t>((right >> 16) | 3, scissor_.right | 3)
                                                    : std::min<std::int64_t>((right - 8) >> 16, scissor_.right - 1);
            if (last >= first) {
                row.left[quarter] = static_cast<std::int32_t>(first);
                row.right[quarter] = static_cast<std::int32_t>(last);
            }
        }
    }
    major_ += primitive_.major.slope;
    minor_ += y >= primitive_.middle ? primitive_.lower.slope : primitive_.upper.slope;
}

bool EdgeWalker::finish(EdgeRow& row) const noexcept {
    std::int32_t first = std::numeric_limits<std::int32_t>::max();
    std::int32_t last = -1;
    std::int32_t full_first = 0;
    std::int32_t full_last = std::numeric_limits<std::int32_t>::max();
    for (unsigned quarter = 0; quarter < 4; ++quarter) {
        const std::int32_t left = row.left[quarter];
        const std::int32_t right = row.right[quarter];
        if (right >= left) {
            first = std::min(first, left >> 2);
            last = std::max(last, right >> 2);
        }
        full_first = std::max(full_first, (left + 3) >> 2);
        full_last = std::min(full_last, (right + 1) / 4 - 1);
    }
    row.first = first;
    row.last = last;
    row.full_first = full_first;
    row.full_last = full_last;
    return last >= first;
}

bool EdgeWalker::next(EdgeRow& row) noexcept {
    while (line_ <= last_line_) {
        const std::int32_t line = line_++;
        row.y = line;
        row.row = row_++;
        row.major_x = static_cast<std::int32_t>((major_ + (primitive_.major_moves_out() ? std::int64_t{primitive_.major.slope} * 3 : 0)) >> 2);
        for (unsigned quarter = 0; quarter < 4; ++quarter) walk_quarter(line * 4 + static_cast<std::int32_t>(quarter), quarter, row);
        if (visible_line(line) && finish(row)) return true;
    }
    return false;
}

} // namespace ravenemu::n64
