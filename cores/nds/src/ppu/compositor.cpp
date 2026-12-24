#include "ppu/engine2d.hpp"

#include <algorithm>
#include <array>

// Composition d'une ligne (GBATEK, « LCD I/O Window Feature » et « LCD I/O
// Color Special Effects ») : la fenêtre du point choisit les calques et les
// effets permis ; les deux calques visibles du dessus, dans l'ordre des
// priorités, se mélangent selon BLDCNT, BLDALPHA et BLDY. Chaque étape traite
// la ligne entière, en boucles sans branche que le compilateur vectorise.
namespace ravenemu::nds {

namespace {

constexpr unsigned width = Engine2d::width;
using Line = std::array<std::uint16_t, width>;

// Bit de chaque calque dans BLDCNT, WININ et WINOUT : fonds 0 à 3, objets,
// couleur de fond (BLDCNT) ou effets permis (fenêtres).
constexpr std::uint16_t object_bit = 1U << 4U;
constexpr std::uint16_t backdrop_bit = 1U << 5U;
constexpr std::uint16_t effects_bit = 1U << 5U;
// Alpha d'un point opaque du calque 3D.
constexpr unsigned opaque_alpha = 31;

// Masque de 16 bits, pour des boucles que le compilateur vectorise.
constexpr std::uint16_t mask_of(bool condition) noexcept { return condition ? 0xffffU : 0U; }
constexpr std::uint16_t select(std::uint16_t mask, std::uint16_t chosen, std::uint16_t other) noexcept {
    return static_cast<std::uint16_t>((chosen & mask) | (other & ~mask));
}

// Pose un calque devant les précédents, aux points de `shown` (masques).
void paint(TopLayers& top, const Line& colors, std::uint16_t layer, const Line& shown) noexcept {
    for (unsigned x = 0; x < width; ++x) {
        top.below[x] = select(shown[x], top.color[x], top.below[x]);
        top.below_layer[x] = select(shown[x], top.layer[x], top.below_layer[x]);
        top.color[x] = select(shown[x], colors[x], top.color[x]);
        top.layer[x] = select(shown[x], layer, top.layer[x]);
    }
}

// Lignes d'une fenêtre, sur 8 bits ; un début après la fin passe par le bord.
bool inside_vertically(unsigned line, std::uint16_t range) noexcept {
    const auto first = static_cast<unsigned>(range >> 8U);
    const auto last = range & 0xffU;
    const auto y = line & 0xffU;
    return first <= last ? y >= first && y < last : y >= first || y < last;
}

// Points d'une fenêtre : X2 = 0 vaut 256, X1 = X2 = 0 n'affiche rien, et un
// début après la fin passe par le bord.
void fill_window(Line& allowed, std::uint16_t range, std::uint16_t layers) noexcept {
    const auto first = static_cast<unsigned>(range >> 8U);
    auto last = static_cast<unsigned>(range & 0xffU);
    if (first == 0 && last == 0) return;
    if (last == 0) last = width;
    if (first <= last) {
        std::fill(allowed.begin() + first, allowed.begin() + last, layers);
        return;
    }
    std::fill(allowed.begin() + first, allowed.end(), layers);
    std::fill(allowed.begin(), allowed.begin() + last, layers);
}

// Une intensité de 5 bits, à `shift` d'une couleur.
constexpr std::uint16_t channel(unsigned color, unsigned shift) noexcept { return static_cast<std::uint16_t>((color >> shift) & 31U); }

// Mélange des deux calques du dessus, aux points de `shown` ; `eva` et `evb`
// en seizièmes, par point.
void blend(TopLayers& top, const Line& eva, const Line& evb, const Line& shown) noexcept {
    for (unsigned shift = 0; shift < 15; shift += 5) {
        for (unsigned x = 0; x < width; ++x) {
            const auto a = static_cast<std::uint16_t>(channel(top.color[x], shift) * eva[x]);
            const auto b = static_cast<std::uint16_t>(channel(top.below[x], shift) * evb[x]);
            const auto sum = static_cast<std::uint16_t>(static_cast<std::uint16_t>(a + b) >> 4U);
            const auto mixed = static_cast<std::uint16_t>(std::min<std::uint16_t>(sum, 31U) << shift);
            const auto others = static_cast<std::uint16_t>(top.color[x] & ~(31U << shift));
            top.color[x] = select(shown[x], others | mixed, top.color[x]);
        }
    }
}

// Éclaircissement ou assombrissement du calque du dessus, aux points de `shown`.
void fade(TopLayers& top, std::uint16_t evy, bool brighter, const Line& shown) noexcept {
    for (unsigned shift = 0; shift < 15; shift += 5) {
        for (unsigned x = 0; x < width; ++x) {
            const auto value = channel(top.color[x], shift);
            const auto range = static_cast<std::uint16_t>(brighter ? 31U - value : value);
            const auto change = static_cast<std::uint16_t>(static_cast<std::uint16_t>(range * evy) >> 4U);
            const auto faded = static_cast<std::uint16_t>((brighter ? value + change : value - change) << shift);
            const auto others = static_cast<std::uint16_t>(top.color[x] & ~(31U << shift));
            top.color[x] = select(shown[x], others | faded, top.color[x]);
        }
    }
}

} // namespace

// Calques permis à chaque point (bits 0-3 fonds, 4 objets, 5 effets) : WIN0,
// puis WIN1, puis la fenêtre d'objets, sinon l'extérieur ; tout sans fenêtre.
void Engine2d::window_masks(unsigned line, const ObjectLine* objects, std::span<std::uint16_t, width> out) const noexcept {
    const auto control = display_control();
    std::array<std::uint16_t, width> allowed;
    allowed.fill((control & 0xe000U) == 0 ? 0x3fU : half(0x4a) & 0x3fU);
    if ((control & 0x8000U) != 0 && objects != nullptr) {
        const auto layers = static_cast<std::uint16_t>((half(0x4a) >> 8U) & 0x3fU);
        for (unsigned x = 0; x < width; ++x) allowed[x] = objects->window[x] ? layers : allowed[x];
    }
    if ((control & 0x4000U) != 0 && inside_vertically(line, half(0x46))) fill_window(allowed, half(0x42), (half(0x48) >> 8U) & 0x3fU);
    if ((control & 0x2000U) != 0 && inside_vertically(line, half(0x44))) fill_window(allowed, half(0x40), half(0x48) & 0x3fU);
    std::copy(allowed.begin(), allowed.end(), out.begin());
}

void Engine2d::compose_pixels(unsigned line, const Layers& layers, const ObjectLine* objects, std::uint16_t backdrop,
                              std::span<std::uint16_t, width> out) const {
    std::array<std::uint16_t, width> allowed;
    window_masks(line, objects, allowed);
    TopLayers top;
    top.color.fill(backdrop);
    top.layer.fill(backdrop_bit);
    top.below = top.color;
    top.below_layer = top.layer;
    // Du fond vers l'avant : par priorité décroissante, les fonds du plus grand
    // numéro au plus petit, puis les objets, devant les fonds de même priorité.
    const auto objects_on = objects != nullptr && (display_control() & 0x1000U) != 0;
    Line shown;
    for (unsigned priority = 4; priority-- > 0;) {
        for (unsigned bg = 4; bg-- > 0;) {
            if (!layers.present[bg] || (bg_control(bg) & 3U) != priority) continue;
            const auto& colors = layers.colors[bg];
            const auto bit = static_cast<std::uint16_t>(1U << bg);
            for (unsigned x = 0; x < width; ++x) shown[x] = mask_of(((colors[x] & 0x8000U) | (~allowed[x] & bit)) == 0);
            paint(top, colors, bit, shown);
        }
        if (!objects_on || (objects->priorities & (1U << priority)) == 0) continue;
        for (unsigned x = 0; x < width; ++x) {
            const auto other_priority = objects->priority[x] ^ priority;
            shown[x] = mask_of(((objects->color[x] & ObjectLine::transparent) | (~allowed[x] & object_bit) | other_priority) == 0);
        }
        paint(top, objects->color, object_bit, shown);
    }
    apply_effects(top, layers, objects_on && objects->any_semi_transparent ? objects : nullptr, allowed);
    std::copy(top.color.begin(), top.color.end(), out.begin());
}

// `objects` : nul si la ligne n'a aucun point semi-transparent.
void Engine2d::apply_effects(TopLayers& top, const Layers& layers, const ObjectLine* objects,
                             const std::array<std::uint16_t, width>& allowed) const noexcept {
    const auto control = half(0x50);
    const auto mode = (control >> 6U) & 3U;
    // Points translucides de la 3D, au-dessus : comme ceux d'un objet
    // semi-transparent, ils se mélangent sans que BLDCNT désigne BG0 en première
    // cible, et même où la fenêtre interdit les effets (GBATEK, « DS 3D Final 2D
    // Output »).
    Line translucent;
    std::uint16_t any_translucent = 0;
    if (layers.three_d)
        for (unsigned x = 0; x < width; ++x) {
            translucent[x] = mask_of(top.layer[x] == 1U) & mask_of(layers.alpha[x] < opaque_alpha);
            any_translucent |= translucent[x];
        }
    if (mode == 0 && objects == nullptr && any_translucent == 0) return;
    const auto first_targets = static_cast<std::uint16_t>(control & 0x3fU);
    const auto second_targets = static_cast<std::uint16_t>((control >> 8U) & 0x3fU);
    // Première cible : calque choisi par BLDCNT, là où la fenêtre permet les effets.
    Line first;
    for (unsigned x = 0; x < width; ++x)
        first[x] = mask_of((top.layer[x] & first_targets) != 0) & mask_of((allowed[x] & effects_bit) != 0);
    Line blended;
    blended.fill(0);
    if (mode == 1 || objects != nullptr || any_translucent != 0) {
        if (mode == 1) blended = first;
        if (any_translucent != 0)
            for (unsigned x = 0; x < width; ++x) blended[x] |= translucent[x];
        if (objects != nullptr)  // un objet semi-transparent se mélange dans tous les modes
            for (unsigned x = 0; x < width; ++x)
                blended[x] = static_cast<std::uint16_t>(blended[x] | (mask_of(objects->semi_transparent[x]) & mask_of(top.layer[x] == object_bit) &
                                                                      mask_of((allowed[x] & effects_bit) != 0)));
        for (unsigned x = 0; x < width; ++x) blended[x] &= mask_of((top.below_layer[x] & second_targets) != 0);
        Line eva;
        Line evb;
        eva.fill(static_cast<std::uint16_t>(std::min<unsigned>(half(0x52) & 31U, 16U)));
        evb.fill(static_cast<std::uint16_t>(std::min<unsigned>((half(0x52) >> 8U) & 31U, 16U)));
        if (layers.three_d) {  // calque 3D devant : EVA et EVB tirés de l'alpha du point, l'opaque restant opaque
            for (unsigned x = 0; x < width; ++x) {
                const auto three_d = mask_of(top.layer[x] == 1U);
                const std::uint16_t weight = select(mask_of(layers.alpha[x] == opaque_alpha), 16U, layers.alpha[x] / 2U);
                eva[x] = select(three_d, weight, eva[x]);
                evb[x] = select(three_d, 16U - weight, evb[x]);
            }
        }
        blend(top, eva, evb, blended);
    }
    if (mode < 2) return;
    for (unsigned x = 0; x < width; ++x) first[x] = static_cast<std::uint16_t>(first[x] & ~blended[x]);
    fade(top, static_cast<std::uint16_t>(std::min<unsigned>(half(0x54) & 31U, 16U)), mode == 2, first);
}

} // namespace ravenemu::nds
