#include "ppu/raster/frame_buffer.hpp"

#include <algorithm>
#include <bit>
#include <utility>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

struct Depth16 {
    static constexpr std::uint32_t size = 2;
    static constexpr std::uint32_t largest = 0xffff;
    static std::uint32_t read(const std::uint8_t* bytes) noexcept { return pixel::half(bytes); }
    static void write(std::uint8_t* bytes, std::uint32_t value) noexcept { pixel::put_half(bytes, value); }
};
template <std::uint32_t Size>
struct Depth24 {
    static constexpr std::uint32_t size = Size;
    static constexpr std::uint32_t largest = 0xff'ffff;
    static std::uint32_t read(const std::uint8_t* bytes) noexcept { return pixel::half(bytes) | std::uint32_t{bytes[2]} << 16U; }
    static void write(std::uint8_t* bytes, std::uint32_t value) noexcept {
        pixel::put_half(bytes, value);
        bytes[2] = static_cast<std::uint8_t>(value >> 16U);
    }
};

[[nodiscard]] std::uint8_t stencil_result(std::uint8_t operation, std::uint8_t value, std::uint8_t reference) noexcept {
    switch (operation) {
    case 1: return 0;
    case 2: return reference;
    case 3: return value == 255 ? value : static_cast<std::uint8_t>(value + 1U);
    case 4: return value == 0 ? value : static_cast<std::uint8_t>(value - 1U);
    case 5: return static_cast<std::uint8_t>(~value);
    case 6: return static_cast<std::uint8_t>(value + 1U);
    case 7: return static_cast<std::uint8_t>(value - 1U);
    default: return value;
    }
}

} // namespace

template <class Function>
decltype(auto) FrameBuffer::with_color_format(Function&& function) const {
    switch (color_format_) {
    case ColorFormat::rgba8: return std::forward<Function>(function)(pixel::Rgba8{});
    case ColorFormat::rgb8: return std::forward<Function>(function)(pixel::Rgb8{});
    case ColorFormat::rgb5a1: return std::forward<Function>(function)(pixel::Rgb5a1{});
    case ColorFormat::rgb565: return std::forward<Function>(function)(pixel::Rgb565{});
    default: return std::forward<Function>(function)(pixel::Rgba4{});
    }
}
template <class Function>
decltype(auto) FrameBuffer::with_depth_format(Function&& function) const {
    switch (depth_format_) {
    case DepthFormat::bits16: return std::forward<Function>(function)(Depth16{});
    case DepthFormat::bits24_stencil8: return std::forward<Function>(function)(Depth24<4>{});
    default: return std::forward<Function>(function)(Depth24<3>{});
    }
}

// --- Réglages ---

bool FrameBuffer::configure(const GpuRegisters& registers) noexcept {
    const auto size = registers[reg::buffer_size];
    layout_ = {size & 0x7ffU, (registers[reg::large_blocks] & 1U) != 0};
    height_ = (size >> 12U & 0x3ffU) + 1U;
    upside_down_ = (size >> 24U & 1U) != 0;
    // Les fils se partagent des bandes comptées depuis le bas de l'image, les blocs se
    // comptent en mémoire.
    shares_blocks_ = upside_down_ && height_ % static_cast<std::uint32_t>(block_side) != 0;
    color_format_ = static_cast<ColorFormat>(std::min(registers[reg::color_format] >> 16U & 7U, 4U));
    depth_format_ = static_cast<DepthFormat>(registers[reg::depth_format] & 3U);

    const auto masks = registers[reg::depth_color_mask];
    const auto operation = registers[reg::color_operation];
    color_mask_ = (registers[reg::color_write] & 15U) != 0 ? masks >> 8U & 15U : 0U;
    blends_ = (operation >> 8U & 1U) != 0;
    logic_ = static_cast<std::uint8_t>(registers[reg::logic_operation] & 15U);
    const auto functions = registers[reg::blend_function];
    const auto equation = [](std::uint32_t value) { return static_cast<Equation>(value > 4U ? 0U : value); };
    rgb_equation_ = equation(functions & 7U);
    alpha_equation_ = equation(functions >> 8U & 7U);
    for (std::uint32_t number = 0; number < 4; ++number) factors_[number] = static_cast<std::uint8_t>(functions >> (16U + 4U * number) & 15U);
    blend_color_.fill(color_of(registers[reg::blend_color]));
    // Source fois un plus image fois zéro : pas de mélange. La copie est l'opération 3.
    const bool replaces = blends_ ? rgb_equation_ == Equation::add && alpha_equation_ == Equation::add &&
                                        factors_ == std::array<std::uint8_t, 4>{1, 0, 1, 0}
                                  : logic_ == 3;
    plain_ = replaces && color_mask_ == 15U;

    const auto writable = registers[reg::depth_write] & 3U;
    depth_tests_ = (masks & 1U) != 0;
    depth_comparison_ = static_cast<Comparison>(masks >> 4U & 7U);
    depth_writes_ = (masks >> 12U & 1U) != 0 && (writable & 2U) != 0;
    const auto stencil = registers[reg::stencil_test];
    stencil_tests_ = (stencil & 1U) != 0 && depth_format_ == DepthFormat::bits24_stencil8;
    stencil_comparison_ = static_cast<Comparison>(stencil >> 4U & 7U);
    stencil_write_mask_ = static_cast<std::uint8_t>(stencil >> 8U);
    stencil_reference_ = static_cast<std::uint8_t>(stencil >> 16U);
    stencil_mask_ = static_cast<std::uint8_t>(stencil >> 24U);
    const auto operations = registers[reg::stencil_operation];
    for (std::uint32_t number = 0; number < 3; ++number)
        stencil_operations_[number] = static_cast<std::uint8_t>(operations >> (4U * number) & 7U);
    stencil_writes_ = stencil_tests_ && (writable & 1U) != 0 && stencil_write_mask_ != 0 &&
                      stencil_operations_ != std::array<std::uint8_t, 3>{};

    shadows_ = (operation & 3U) == 3;
    if (shadows_) configure_shadows(registers);

    // Les pavés incomplets du bord occupent toute leur place.
    const auto block = layout_.large_blocks ? 32U : 8U;
    const auto pixels = ((layout_.width + block - 1U) & ~(block - 1U)) * ((height_ + block - 1U) & ~(block - 1U));
    if (pixels == 0 || layout_.width % block != 0) return false;
    if (color_mask_ != 0) {
        const auto bytes = with_color_format([](auto format) { return decltype(format)::size; });
        color_address_ = (registers[reg::color_address] & 0x0fff'fff8U) << 3U;
        color_ = memory_.range(color_address_, pixels * bytes);
        if (color_.empty()) return false;
    }
    if (depth_tests_ || depth_writes_ || stencil_tests_) {
        const auto bytes = with_depth_format([](auto format) { return decltype(format)::size; });
        depth_address_ = (registers[reg::depth_address] & 0x0fff'fff8U) << 3U;
        depth_ = memory_.range(depth_address_, pixels * bytes);
        if (depth_.empty()) return false;
    }
    return true;
}

// La carte remplace l'image et tient lieu de profondeur ; les autres réglages de fin de
// tracé sont ignorés.
void FrameBuffer::configure_shadows(const GpuRegisters& registers) noexcept {
    shadow_.configure(registers);
    color_format_ = ColorFormat::rgba8;
    color_mask_ = 15U;
    depth_tests_ = depth_writes_ = stencil_tests_ = stencil_writes_ = false;
}

void FrameBuffer::list_uses(MemoryUses& uses) const {
    // Rangement : dimensions, sens, taille des blocs, format, et couleur ou profondeur.
    const auto shape = layout_.width | height_ << 11U | (upside_down_ ? 1U : 0U) << 22U | (layout_.large_blocks ? 1U : 0U) << 23U;
    if (color_mask_ != 0)
        uses.add({color_address_, color_address_ + std::uint64_t{color_.size()}, shape | 1U << 24U | static_cast<std::uint32_t>(color_format_) << 26U, true});
    if (depth_tests_ || depth_writes_ || stencil_tests_)
        uses.add({depth_address_, depth_address_ + std::uint64_t{depth_.size()}, shape | 2U << 24U | static_cast<std::uint32_t>(depth_format_) << 26U,
                  depth_writes_ || stencil_writes_});
}

// --- Tests ---

void FrameBuffer::test(const FragmentBatch& batch, Tests& tests) const noexcept {
    tests.stencil = tests.depth = batch.covered;
    if (!depth_tests_ && !depth_writes_ && !stencil_tests_) return;
    with_depth_format([&](auto format) {
        using Format = decltype(format);
        const auto* bytes = depth_.data() + std::size_t{batch.place} * Format::size;
        for (std::size_t index = 0; index < batch_size; ++index)
            tests.depths[index] = static_cast<std::int32_t>(static_cast<double>(batch.depth[index]) * Format::largest);
        // Lire le bloc entier va plus vite, mais un autre fil peut y écrire.
        const auto wanted = shares_blocks_ ? batch.covered : whole_batch;
        if (stencil_tests_) {
            each_fragment(wanted, [&](std::size_t index) { tests.stencils[index] = bytes[index * 4U + 3U]; });
            const auto reference = static_cast<std::uint8_t>(stencil_reference_ & stencil_mask_);
            tests.stencil &= compare_batch(stencil_comparison_, [&](std::size_t) { return reference; },
                                           [&](std::size_t index) { return static_cast<std::uint8_t>(tests.stencils[index] & stencil_mask_); });
        }
        if (depth_tests_) {
            PerFragment<std::int32_t> known;
            if (shares_blocks_) known.fill(0);
            each_fragment(wanted, [&](std::size_t index) { known[index] = static_cast<std::int32_t>(Format::read(bytes + index * Format::size)); });
            tests.depth &= compare_batch(depth_comparison_, [&](std::size_t index) { return tests.depths[index]; },
                                         [&](std::size_t index) { return known[index]; });
        }
    });
}

void FrameBuffer::write(const FragmentBatch& batch, const Tests& tests, FragmentMask alive, const ColorBatch& colors) const noexcept {
    if (stencil_writes_) write_stencil(batch, tests, alive);
    const auto passed = alive & tests.passed();
    if (passed == 0) return;
    if (shadows_) return shadow_.write(batch, passed, colors, color_);
    if (depth_writes_) write_depth(batch, tests, passed);
    if (color_mask_ != 0) write_color(batch, passed, colors);
}

void FrameBuffer::write_stencil(const FragmentBatch& batch, const Tests& tests, FragmentMask alive) const noexcept {
    each_fragment(alive, [&](std::size_t index) {
        const auto bit = FragmentMask{1} << index;
        const auto operation = stencil_operations_[(tests.stencil & bit) == 0 ? 0U : (tests.depth & bit) == 0 ? 1U : 2U];
        const auto old = tests.stencils[index];
        const auto value = stencil_result(operation, old, stencil_reference_);
        depth_[(batch.place + index) * 4U + 3U] =
            static_cast<std::uint8_t>((old & ~stencil_write_mask_) | (value & stencil_write_mask_));
    });
}

void FrameBuffer::write_depth(const FragmentBatch& batch, const Tests& tests, FragmentMask passed) const noexcept {
    with_depth_format([&](auto format) {
        using Format = decltype(format);
        auto* bytes = depth_.data() + std::size_t{batch.place} * Format::size;
        each_fragment(passed, [&](std::size_t index) { Format::write(bytes + index * Format::size, static_cast<std::uint32_t>(tests.depths[index])); });
    });
}

// --- Couleur ---

void FrameBuffer::write_color(const FragmentBatch& batch, FragmentMask passed, const ColorBatch& colors) const noexcept {
    with_color_format([&](auto format) {
        using Format = decltype(format);
        auto* bytes = color_.data() + std::size_t{batch.place} * Format::size;
        const auto store = [&](const ColorBatch& values) {
            each_fragment(passed, [&](std::size_t index) { Format::write(bytes + index * Format::size, values.get(index)); });
        };
        if (plain_) return store(colors);
        ColorBatch target, result;
        each_fragment(shares_blocks_ ? passed : whole_batch, [&](std::size_t index) { target.set(index, Format::read(bytes + index * Format::size)); });
        if (blends_) blend(colors, target, result);
        else combine_bits(colors, target, result);
        for (std::size_t channel = 0; channel < 4; ++channel)
            if ((color_mask_ >> channel & 1U) == 0) std::copy_n(target.channel(channel), batch_size, result.channel(channel));
        store(result);
    });
}

void FrameBuffer::blend(const ColorBatch& source, const ColorBatch& target, ColorBatch& output) const noexcept {
    // Facteur d'une composante : les numéros pairs à partir de 2 désignent une valeur,
    // les impairs son complément.
    const auto prepare = [&](std::uint8_t number, std::size_t channel, std::uint8_t* factor) {
        if (number < 2 || number == 15) return std::fill_n(factor, batch_size, static_cast<std::uint8_t>(number == 1 ? 255 : 0)), void();
        if (number == 14) {  // alpha saturé
            for (std::size_t index = 0; index < batch_size; ++index)
                factor[index] = channel == 3 ? std::uint8_t{255}
                                             : std::min(source.channel(3)[index], static_cast<std::uint8_t>(255 - target.channel(3)[index]));
            return;
        }
        const std::array<const std::uint8_t*, 6> values{source.channel(channel), target.channel(channel), source.channel(3),
                                                        target.channel(3), blend_color_.channel(channel), blend_color_.channel(3)};
        const auto* value = values[(number - 2U) / 2U];
        const std::uint8_t flip = (number & 1U) != 0 ? 255 : 0;
        for (std::size_t index = 0; index < batch_size; ++index) factor[index] = static_cast<std::uint8_t>(value[index] ^ flip);
    };
    for (std::size_t channel = 0; channel < 4; ++channel) {
        const auto* a = source.channel(channel);
        const auto* b = target.channel(channel);
        auto* result = output.channel(channel);
        const auto equation = channel < 3 ? rgb_equation_ : alpha_equation_;
        if (equation == Equation::minimum) {
            for (std::size_t index = 0; index < batch_size; ++index) result[index] = std::min(a[index], b[index]);
            continue;
        }
        if (equation == Equation::maximum) {
            for (std::size_t index = 0; index < batch_size; ++index) result[index] = std::max(a[index], b[index]);
            continue;
        }
        alignas(16) std::array<std::uint8_t, batch_size> source_factor, target_factor;
        prepare(factors_[channel < 3 ? 0 : 2], channel, source_factor.data());
        prepare(factors_[channel < 3 ? 1 : 3], channel, target_factor.data());
        // Tout tient sur seize bits : un produit vaut au plus 65 025.
        const auto mix = [&](auto&& join) {
            for (std::size_t index = 0; index < batch_size; ++index) {
                const auto product = [index](const std::uint8_t* values, const auto& factors) { return static_cast<std::uint16_t>(values[index] * factors[index]); };
                const auto rounded = static_cast<std::uint16_t>(join(product(a, source_factor), product(b, target_factor)) + 128U);
                result[index] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(rounded + (rounded >> 8U)) >> 8U);
            }
        };
        constexpr std::uint16_t largest = 255 * 255;
        if (equation == Equation::add)
            mix([](std::uint16_t x, std::uint16_t y) {
                const auto room = static_cast<std::uint16_t>(largest - x);
                return static_cast<std::uint16_t>(x + std::min(room, y));
            });
        else if (equation == Equation::subtract) mix([](std::uint16_t x, std::uint16_t y) { return static_cast<std::uint16_t>(x - std::min(x, y)); });
        else mix([](std::uint16_t x, std::uint16_t y) { return static_cast<std::uint16_t>(y - std::min(x, y)); });
    }
}

void FrameBuffer::combine_bits(const ColorBatch& source, const ColorBatch& target, ColorBatch& output) const noexcept {
    const auto apply = [&](auto&& function) {
        for (std::size_t index = 0; index < source.values.size(); ++index)
            output.values[index] = static_cast<std::uint8_t>(function(std::uint32_t{source.values[index]}, std::uint32_t{target.values[index]}));
    };
    switch (logic_) {
    case 0: return apply([](auto, auto) { return 0U; });
    case 1: return apply([](auto a, auto b) { return a & b; });
    case 2: return apply([](auto a, auto b) { return a & ~b; });
    case 3: return apply([](auto a, auto) { return a; });
    case 4: return apply([](auto, auto) { return 255U; });
    case 5: return apply([](auto a, auto) { return ~a; });
    case 6: return apply([](auto, auto b) { return b; });
    case 7: return apply([](auto, auto b) { return ~b; });
    case 8: return apply([](auto a, auto b) { return ~(a & b); });
    case 9: return apply([](auto a, auto b) { return a | b; });
    case 10: return apply([](auto a, auto b) { return ~(a | b); });
    case 11: return apply([](auto a, auto b) { return a ^ b; });
    case 12: return apply([](auto a, auto b) { return ~(a ^ b); });
    case 13: return apply([](auto a, auto b) { return ~a & b; });
    case 14: return apply([](auto a, auto b) { return a | ~b; });
    default: return apply([](auto a, auto b) { return ~a | b; });
    }
}

} // namespace ravenemu::n3ds
