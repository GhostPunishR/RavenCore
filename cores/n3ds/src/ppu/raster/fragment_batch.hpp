#pragma once

#include "ppu/geometry/vertex.hpp"
#include "ppu/pixel_format.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

// Pixels voisins d'une même ligne, traités ensemble à chaque étape du tracé : les
// réglages ne sont examinés qu'une fois par lot, et le compilateur vectorise les calculs.
namespace ravenemu::n3ds {

inline constexpr std::size_t batch_size = 16;

template <class Value>
using PerFragment = std::array<Value, batch_size>;

// Bit n : pixel n du lot.
using FragmentMask = std::uint32_t;

// Couleurs rangées par composante : tous les rouges, puis les verts, les bleus et les alphas.
struct ColorBatch {
    static constexpr std::size_t rgb_size = 3 * batch_size;
    alignas(16) std::array<std::uint8_t, 4 * batch_size> values{};

    [[nodiscard]] std::uint8_t* channel(std::size_t number) noexcept { return values.data() + number * batch_size; }
    [[nodiscard]] const std::uint8_t* channel(std::size_t number) const noexcept { return values.data() + number * batch_size; }
    [[nodiscard]] Color get(std::size_t fragment) const noexcept {
        return {values[fragment], values[batch_size + fragment], values[2 * batch_size + fragment], values[3 * batch_size + fragment]};
    }
    void set(std::size_t fragment, Color color) noexcept {
        values[fragment] = color.red;
        values[batch_size + fragment] = color.green;
        values[2 * batch_size + fragment] = color.blue;
        values[3 * batch_size + fragment] = color.alpha;
    }
    void fill(Color color) noexcept {
        std::fill_n(channel(0), batch_size, color.red);
        std::fill_n(channel(1), batch_size, color.green);
        std::fill_n(channel(2), batch_size, color.blue);
        std::fill_n(channel(3), batch_size, color.alpha);
    }
};

struct FragmentBatch {
    std::uint32_t count{};
    PerFragment<std::uint32_t> place{};  // rang de chaque pixel dans les tampons
    PerFragment<float> depth{};          // de 0 à 1
    PerFragment<float> w{};
    // Composantes interpolées, par numéro ; seules celles que le tracé emploie sont calculées.
    std::array<PerFragment<float>, semantic::count> values{};
};

// Produit de deux fractions sur 8 bits, arrondi.
[[nodiscard]] constexpr std::uint32_t scale_byte(std::uint32_t product) noexcept {
    const auto rounded = product + 128U;
    return (rounded + (rounded >> 8U)) >> 8U;
}

// Fonctions de comparaison des tests d'alpha, de profondeur et de stencil.
enum class Comparison : std::uint8_t { never, always, equal, not_equal, less, less_equal, greater, greater_equal };

template <class Left, class Right>
[[nodiscard]] FragmentMask compare_batch(Comparison comparison, std::uint32_t count, Left&& left, Right&& right) noexcept {
    const auto collect = [&](auto&& test) {
        FragmentMask mask = 0;
        for (std::uint32_t index = 0; index < count; ++index) mask |= static_cast<FragmentMask>(test(left(index), right(index))) << index;
        return mask;
    };
    switch (comparison) {
    case Comparison::never: return 0;
    case Comparison::equal: return collect([](auto a, auto b) { return a == b; });
    case Comparison::not_equal: return collect([](auto a, auto b) { return a != b; });
    case Comparison::less: return collect([](auto a, auto b) { return a < b; });
    case Comparison::less_equal: return collect([](auto a, auto b) { return a <= b; });
    case Comparison::greater: return collect([](auto a, auto b) { return a > b; });
    case Comparison::greater_equal: return collect([](auto a, auto b) { return a >= b; });
    case Comparison::always: break;
    }
    return (FragmentMask{1} << count) - 1U;
}

} // namespace ravenemu::n3ds
