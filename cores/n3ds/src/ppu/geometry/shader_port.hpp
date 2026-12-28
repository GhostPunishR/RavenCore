#pragma once

#include "ppu/geometry/shader_unit.hpp"

#include <array>
#include <cstdint>

// Registres qui remplissent un processeur de programmes : code, descripteurs et
// constantes y passent un mot après l'autre (GBATEK, « Shader registers »).
namespace ravenemu::n3ds {

// Quatre flottants de 24 bits rangés dans trois mots, le premier écrit étant celui
// de poids fort.
[[nodiscard]] Vector4 unpack_float24(const std::array<std::uint32_t, 4>& words) noexcept;

class ShaderPort {
public:
    // Registres lus par le reste de la chaîne, depuis le début de ceux du programme.
    static constexpr std::uint32_t inputs = 0x09;
    static constexpr std::uint32_t entry = 0x0a;
    static constexpr std::uint32_t input_order = 0x0b;  // deux registres
    static constexpr std::uint32_t output_mask = 0x0d;

    void write(std::uint32_t offset, std::uint32_t value) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(unit, code_index_, descriptor_index_, constant_index_, constant_float32_, words_, word_count_);
        archive.require(word_count_ < (constant_float32_ ? 4U : 3U));
    }

    ShaderUnit unit;

private:
    void write_constant(std::uint32_t value) noexcept;

    std::uint32_t code_index_{};
    std::uint32_t descriptor_index_{};
    std::uint32_t constant_index_{};
    bool constant_float32_{};
    std::array<std::uint32_t, 4> words_{};
    std::uint32_t word_count_{};
};

} // namespace ravenemu::n3ds
