#pragma once

#include "applets/applet_input.hpp"
#include "applets/canvas.hpp"
#include "applets/system_applet.hpp"
#include "input/controls.hpp"
#include "kernel/kernel.hpp"
#include "kernel/process_memory.hpp"
#include "kernel/synchronization.hpp"
#include "ppu/display.hpp"
#include "services/config_service.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

// « APT:U », la vie de l'application parmi celles du système : réveil, menu HOME, mise
// en veille, et petits programmes qu'elle lance par-dessus elle (`applets/`). Hors de
// ceux-ci, l'application est toujours au premier plan.
//
// Les programmes se parlent par des messages : un ordre, des octets et parfois un objet.
// Pour lancer un petit programme, l'application le prépare, lui demande où copier son
// image, le démarre avec sa configuration, puis attend le message de sa fin.
namespace ravenemu::n3ds {

class AppletService final : public Service {
public:
    AppletService(Kernel& kernel, Language language) noexcept : kernel_(kernel), language_(language) {}

    void handle(Request& request) override;

    // Fait vivre une image le petit programme lancé, s'il y en a un. Rend les commandes
    // qui restent à l'application : aucune tant qu'il est là, puis celles que le joueur
    // presse après l'avoir quitté.
    Controls update(const Controls& controls);
    // Le dessine par-dessus l'image de l'application.
    void draw(Screen screen, Canvas& canvas) const;

private:
    enum class Command : std::uint32_t { wake_up = 1, request = 2, response = 3, message = 5, wake_up_after_exit = 10, system_request = 16 };
    struct Message {
        std::uint32_t sender{};
        Command command{};
        std::vector<std::uint8_t> bytes;
        std::shared_ptr<Object> object;
    };

    void post(Message message);
    void receive_parameter(Request& request, bool remove);
    void send_parameter(Request& request);
    void start_applet(Request& request);
    void finish_applet();
    [[nodiscard]] std::shared_ptr<MemoryBlock> capture_block(std::uint32_t size);
    void load_font();

    Kernel& kernel_;
    Language language_;
    std::shared_ptr<Mutex> lock_ = std::make_shared<Mutex>();
    std::shared_ptr<Event> notification_ = std::make_shared<Event>(Reset::one_shot);
    std::shared_ptr<Event> parameter_ready_ = std::make_shared<Event>(Reset::one_shot);
    std::deque<Message> messages_;

    std::uint32_t applet_id_{};  // préparé ou lancé ; 0 sinon
    std::unique_ptr<SystemApplet> applet_;
    AppletInputReader input_;
    Controls kept_;             // tenu en quittant le petit programme : l'application l'ignore
    std::uint32_t capture_{};   // mémoire où l'application copie son image ; 0 avant la première

    std::shared_ptr<MemoryBlock> font_;  // préparée à la première demande
    std::uint32_t processor_share_{};
};

} // namespace ravenemu::n3ds
