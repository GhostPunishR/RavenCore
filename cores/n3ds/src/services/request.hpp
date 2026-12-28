#pragma once

#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

// Message d'un programme à un service, et sa réponse : des mots de 32 bits dans la
// mémoire locale du fil. Le premier porte le numéro de commande et le nombre de
// paramètres ; les mots se comptent ici comme dans la documentation publique.
namespace ravenemu::n3ds {

class Request {
public:
    static constexpr std::uint32_t message_offset = 0x80;  // dans la mémoire locale du fil

    // Message posé par ce fil.
    Request(Kernel& kernel, const Thread& sender) : kernel_(kernel), message_(sender.local_storage + message_offset) {}

    [[nodiscard]] std::uint32_t header() const { return word(0); }
    [[nodiscard]] std::uint32_t command() const { return header() >> 16U; }
    [[nodiscard]] std::uint32_t word(unsigned index) const { return space().read<std::uint32_t>(message_ + index * 4U); }
    [[nodiscard]] std::uint64_t wide(unsigned index) const { return std::uint64_t{word(index + 1)} << 32U | word(index); }
    // Texte de huit caractères au plus, complété par des zéros.
    [[nodiscard]] std::string name(unsigned index) const;
    template <class T>
    [[nodiscard]] std::shared_ptr<T> object(unsigned index) const {
        return std::dynamic_pointer_cast<T>(kernel_.handles.find(word(index)));
    }

    // Réponse : en-tête et code de retour. `normal` compte ce code et les mots
    // simples ; `translated`, les mots des poignées et des tampons.
    void reply(Result result, unsigned normal = 1, unsigned translated = 0) {
        set(0, command() << 16U | normal << 6U | translated);
        set(1, result);
    }
    void set(unsigned index, std::uint32_t value) { space().write(message_ + index * 4U, value); }
    void set_wide(unsigned index, std::uint64_t value) {
        set(index, static_cast<std::uint32_t>(value));
        set(index + 1, static_cast<std::uint32_t>(value >> 32U));
    }
    // Succès, suivi de `count` mots nuls.
    void reply_zeros(unsigned count) {
        reply(result::success, count + 1U);
        for (unsigned index = 0; index < count; ++index) set(index + 2U, 0);
    }
    // Poignées données au programme, précédées à `index` de leur descripteur.
    void set_handles(unsigned index, std::initializer_list<std::shared_ptr<Object>> objects);

    // Tampon où le programme attend une réponse (« static buffer » n° `index`).
    struct Buffer {
        std::uint32_t address{};
        std::uint32_t size{};
    };
    [[nodiscard]] Buffer reply_buffer(unsigned index) const;
    // Tampons du message, dont le descripteur est à `index` et l'adresse ensuite :
    // copié avec le message (« static »), ou prêté au service (« mapped »).
    [[nodiscard]] Buffer copied_buffer(unsigned index) const { return {word(index + 1), word(index) >> 14U}; }
    [[nodiscard]] Buffer lent_buffer(unsigned index) const { return {word(index + 1), word(index) >> 4U}; }
    void clear(Buffer buffer);
    // Écrit au plus la taille du tampon ; rend les octets écrits.
    std::uint32_t write(Buffer buffer, std::span<const std::uint8_t> bytes);
    [[nodiscard]] std::vector<std::uint8_t> read(std::uint32_t address, std::uint32_t size) const;

    // Événement du message, que le programme attend pour savoir sa demande finie.
    [[nodiscard]] std::shared_ptr<Event> completion_event() const;
    // La demande est acceptée et finit aussitôt.
    void finish_at_once();

    // Commande inconnue : le système rend une erreur ; on la note au journal.
    void unsupported(std::string_view service);

    [[nodiscard]] Kernel& kernel() noexcept { return kernel_; }
    [[nodiscard]] AddressSpace& space() const noexcept { return kernel_.memory.space(); }

private:
    static constexpr std::uint32_t reply_buffers_offset = 0x100;  // après le message

    Kernel& kernel_;
    std::uint32_t message_;
};

} // namespace ravenemu::n3ds
