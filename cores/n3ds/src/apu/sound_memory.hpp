#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

// La mémoire que le programme et le processeur sonore partagent, telle que libctru
// la décrit (ndsp-internal.h). Chaque zone existe en double : pendant que le
// programme remplit l'une, le processeur sonore lit l'autre.
namespace ravenemu::n3ds {

// Les zones, dans l'ordre où le processeur sonore donne leurs adresses.
enum class SoundZone : std::uint8_t {
    counter,         // numéro de la trame que le programme a remplie ; 0 : aucune
    voices,          // réglages des vingt-quatre voix
    voice_status,    // leur état
    coefficients,    // du son compressé, seize par voix
    master,          // réglages communs
    processor_status,
    output,          // le son rendu, gauche et droite alternées
};

// Une structure de cette mémoire. Le processeur sonore compte en mots de 16 bits :
// certaines valeurs de 32 bits ont leurs deux moitiés échangées.
class SoundWords {
public:
    explicit SoundWords(std::span<std::uint8_t> bytes) noexcept : bytes_(bytes) {}

    [[nodiscard]] std::uint8_t byte(std::size_t offset) const { return bytes_[offset]; }
    [[nodiscard]] std::uint16_t half(std::size_t offset) const { return read<std::uint16_t>(offset); }
    [[nodiscard]] std::int16_t signed_half(std::size_t offset) const { return read<std::int16_t>(offset); }
    [[nodiscard]] std::uint32_t word(std::size_t offset) const { return read<std::uint32_t>(offset); }
    [[nodiscard]] std::uint32_t swapped(std::size_t offset) const { return std::rotl(word(offset), 16); }
    [[nodiscard]] float real(std::size_t offset) const { return std::bit_cast<float>(word(offset)); }

    void set_half(std::size_t offset, std::uint16_t value) { write(offset, value); }
    void set_word(std::size_t offset, std::uint32_t value) { write(offset, value); }
    void set_swapped(std::size_t offset, std::uint32_t value) { write(offset, std::rotl(value, 16)); }

    [[nodiscard]] SoundWords part(std::size_t offset, std::size_t size) const { return SoundWords{bytes_.subspan(offset, size)}; }

private:
    template <class T>
    [[nodiscard]] T read(std::size_t offset) const {
        T value;
        std::memcpy(&value, bytes_.subspan(offset, sizeof value).data(), sizeof value);
        return value;
    }
    template <class T>
    void write(std::size_t offset, T value) { std::memcpy(bytes_.subspan(offset, sizeof value).data(), &value, sizeof value); }

    std::span<std::uint8_t> bytes_;
};

// Réglages d'une voix.
namespace voice_field {
inline constexpr std::size_t size = 0xc0;
inline constexpr std::size_t changes = 0x00;
inline constexpr std::size_t volumes = 0x04;       // douze : son direct, puis deux envois d'effets, sur quatre haut-parleurs
inline constexpr std::size_t rate = 0x34;
inline constexpr std::size_t interpolation = 0x38;
inline constexpr std::size_t filters = 0x3a;
inline constexpr std::size_t simple_filter = 0x3c;
inline constexpr std::size_t second_order_filter = 0x40;
inline constexpr std::size_t new_buffers = 0x4a;   // un bit par tampon ajouté
inline constexpr std::size_t buffers = 0x4c;       // quatre
inline constexpr std::size_t playing = 0xa0;
inline constexpr std::size_t generation = 0xa2;    // rendu tel quel, pour écarter les états périmés
inline constexpr std::size_t first_buffer = 0xac;
inline constexpr std::size_t format = 0xb4;
inline constexpr std::size_t first_history = 0xb6;
inline constexpr std::size_t first_options = 0xbc;
inline constexpr std::size_t first_id = 0xbe;
} // namespace voice_field

// Un des tampons ajoutés à la suite du premier.
namespace buffer_field {
inline constexpr std::size_t size = 0x14;
inline constexpr std::size_t address = 0x00;
inline constexpr std::size_t count = 0x04;
inline constexpr std::size_t history = 0x08;
inline constexpr std::size_t has_history = 0x0e;
inline constexpr std::size_t looping = 0x0f;
inline constexpr std::size_t id = 0x10;
} // namespace buffer_field

// Ce que le programme a changé dans une voix.
namespace voice_change {
inline constexpr std::uint32_t coefficients = 1U << 2U;
inline constexpr std::uint32_t playing = 1U << 16U;
inline constexpr std::uint32_t interpolation = 1U << 17U;
inline constexpr std::uint32_t rate = 1U << 18U;
inline constexpr std::uint32_t queue = 1U << 19U;
inline constexpr std::uint32_t format = 1U << 21U;
inline constexpr std::uint32_t filters = 1U << 22U;
inline constexpr std::uint32_t simple_filter = 1U << 23U;
inline constexpr std::uint32_t second_order_filter = 1U << 24U;
inline constexpr std::uint32_t direct_volumes = 1U << 25U;
inline constexpr std::uint32_t generation = 1U << 28U;
inline constexpr std::uint32_t reset = 1U << 29U;
inline constexpr std::uint32_t first_buffer = 1U << 30U;
} // namespace voice_change

// État d'une voix, pour le programme.
namespace voice_status {
inline constexpr std::size_t size = 0x0c;
inline constexpr std::size_t flags = 0x00;
inline constexpr std::uint16_t playing = 1U;
inline constexpr std::uint16_t moved = 1U << 8U;  // a changé de tampon depuis la dernière lecture
inline constexpr std::size_t generation = 0x02;
inline constexpr std::size_t position = 0x04;
inline constexpr std::size_t current_id = 0x08;
inline constexpr std::size_t last_id = 0x0a;
} // namespace voice_status

// Réglages communs.
namespace master_field {
inline constexpr std::size_t size = 0xc4;
inline constexpr std::size_t changes = 0x00;
inline constexpr std::size_t volume = 0x04;
inline constexpr std::size_t output_mode = 0x16;
inline constexpr std::uint32_t volume_changed = 1U << 16U;
inline constexpr std::uint32_t output_mode_changed = 1U << 26U;
} // namespace master_field

} // namespace ravenemu::n3ds
