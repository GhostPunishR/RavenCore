#pragma once

#include "services/config_service.hpp"

#include <string_view>

// Mots des petits programmes du système, dans la langue de la console.
namespace ravenemu::n3ds {

struct AppletWords {
    std::u16string_view confirm, cancel, forgotten, next, error_code, choose_mii;
};

[[nodiscard]] constexpr AppletWords applet_words(Language language) noexcept {
    switch (language) {
    case Language::french: return {u"OK", u"Annuler", u"Oublié", u"Suite", u"Code d’erreur : ", u"Choisissez un Mii."};
    case Language::german: return {u"OK", u"Abbrechen", u"Vergessen", u"Weiter", u"Fehlercode: ", u"Wähle ein Mii."};
    case Language::italian: return {u"OK", u"Annulla", u"Dimenticato", u"Avanti", u"Codice errore: ", u"Scegli un Mii."};
    case Language::spanish: return {u"OK", u"Cancelar", u"Olvidado", u"Siguiente", u"Código de error: ", u"Elige un Mii."};
    case Language::dutch: return {u"OK", u"Annuleren", u"Vergeten", u"Volgende", u"Foutcode: ", u"Kies een Mii."};
    case Language::portuguese: return {u"OK", u"Cancelar", u"Esqueci-me", u"Seguinte", u"Código de erro: ", u"Escolhe um Mii."};
    default: return {u"OK", u"Cancel", u"I forgot", u"Next", u"Error code: ", u"Choose a Mii."};
    }
}

} // namespace ravenemu::n3ds
