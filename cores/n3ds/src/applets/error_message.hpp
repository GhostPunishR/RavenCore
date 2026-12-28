#pragma once

#include "applets/message_box.hpp"
#include "applets/record.hpp"
#include "applets/system_applet.hpp"
#include "services/config_service.hpp"

#include <optional>

// Message d'erreur (« error ») : un texte du jeu, ou le numéro d'une erreur de réseau.
// Structure d'échange : errorConf de libctru (applets/error.h). Le contrat d'utilisation
// des services en ligne, qu'il montre aussi, n'existe pas ici : il est aussitôt accepté.
namespace ravenemu::n3ds {

class ErrorMessage final : public SystemApplet {
public:
    ErrorMessage(Bytes configuration, Language language);

    void update(const AppletInput& input) override;
    void draw(Screen screen, Canvas& canvas) const override;
    [[nodiscard]] bool finished() const noexcept override { return !box_; }
    [[nodiscard]] Bytes result() override;

private:
    Record state_;
    std::optional<MessageBox> box_;  // tant que le joueur ne l'a pas fermé
};

} // namespace ravenemu::n3ds
