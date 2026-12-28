#include "ppu/geometry/clipper.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::array<ClipPlane, 6> volume{{
    {1.0F, 0.0F, 0.0F, 1.0F},
    {-1.0F, 0.0F, 0.0F, 1.0F},
    {0.0F, 1.0F, 0.0F, 1.0F},
    {0.0F, -1.0F, 0.0F, 1.0F},
    {0.0F, 0.0F, 1.0F, 1.0F},
    {0.0F, 0.0F, -1.0F, 0.0F},
}};

[[nodiscard]] float distance(const Vertex& vertex, const ClipPlane& plane) noexcept {
    return vertex[0] * plane[0] + vertex[1] * plane[1] + vertex[2] * plane[2] + vertex[3] * plane[3];
}

} // namespace

std::span<const Vertex> Clipper::clip(const Vertex& a, const Vertex& b, const Vertex& c, const std::optional<ClipPlane>& extra) {
    auto* polygon = &polygons_[0];
    auto* other = &polygons_[1];
    (*polygon)[0] = a;
    (*polygon)[1] = b;
    (*polygon)[2] = c;
    std::size_t count = 3;

    const auto cut = [&](const ClipPlane& plane) {
        std::array<float, vertex_limit> distances{};
        bool outside = false;
        for (std::size_t index = 0; index < count; ++index) {
            distances[index] = distance((*polygon)[index], plane);
            // Écrit ainsi, un NaN est dehors.
            outside |= !(distances[index] >= 0.0F);
        }
        if (!outside) return;
        std::size_t kept = 0;
        // Un polygone convexe gagne au plus un sommet par plan ; l'arrondi peut en
        // faire un qui ne l'est plus tout à fait.
        for (std::size_t index = 0; index < count && kept + 2U <= other->size(); ++index) {
            const auto following = (index + 1U) % count;
            const auto here = distances[index];
            const auto there = distances[following];
            if (here >= 0.0F) (*other)[kept++] = (*polygon)[index];
            if ((here >= 0.0F && there < 0.0F) || (here < 0.0F && there >= 0.0F)) {
                // Toujours depuis le sommet intérieur : deux triangles voisins coupent
                // leur côté commun au même point.
                const bool leaving = here >= 0.0F;
                const auto& inside = (*polygon)[leaving ? index : following];
                const auto& beyond = (*polygon)[leaving ? following : index];
                const auto near = leaving ? here : there;
                const auto far = leaving ? there : here;
                const auto part = near / (near - far);
                auto& vertex = (*other)[kept++];
                for (std::size_t component = 0; component < semantic::count; ++component)
                    vertex[component] = inside[component] + (beyond[component] - inside[component]) * part;
            }
        }
        std::swap(polygon, other);
        count = kept;
    };
    for (const auto& plane : volume) {
        cut(plane);
        if (count < 3) return {};
    }
    if (extra) cut(*extra);
    if (count < 3) return {};
    return {polygon->data(), count};
}

} // namespace ravenemu::n3ds
