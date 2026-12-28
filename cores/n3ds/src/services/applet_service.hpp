#pragma once

#include "applets/applet_input.hpp"
#include "applets/canvas.hpp"
#include "applets/error_message.hpp"
#include "applets/mii_selector.hpp"
#include "applets/software_keyboard.hpp"
#include "applets/system_applet.hpp"
#include "input/controls.hpp"
#include "kernel/kernel.hpp"
#include "kernel/process_memory.hpp"
#include "kernel/synchronization.hpp"
#include "ppu/display.hpp"
#include "services/config_service.hpp"
#include "services/jump_commands.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <utility>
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
    AppletService(Kernel& kernel, Language language, const Program& program, std::optional<ApplicationJump> arrival)
        : kernel_(kernel), language_(language), jumps_(program, std::move(arrival)) {}

    void handle(Request& request) override;

    // Le programme se relance, avec ce message ; absent tant qu'il ne l'a pas demandé.
    [[nodiscard]] std::optional<ApplicationJump> departure() const { return jumps_.departure(); }

    // Fait vivre une image le petit programme lancé, s'il y en a un. Rend les commandes
    // qui restent à l'application : aucune tant qu'il est là, puis celles que le joueur
    // presse après l'avoir quitté.
    Controls update(const Controls& controls);
    // Le dessine par-dessus l'image de l'application.
    void draw(Screen screen, Canvas& canvas) const;

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(lock_);
        archive.object(notification_);
        archive.object(parameter_ready_);
        archive.dynamic(messages_, largest_queue);
        archive(applet_id_);
        serialize_applet(archive);
        archive(input_, kept_, capture_);
        archive.optional_object(font_);
        archive(processor_share_, jumps_);
    }

private:
    static constexpr std::uint32_t largest_message = 0x1000;
    static constexpr std::size_t largest_queue = 0x100;  // le système en a sans doute bien moins

    enum class Command : std::uint32_t { wake_up = 1, request = 2, response = 3, message = 5, wake_up_after_exit = 10, wake_up_after_pause = 11, wake_up_after_cancel = 12, system_request = 16 };
    struct Message {
        template <class Archive>
        void serialize(Archive& archive) {
            archive(sender, command);
            archive.dynamic(bytes, largest_message);
            archive.optional_object(object);
        }
        std::uint32_t sender{};
        Command command{};
        std::vector<std::uint8_t> bytes;
        std::shared_ptr<Object> object;
    };

    [[nodiscard]] bool handle_applets(Request& request);
    void post(Message message);
    void receive_parameter(Request& request, bool remove);
    void send_parameter(Request& request);
    void start_applet(Request& request);
    void finish_applet(Command reason);
    void describe_applet(Request& request) const;
    // Le programme n° `applet_id_`, ou nullptr s'il n'existe pas ici.
    [[nodiscard]] std::unique_ptr<SystemApplet> make_applet() const;
    template <class Archive>
    void serialize_applet(Archive& archive) {
        auto running = applet_ != nullptr;
        archive(running);
        if (!running) return;
        archive.dynamic(configuration_, largest_message);
        archive.optional_object(lent_memory_);
        if constexpr (Archive::loading) applet_ = make_applet();
        if (auto* keyboard = dynamic_cast<SoftwareKeyboard*>(applet_.get())) return archive(*keyboard);
        if (auto* selector = dynamic_cast<MiiSelector*>(applet_.get())) return archive(*selector);
        auto* message = dynamic_cast<ErrorMessage*>(applet_.get());
        archive.require(message != nullptr);
        archive(*message);
    }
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
    std::vector<std::uint8_t> configuration_;   // que l'application lui a donnée en le lançant,
    std::shared_ptr<MemoryBlock> lent_memory_;  // et mémoire qu'elle lui a prêtée, s'il y en a une
    AppletInputReader input_;
    Controls kept_;             // tenu en quittant le petit programme : l'application l'ignore
    std::uint32_t capture_{};   // mémoire où l'application copie son image ; 0 avant la première

    std::shared_ptr<MemoryBlock> font_;  // préparée à la première demande
    std::uint32_t processor_share_{};
    JumpCommands jumps_;
};

} // namespace ravenemu::n3ds
