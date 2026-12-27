#pragma once

#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/render_state.hpp"
#include "ppu/raster/texture_unit.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

// Le combineur : (A - B) * C + D pour chaque composante, une ou deux fois,
// sur neuf bits signés. Ses entrées sont la texture, la couleur interpolée,
// des couleurs fixes et des constantes.
namespace ravenemu::n64 {

class ColorCombiner {
public:
    // Prépare les entrées fixes et choisit les autres, après tout changement
    // d'état.
    void configure(const RenderState& state) noexcept;
    // Vrai si, avec ces réglages, chaque point dépend du précédent.
    [[nodiscard]] static bool chains_points(const RenderState& state) noexcept;

    [[nodiscard]] TextureNeeds texture_needs() const noexcept { return needs_; }
    [[nodiscard]] bool uses_shade() const noexcept { return uses_shade_; }
    [[nodiscard]] bool uses_noise() const noexcept { return uses_noise_; }

    // Remplit `combined`, borné entre 0 et 255.
    void run(FragmentBatch& batch) noexcept;

    // Le reste se recalcule d'après les réglages.
    template <class Archive>
    void serialize(Archive& archive) { archive(last_); }

private:
    // Le cycle d'une équation : le seul, ou l'un des deux. Les textures arrivent
    // l'une après l'autre et avancent pendant le calcul.
    enum class Phase : std::uint8_t { only, first, second };
    // D'où vient une entrée. Les couleurs fixes et les constantes ont leur
    // tableau dans `constants_`, déjà rempli.
    enum class Source : std::uint8_t {
        combined,
        texel0,
        texel1,
        next_texel0, // la première texture du point suivant
        shade,
        level_fraction,
        noise,
        constant,
    };
    struct Input {
        Source source = Source::constant;
        std::uint8_t lane = 0; // composante, ou numéro de la constante
    };
    struct Equation {
        Input a, b, c, d;
    };
    using Cycle = std::array<Equation, 4>;

    enum Constant : std::uint8_t {
        zero,
        one,
        primitive,                    // quatre composantes
        environment = primitive + 4,  // quatre composantes
        key_center = environment + 4, // trois composantes
        key_scale = key_center + 3,   // trois composantes
        convert_k4 = key_scale + 3,
        convert_k5,
        primitive_level,
        constant_count
    };

    [[nodiscard]] static Input color_input(unsigned selector, unsigned channel, Phase phase) noexcept;
    [[nodiscard]] static Input factor_input(unsigned selector, unsigned channel, Phase phase) noexcept;
    [[nodiscard]] static Input alpha_factor_input(unsigned selector, Phase phase) noexcept;
    [[nodiscard]] static Cycle build_cycle(const CombineCycle& selectors, Phase phase) noexcept;

    [[nodiscard]] static Cycle first_cycle(const RenderState& state) noexcept;
    void fill_constants(const RenderState& state) noexcept;
    void find_needs() noexcept;
    [[nodiscard]] const std::int16_t* lane(Input input, const FragmentBatch& batch, const ColorLanes& previous) const noexcept;
    void run_cycle(const Cycle& cycle, const FragmentBatch& batch, const ColorLanes& previous, ColorLanes& out) const noexcept;
    void run_chained(const FragmentBatch& batch, ColorLanes& result) noexcept;
    void apply_key(const ColorLanes& raw, std::size_t count, ColorLanes& out) const noexcept;

    alignas(64) std::array<Lane<std::int16_t>, constant_count> constants_{};
    Lane<std::int16_t> noise_{};
    std::array<Cycle, 2> cycles_{};
    std::array<std::int16_t, 3> key_width_{};
    std::array<std::int16_t, 4> last_{}; // le résultat du dernier point, si `chained_`
    TextureNeeds needs_;
    bool two_cycles_ = false;
    bool chained_ = false; // le premier cycle lit le registre « combiné »
    bool chroma_key_ = false;
    bool uses_shade_ = false;
    bool uses_noise_ = false;
};

} // namespace ravenemu::n64
