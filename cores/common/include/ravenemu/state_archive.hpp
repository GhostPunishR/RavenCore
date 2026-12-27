#pragma once

#include "ravenemu/binary_io.hpp"
#include "ravenemu/core.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <type_traits>
#include <vector>

// Archives des états instantanés des cœurs NDS et N64. Chaque composant décrit
// son état par une seule fonction, `template <class Archive> void
// serialize(Archive&)`, qui sert à l'écriture comme à la lecture : l'ordre
// des champs ne peut pas différer entre les deux.
// - entiers, booléens et énumérations : taille fixe, gros-boutiste
//   (BinaryWriter) ;
// - tableaux : leurs éléments ; tampons d'octets en un bloc ;
// - vecteurs de taille fixe : la taille est écrite, et doit être la même à
//   la lecture (mémoires, VRAM, image) ;
// - `dynamic(vecteur, maximum)` : vecteur et file de taille variable, bornée
//   à la lecture ;
// - `require(condition)` : une valeur lue qui servira d'indice est vérifiée ;
//   un état faux lève SaveStateError, sans rien lire hors des limites ;
// - `index(valeur)` : une position ou une taille de file (std::size_t), sur
//   la largeur de size_t de la plateforme qui écrit : 8 octets en 64 bits,
//   4 en 32 bits. Le format NDS a donc deux dispositions ; le lecteur prend
//   la largeur qu'on lui donne (nds::Machine::load_state essaie les deux). Un
//   nouveau format s'en passe : il garde ses positions en 32 bits.
// Une lecture qui échoue laisse la machine à moitié restaurée : l'hôte charge
// toujours dans une machine neuve, construite avec la même ROM.
namespace ravenemu::state {

template <class T>
struct is_array : std::false_type {};
template <class T, std::size_t N>
struct is_array<std::array<T, N>> : std::true_type {};
template <class T>
struct is_vector : std::false_type {};
template <class T>
struct is_vector<std::vector<T>> : std::true_type {};

template <class Self>
class ArchiveBase {
public:
    // archive(a, b, c) : chaque champ dans l'ordre.
    template <class... Fields>
    void operator()(Fields&... fields) {
        (static_cast<Self&>(*this).field(fields), ...);
    }
};

// Largeur d'un `index` dans un état écrit par cette plateforme.
inline constexpr unsigned native_index_bytes = sizeof(std::size_t);

class Writer : public ArchiveBase<Writer> {
public:
    static constexpr bool loading = false;
    // `index_bytes` : 4 ou 8, la largeur des `index` ; par défaut celle de la
    // plateforme, la seule que la machine écrit hors des tests.
    explicit Writer(ravenemu::detail::BinaryWriter& out, unsigned index_bytes = native_index_bytes) noexcept
        : out_(out), index_bytes_(index_bytes) {}

    template <class T>
    void field(T& value) {
        if constexpr (std::is_same_v<T, bool>) {
            out_.boolean(value);
        } else if constexpr (std::is_enum_v<T>) {
            integer(static_cast<std::underlying_type_t<T>>(value));
        } else if constexpr (std::is_integral_v<T>) {
            integer(value);
        } else if constexpr (is_array<T>::value) {
            if constexpr (std::is_same_v<typename T::value_type, std::uint8_t>) out_.raw(std::span<const std::uint8_t>{value});
            else for (auto& element : value) field(element);
        } else if constexpr (is_vector<T>::value) {
            out_.u32(static_cast<std::uint32_t>(value.size()));
            if constexpr (std::is_same_v<typename T::value_type, std::uint8_t>) out_.raw(std::span<const std::uint8_t>{value});
            else for (auto& element : value) field(element);
        } else {
            value.serialize(*this);
        }
    }
    template <class Container>
    void dynamic(Container& values, std::size_t /*maximum*/) {
        out_.u32(static_cast<std::uint32_t>(values.size()));
        for (auto& element : values) field(element);
    }
    void require(bool /*condition*/) const noexcept {}
    void index(std::size_t& value) {
        if (index_bytes_ == 8) out_.u64(static_cast<std::uint64_t>(value));
        else out_.u32(static_cast<std::uint32_t>(value));
    }

private:
    template <class T>
    void integer(T value) {
        if constexpr (sizeof(T) == 1) out_.u8(static_cast<std::uint8_t>(value));
        else if constexpr (sizeof(T) == 2) out_.u16(static_cast<std::uint16_t>(value));
        else if constexpr (sizeof(T) == 4) out_.u32(static_cast<std::uint32_t>(value));
        else out_.u64(static_cast<std::uint64_t>(value));
    }

    ravenemu::detail::BinaryWriter& out_;
    unsigned index_bytes_;
};

class Reader : public ArchiveBase<Reader> {
public:
    static constexpr bool loading = true;
    // `index_bytes` : 4 ou 8, la largeur des `index` dans l'état lu.
    explicit Reader(ravenemu::detail::BinaryReader& in, unsigned index_bytes = native_index_bytes) noexcept
        : in_(in), index_bytes_(index_bytes) {}

    template <class T>
    void field(T& value) {
        if constexpr (std::is_same_v<T, bool>) {
            value = in_.boolean();
        } else if constexpr (std::is_enum_v<T>) {
            value = static_cast<T>(integer<std::underlying_type_t<T>>());
        } else if constexpr (std::is_integral_v<T>) {
            value = integer<T>();
        } else if constexpr (is_array<T>::value) {
            if constexpr (std::is_same_v<typename T::value_type, std::uint8_t>) in_.raw(std::span<std::uint8_t>{value});
            else for (auto& element : value) field(element);
        } else if constexpr (is_vector<T>::value) {
            require(in_.u32() == value.size());
            if constexpr (std::is_same_v<typename T::value_type, std::uint8_t>) in_.raw(std::span<std::uint8_t>{value});
            else for (auto& element : value) field(element);
        } else {
            value.serialize(*this);
        }
    }
    template <class Container>
    void dynamic(Container& values, std::size_t maximum) {
        const auto size = in_.u32();
        require(size <= maximum);
        values.assign(size, typename Container::value_type{});
        for (auto& element : values) field(element);
    }
    void require(bool condition) const {
        if (!condition) throw SaveStateError("État instantané corrompu");
    }
    void index(std::size_t& value) {
        const std::uint64_t read = index_bytes_ == 8 ? in_.u64() : in_.u32();
        require(read <= std::numeric_limits<std::size_t>::max());
        value = static_cast<std::size_t>(read);
    }

private:
    template <class T>
    T integer() {
        if constexpr (sizeof(T) == 1) return static_cast<T>(in_.u8());
        else if constexpr (sizeof(T) == 2) return static_cast<T>(in_.u16());
        else if constexpr (sizeof(T) == 4) return static_cast<T>(in_.u32());
        else return static_cast<T>(in_.u64());
    }

    ravenemu::detail::BinaryReader& in_;
    unsigned index_bytes_;
};

} // namespace ravenemu::state
