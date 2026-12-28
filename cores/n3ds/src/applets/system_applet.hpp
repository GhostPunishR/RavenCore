#pragma once

#include "applets/applet_input.hpp"
#include "applets/canvas.hpp"
#include "ppu/display.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Un petit programme du système, qu'un jeu lance par-dessus lui pour demander quelque
// chose au joueur. Le jeu lui donne sa configuration, attend, et la récupère avec la
// réponse. Ceux de RavenCore sont dessinés par le cœur : rien ne vient de Nintendo.
namespace ravenemu::n3ds {

class SystemApplet {
public:
    using Bytes = std::vector<std::uint8_t>;

    SystemApplet() = default;
    virtual ~SystemApplet() = default;
    SystemApplet(const SystemApplet&) = delete;
    SystemApplet& operator=(const SystemApplet&) = delete;

    // Une image de plus.
    virtual void update(const AppletInput& input) = 0;
    // Dessine par-dessus l'image du jeu.
    virtual void draw(Screen screen, Canvas& canvas) const = 0;
    [[nodiscard]] virtual bool finished() const noexcept = 0;
    // Configuration complétée de la réponse, une fois fini.
    [[nodiscard]] virtual Bytes result() = 0;

    // Question posée au jeu avant de finir, une seule fois, et la réponse du jeu.
    [[nodiscard]] virtual std::optional<Bytes> take_question() { return std::nullopt; }
    virtual void answer(std::span<const std::uint8_t>) {}
};

} // namespace ravenemu::n3ds
