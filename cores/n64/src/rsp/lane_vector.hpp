#pragma once

#include "rsp/vector_register.hpp"

#include <bit>
#include <cstring>
#include <utility>

// Huit voies de 16 bits calculées ensemble. Avec GCC et Clang, un vecteur de
// l'hôte (SSE2, NEON) ; ailleurs, une boucle qui donne les mêmes résultats.
// Une condition est un masque : 0 ou 0xFFFF par voie.
namespace ravenemu::n64 {

class LaneVector {
public:
#if defined(__GNUC__)
    using Native = std::uint16_t __attribute__((vector_size(16)));
    using Signed = std::int16_t __attribute__((vector_size(16)));
    using Wide = std::uint32_t __attribute__((vector_size(32)));
    using SignedWide = std::int32_t __attribute__((vector_size(32)));
#else
    using Native = Lanes;
#endif

    LaneVector() noexcept : value_{} {}
    explicit LaneVector(const Lanes& lanes) noexcept { std::memcpy(&value_, lanes.data(), sizeof value_); }
    // La même valeur dans toutes les voies.
    explicit LaneVector(std::uint16_t lane) noexcept {
#if defined(__GNUC__)
        value_ = lane - Native{};
#else
        value_.fill(lane);
#endif
    }
    // Seize octets de la mémoire de la console, gros-boutiste.
    [[nodiscard]] static LaneVector read(const std::uint8_t* bytes) noexcept {
        Lanes lanes;
        std::memcpy(lanes.data(), bytes, sizeof lanes);
        return LaneVector(lanes).in_memory_order();
    }
    void write(std::uint8_t* bytes) const noexcept {
        const Lanes lanes = in_memory_order().lanes();
        std::memcpy(bytes, lanes.data(), sizeof lanes);
    }
    [[nodiscard]] Lanes lanes() const noexcept {
        Lanes result;
        std::memcpy(result.data(), &value_, sizeof value_);
        return result;
    }

    template <class Archive>
    void serialize(Archive& archive) {
        Lanes copy = lanes();
        archive(copy);
        if constexpr (Archive::loading) *this = LaneVector(copy);
    }

#if defined(__GNUC__)
    friend LaneVector operator+(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{a.value_ + b.value_}); }
    friend LaneVector operator-(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{a.value_ - b.value_}); }
    friend LaneVector operator&(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{a.value_ & b.value_}); }
    friend LaneVector operator|(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{a.value_ | b.value_}); }
    friend LaneVector operator^(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{a.value_ ^ b.value_}); }
    friend LaneVector operator~(LaneVector a) noexcept { return LaneVector(Raw{~a.value_}); }
    friend LaneVector equal(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{reinterpret_cast<Native>(a.value_ == b.value_)}); }
    friend LaneVector less_signed(LaneVector a, LaneVector b) noexcept {
        return LaneVector(Raw{reinterpret_cast<Native>(reinterpret_cast<Signed>(a.value_) < reinterpret_cast<Signed>(b.value_))});
    }
    friend LaneVector less_unsigned(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{reinterpret_cast<Native>(a.value_ < b.value_)}); }
    // Le signe de chaque voie, répété sur ses 16 bits.
    friend LaneVector sign_of(LaneVector a) noexcept { return LaneVector(Raw{reinterpret_cast<Native>(reinterpret_cast<Signed>(a.value_) >> 15)}); }
    friend LaneVector doubled(LaneVector a) noexcept { return LaneVector(Raw{a.value_ + a.value_}); }
    friend LaneVector top_bit(LaneVector a) noexcept { return LaneVector(Raw{a.value_ >> 15}); }
    // Moitiés basse et haute des huit produits de 32 bits.
    friend LaneVector multiply_low(LaneVector a, LaneVector b) noexcept { return LaneVector(Raw{a.value_ * b.value_}); }
    friend LaneVector multiply_high_unsigned(LaneVector a, LaneVector b) noexcept { return multiply_high<Wide>(a.value_, b.value_); }
    friend LaneVector multiply_high_signed(LaneVector a, LaneVector b) noexcept {
        return multiply_high<SignedWide>(reinterpret_cast<Signed>(a.value_), reinterpret_cast<Signed>(b.value_));
    }
#else
    friend LaneVector operator+(LaneVector a, LaneVector b) noexcept { return each([&](unsigned i) { return a.value_[i] + b.value_[i]; }); }
    friend LaneVector operator-(LaneVector a, LaneVector b) noexcept { return each([&](unsigned i) { return a.value_[i] - b.value_[i]; }); }
    friend LaneVector operator&(LaneVector a, LaneVector b) noexcept { return each([&](unsigned i) { return a.value_[i] & b.value_[i]; }); }
    friend LaneVector operator|(LaneVector a, LaneVector b) noexcept { return each([&](unsigned i) { return a.value_[i] | b.value_[i]; }); }
    friend LaneVector operator^(LaneVector a, LaneVector b) noexcept { return each([&](unsigned i) { return a.value_[i] ^ b.value_[i]; }); }
    friend LaneVector operator~(LaneVector a) noexcept { return each([&](unsigned i) { return ~a.value_[i]; }); }
    friend LaneVector equal(LaneVector a, LaneVector b) noexcept { return each([&](unsigned i) { return a.value_[i] == b.value_[i] ? 0xFFFF : 0; }); }
    friend LaneVector less_signed(LaneVector a, LaneVector b) noexcept {
        return each([&](unsigned i) { return as_signed(a.value_[i]) < as_signed(b.value_[i]) ? 0xFFFF : 0; });
    }
    friend LaneVector less_unsigned(LaneVector a, LaneVector b) noexcept {
        return each([&](unsigned i) { return a.value_[i] < b.value_[i] ? 0xFFFF : 0; });
    }
    friend LaneVector sign_of(LaneVector a) noexcept { return each([&](unsigned i) { return as_signed(a.value_[i]) >> 15; }); }
    friend LaneVector doubled(LaneVector a) noexcept { return each([&](unsigned i) { return a.value_[i] * 2; }); }
    friend LaneVector top_bit(LaneVector a) noexcept { return each([&](unsigned i) { return a.value_[i] >> 15; }); }
    friend LaneVector multiply_low(LaneVector a, LaneVector b) noexcept {
        return each([&](unsigned i) { return static_cast<std::uint32_t>(a.value_[i]) * b.value_[i]; });
    }
    friend LaneVector multiply_high_unsigned(LaneVector a, LaneVector b) noexcept {
        return each([&](unsigned i) { return (static_cast<std::uint32_t>(a.value_[i]) * b.value_[i]) >> 16U; });
    }
    friend LaneVector multiply_high_signed(LaneVector a, LaneVector b) noexcept {
        return each([&](unsigned i) { return (as_signed(a.value_[i]) * as_signed(b.value_[i])) >> 16; });
    }
#endif

    // Les voies que désigne un champ « élément » connu à la compilation.
    template <unsigned element>
    [[nodiscard]] LaneVector repeat() const noexcept {
        return repeat<element>(std::make_integer_sequence<int, lane_count>{});
    }

private:
    [[nodiscard]] LaneVector in_memory_order() const noexcept {
        if constexpr (std::endian::native == std::endian::big) return *this;
#if defined(__GNUC__)
        return LaneVector(Raw{(value_ << 8) | (value_ >> 8)});
#else
        return each([&](unsigned i) { return (value_[i] << 8) | (value_[i] >> 8); });
#endif
    }

#if defined(__GNUC__)
    struct Raw {
        Native value;
    };
    explicit LaneVector(Raw raw) noexcept : value_(raw.value) {}

    // Passe par des voies de 32 bits : le compilateur y reconnaît la
    // multiplication « moitié haute » de l'hôte.
    template <class Wides, class Narrow>
    static LaneVector multiply_high(Narrow a, Narrow b) noexcept {
        return LaneVector(Raw{__builtin_convertvector((__builtin_convertvector(a, Wides) * __builtin_convertvector(b, Wides)) >> 16, Native)});
    }
#else
    template <class Value>
    static LaneVector each(Value value) noexcept {
        LaneVector result;
        for (unsigned i = 0; i < lane_count; ++i) result.value_[i] = static_cast<std::uint16_t>(value(i));
        return result;
    }
#endif

    template <unsigned element, int... lane>
    [[nodiscard]] LaneVector repeat(std::integer_sequence<int, lane...>) const noexcept {
#if defined(__clang__) || __GNUC__ >= 12
        return LaneVector(Raw{__builtin_shufflevector(value_, value_, static_cast<int>(selected_lane(element, lane))...)});
#else
        const Lanes source = lanes();
        return LaneVector(Lanes{source[selected_lane(element, lane)]...});
#endif
    }

    Native value_;
};

// `yes` là où le masque est levé, `no` ailleurs.
[[nodiscard]] inline LaneVector choose(LaneVector mask, LaneVector yes, LaneVector no) noexcept { return (yes & mask) | (no & ~mask); }

} // namespace ravenemu::n64
