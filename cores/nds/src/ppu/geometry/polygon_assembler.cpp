#include "ppu/geometry/polygon_assembler.hpp"

#include <algorithm>
#include <bit>

namespace ravenemu::nds::geometry {

namespace {

constexpr unsigned separate_triangles = 0;
constexpr unsigned separate_quads = 1;
constexpr unsigned triangle_strip = 2;

constexpr std::int32_t sign_extend(std::uint32_t value, unsigned bits) noexcept {
    const auto shift = 32U - bits;
    return static_cast<std::int32_t>(value << shift) >> shift;
}

constexpr std::uint8_t expand_color(std::uint32_t five) noexcept { return static_cast<std::uint8_t>(five * 2 + (five + 31) / 32); }

constexpr std::int16_t wrap16(std::int64_t value) noexcept { return static_cast<std::int16_t>(static_cast<std::uint16_t>(value & 0xffff)); }

// Quotient arrondi vers le haut, pour un diviseur positif.
constexpr std::int64_t divide_rounding_up(std::int64_t numerator, std::int64_t divisor) noexcept {
    const auto quotient = numerator / divisor;
    return numerator % divisor > 0 ? quotient + 1 : quotient;
}

constexpr int sign(std::int64_t value) noexcept { return (value > 0) - (value < 0); }

// Sens des trois premiers sommets avant le découpage, vus de face : signe du
// déterminant de leurs (x, y, w), positif dans le sens inverse des aiguilles
// d'une montre. Exact tant que les coordonnées tiennent sur 31 bits : le
// produit vectoriel des deux premiers se coupe en deux moitiés.
int turning(std::span<const ClipVertex> polygon) noexcept {
    constexpr std::array<std::size_t, 3> axes{0, 1, 3};
    std::uint64_t largest = 0;
    for (const auto& vertex : polygon.first(3))
        for (const auto axis : axes) {
            const auto coordinate = vertex.position[axis];
            largest = std::max(largest, static_cast<std::uint64_t>(coordinate < 0 ? ~coordinate : coordinate));
        }
    const auto shift = std::max(0, static_cast<int>(std::bit_width(largest)) - 30);
    const auto at = [&](std::size_t vertex, std::size_t axis) { return polygon[vertex].position[axes[axis % 3]] >> shift; };
    std::int64_t high = 0;
    std::int64_t low = 0;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        const auto product = at(0, axis + 1) * at(1, axis + 2) - at(0, axis + 2) * at(1, axis + 1);
        high += (product >> 31) * at(2, axis);
        low += (product & 0x7fff'ffff) * at(2, axis);
    }
    high += low >> 31;
    return high != 0 ? sign(high) : sign(low & 0x7fff'ffff);
}

// Le même sens d'après l'aire signée à l'écran (y vers le haut), quand les
// trois premiers sommets sont alignés ; nul pour un segment.
int turning(std::span<const Vertex> vertices) noexcept {
    std::int64_t area = 0;
    for (std::size_t index = 0; index < vertices.size(); ++index) {
        const auto& a = vertices[index];
        const auto& b = vertices[(index + 1) % vertices.size()];
        area += std::int64_t{a.screen_x} * b.screen_y - std::int64_t{b.screen_x} * a.screen_y;
    }
    return sign(area);
}

} // namespace

void PolygonAssembler::set_color(std::uint32_t parameter) noexcept {
    color_ = {expand_color(parameter & 31U), expand_color((parameter >> 5U) & 31U), expand_color((parameter >> 10U) & 31U)};
}

void PolygonAssembler::set_texcoord(std::uint32_t parameter, const Matrix& m) noexcept {
    texcoord_ = {static_cast<std::int16_t>(parameter & 0xffffU), static_cast<std::int16_t>(parameter >> 16U)};
    switch (texture_ >> 30U) {
    case 0: texture_coordinates_ = texcoord_; break;
    case 1: {  // (S, T, 1/16, 1/16) × matrice : 4 + 12 bits de fraction, ramenés à 4
        const std::int64_t s = texcoord_[0];
        const std::int64_t t = texcoord_[1];
        texture_coordinates_ = {wrap16((s * m[0] + t * m[4] + m[8] + m[12]) >> 12), wrap16((s * m[1] + t * m[5] + m[9] + m[13]) >> 12)};
        break;
    }
    default: break;  // modes 2 et 3 : au NORMAL et au VTX
    }
}

void PolygonAssembler::set_normal_texcoord(std::uint32_t parameter, const Matrix& m) noexcept {
    if ((texture_ >> 30U) != 2) return;
    // Normale sur 9 bits de fraction × matrice (12) : 21 bits, ramenés à 4.
    const std::int64_t x = sign_extend(parameter, 10);
    const std::int64_t y = sign_extend(parameter >> 10U, 10);
    const std::int64_t z = sign_extend(parameter >> 20U, 10);
    const auto product = [&](unsigned column) { return (x * m[column] + y * m[4 + column] + z * m[8 + column]) >> 17; };
    texture_coordinates_ = {wrap16(product(0) + texcoord_[0]), wrap16(product(1) + texcoord_[1])};
}

void PolygonAssembler::begin(std::uint32_t parameter) noexcept {
    in_list_ = true;
    primitive_ = parameter & 3U;
    attributes_ = pending_attributes_;
    pending_.clear();
    strip_polygons_ = 0;
    previous_stored_whole_ = false;
}

void PolygonAssembler::vertex(unsigned command, std::uint32_t first, std::uint32_t second, const Matrix& clip, const Matrix& texture) {
    auto& [x, y, z] = position_;
    const auto low = static_cast<std::int32_t>(static_cast<std::int16_t>(first & 0xffffU));
    const auto high = static_cast<std::int32_t>(static_cast<std::int16_t>(first >> 16U));
    switch (command) {
    case 0x23:  // VTX_16
        x = low;
        y = high;
        z = static_cast<std::int16_t>(second & 0xffffU);
        break;
    case 0x24:  // VTX_10 : 6 bits de fraction
        x = sign_extend(first, 10) * 64;
        y = sign_extend(first >> 10U, 10) * 64;
        z = sign_extend(first >> 20U, 10) * 64;
        break;
    case 0x25:  // VTX_XY
        x = low;
        y = high;
        break;
    case 0x26:  // VTX_XZ
        x = low;
        z = high;
        break;
    case 0x27:  // VTX_YZ
        y = low;
        z = high;
        break;
    default:  // VTX_DIFF : 9 bits de fraction ÷ 8, soit des unités de 12 bits
        x = wrap16(std::int64_t{x} + sign_extend(first, 10));
        y = wrap16(std::int64_t{y} + sign_extend(first >> 10U, 10));
        z = wrap16(std::int64_t{z} + sign_extend(first >> 20U, 10));
        break;
    }
    if (!in_list_) return;
    add_vertex(clip, texture);
}

void PolygonAssembler::add_vertex(const Matrix& clip, const Matrix& m) {
    const auto [x, y, z] = position_;
    if ((texture_ >> 30U) == 3) {  // sommet × matrice (24 bits de fraction) + S, T (4 bits)
        const auto product = [&](unsigned column) {
            return (std::int64_t{x} * m[column] + std::int64_t{y} * m[4 + column] + std::int64_t{z} * m[8 + column]) >> 20;
        };
        texture_coordinates_ = {wrap16(product(0) + texcoord_[0]), wrap16(product(1) + texcoord_[1])};
    }
    const auto position = transform({x, y, z, one}, clip);
    ClipVertex vertex;
    for (unsigned index = 0; index < 4; ++index) vertex.position[index] = position[index];
    for (unsigned index = 0; index < 3; ++index) vertex.color[index] = color_[index];
    vertex.texture = {texture_coordinates_[0], texture_coordinates_[1]};
    pending_.push_back(vertex);

    switch (primitive_) {
    case separate_triangles:
    case separate_quads:
        if (pending_.size() < (primitive_ == separate_triangles ? 3U : 4U)) return;
        complete(pending_, false, 0);
        pending_.clear();
        return;
    case triangle_strip:
        if (pending_.size() < 3) return;
        complete(pending_, (strip_polygons_ & 1U) != 0, strip_polygons_ > 0 ? 2 : 0);
        pending_.erase(pending_.begin());
        break;
    default:  // bande de quadrilatères : v0, v1, v3, v2
        if (pending_.size() < 4) return;
        const std::array<ClipVertex, 4> quad{pending_[0], pending_[1], pending_[3], pending_[2]};
        complete(quad, false, strip_polygons_ > 0 ? 2 : 0);
        pending_.erase(pending_.begin(), pending_.begin() + 2);
        break;
    }
    ++strip_polygons_;
}

Vertex PolygonAssembler::to_vertex(const ClipVertex& source) const noexcept {
    Vertex vertex;
    for (unsigned index = 0; index < 4; ++index) vertex.clip[index] = static_cast<std::int32_t>(source.position[index]);
    const std::int64_t x1 = viewport_ & 0xffU;
    const std::int64_t y1 = (viewport_ >> 8U) & 0xffU;
    const std::int64_t width = static_cast<std::int64_t>((viewport_ >> 16U) & 0xffU) - x1 + 1;
    const std::int64_t height = static_cast<std::int64_t>(viewport_ >> 24U) - y1 + 1;
    const auto w = source.position[3];
    vertex.screen_x = static_cast<std::int32_t>(w == 0 ? x1 : (source.position[0] + w) * width / (2 * w) + x1);
    // GBATEK ne dit pas comment Y s'arrondit. Les captures d'une console (polyrastertest)
    // montrent une troncature dans le sens du balayage, de haut en bas : vu depuis Y1,
    // en bas, le quotient s'arrondit donc vers le haut.
    vertex.screen_y = static_cast<std::int32_t>(w == 0 ? y1 : divide_rounding_up((source.position[1] + w) * height, 2 * w) + y1);
    for (unsigned index = 0; index < 3; ++index) vertex.color[index] = static_cast<std::uint8_t>(source.color[index]);
    vertex.s = static_cast<std::int16_t>(source.texture[0]);
    vertex.t = static_cast<std::int16_t>(source.texture[1]);
    return vertex;
}

bool PolygonAssembler::hidden_one_dot(std::span<const Vertex> vertices) const noexcept {
    if ((attributes_ & 0x2000U) != 0) return false;
    const auto& first = vertices.front();
    const auto one_point = std::all_of(vertices.begin(), vertices.end(), [&](const Vertex& vertex) {
        return vertex.screen_x == first.screen_x && vertex.screen_y == first.screen_y;
    });
    // W sur 12 bits de fraction, DISP_1DOT_DEPTH sur 3 : visible si un sommet est assez proche.
    const auto far = std::all_of(vertices.begin(), vertices.end(),
                                 [&](const Vertex& vertex) { return vertex.clip[3] > std::int32_t(one_dot_depth_ << 9U); });
    return one_point && far;
}

std::span<const Vertex> PolygonAssembler::project(const ClipResult& result, ScreenVertices& screen) const noexcept {
    if (result.crosses_far && (attributes_ & 0x1000U) == 0) return {};
    // Un quadrilatère croisé, forme « interdite » pour GBATEK (« Prohibited Quad
    // shapes »), peut dépasser une fois découpé les 10 sommets d'un polygone.
    // GBATEK ne dit pas ce que fait la console ; RavenCore ne le garde pas.
    if (result.vertices.size() > screen.size()) return {};
    for (std::size_t index = 0; index < result.vertices.size(); ++index) screen[index] = to_vertex(result.vertices[index]);
    return {screen.data(), result.vertices.size()};
}

bool PolygonAssembler::box_visible(std::span<const std::uint32_t> parameters, const Matrix& clip) noexcept {
    const auto value = [&](unsigned index) {
        return std::int64_t{static_cast<std::int16_t>((parameters[index / 2] >> ((index & 1U) * 16U)) & 0xffffU)};
    };
    std::array<ClipVertex, 8> corners;  // bits 0, 1 et 2 : largeur, hauteur et profondeur ajoutées
    for (unsigned corner = 0; corner < corners.size(); ++corner) {
        std::array<std::int32_t, 4> position{0, 0, 0, one};
        for (unsigned axis = 0; axis < 3; ++axis)
            position[axis] = wrap16(value(axis) + (((corner >> axis) & 1U) != 0 ? value(3 + axis) : 0));
        const auto transformed = transform(position, clip);
        std::copy(transformed.begin(), transformed.end(), corners[corner].position.begin());
    }
    constexpr std::array<std::array<std::size_t, 4>, 6> faces{
        {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}}};
    return std::any_of(faces.begin(), faces.end(), [&](const auto& face) {
        const std::array<ClipVertex, 4> polygon{corners[face[0]], corners[face[1]], corners[face[2]], corners[face[3]]};
        ScreenVertices screen;
        const auto vertices = project(clipper_.clip(polygon), screen);
        return !vertices.empty() && !hidden_one_dot(vertices);
    });
}

void PolygonAssembler::complete(std::span<const ClipVertex> polygon, bool flip, std::size_t shared) {
    const auto stored_before = previous_stored_whole_;
    previous_stored_whole_ = false;
    const auto result = clipper_.clip(polygon);
    ScreenVertices screen;
    const auto vertices = project(result, screen);
    if (vertices.empty()) return;
    auto turn = turning(polygon);
    if (turn == 0) turn = turning(vertices);
    const auto back = (turn < 0) != flip;
    if (turn != 0 && (attributes_ & (back ? 0x40U : 0x80U)) == 0) return;
    if (hidden_one_dot(vertices)) return;

    const auto reuse = shared > 0 && stored_before && !result.clipped ? shared : 0;
    if (building_.polygons.size() >= PolygonRam::max_polygons ||
        building_.vertices.size() + vertices.size() - reuse > PolygonRam::max_vertices) {
        overflow_ = true;
        return;
    }
    Polygon stored;
    stored.attributes = attributes_;
    stored.texture = texture_;
    stored.palette = palette_;
    stored.count = static_cast<unsigned>(vertices.size());
    stored.clockwise = turn < 0;
    for (std::size_t index = 0; index < vertices.size(); ++index) {
        if (index < reuse) {
            stored.vertices[index] = previous_shared_[index];
            continue;
        }
        stored.vertices[index] = static_cast<std::uint16_t>(building_.vertices.size());
        building_.vertices.push_back(vertices[index]);
    }
    building_.polygons.push_back(stored);
    if (result.clipped) return;
    previous_stored_whole_ = true;
    previous_shared_ = primitive_ == triangle_strip ? std::array<std::uint16_t, 2>{stored.vertices[1], stored.vertices[2]}
                                                    : std::array<std::uint16_t, 2>{stored.vertices[3], stored.vertices[2]};
}

void PolygonAssembler::swap(std::uint32_t parameters) {
    rendering_ = std::move(building_);
    rendering_.revision = ++swaps_;
    building_ = PolygonRam{};
    building_.swap_parameters = parameters & 3U;
    previous_stored_whole_ = false;  // ses sommets sont dans l'autre jeu
}

} // namespace ravenemu::nds::geometry
