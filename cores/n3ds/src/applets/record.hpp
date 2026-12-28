#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// Champs d'une structure échangée avec un programme, lus et écrits par leur place. Une
// place hors de la structure se lit à zéro et ne s'écrit pas.
namespace ravenemu::n3ds {

class Record {
public:
    explicit Record(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}

    template <class T>
    [[nodiscard]] T get(std::size_t place) const noexcept {
        static_assert(std::is_integral_v<T>);
        T value{};
        if (place + sizeof(T) <= bytes_.size()) std::memcpy(&value, bytes_.data() + place, sizeof(T));
        return value;
    }
    template <class T>
    void set(std::size_t place, T value) noexcept {
        static_assert(std::is_integral_v<T>);
        if (place + sizeof(T) <= bytes_.size()) std::memcpy(bytes_.data() + place, &value, sizeof(T));
    }
    // Texte de `room` caractères au plus, arrêté au premier zéro.
    [[nodiscard]] std::u16string text(std::size_t place, std::size_t room) const {
        std::u16string text;
        for (std::size_t index = 0; index < room; ++index) {
            const auto code = get<char16_t>(place + index * 2);
            if (code == 0) break;
            text += code;
        }
        return text;
    }
    // Le même, coupé à la place et complété par des zéros.
    void set_text(std::size_t place, std::size_t room, std::u16string_view text) noexcept {
        for (std::size_t index = 0; index < room; ++index) set<char16_t>(place + index * 2, index < text.size() ? text[index] : u'\0');
    }
    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }

    // Relu par-dessus une configuration de même taille.
    template <class Archive>
    void serialize(Archive& archive) {
        const auto size = bytes_.size();
        archive.dynamic(bytes_, size);
        archive.require(bytes_.size() == size);
    }

private:
    std::vector<std::uint8_t> bytes_;
};

} // namespace ravenemu::n3ds
