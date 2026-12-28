#include "services/applet_service.hpp"

#include "applets/error_message.hpp"
#include "applets/mii_selector.hpp"
#include "applets/shared_block.hpp"
#include "applets/software_keyboard.hpp"
#include "font/system_font.hpp"
#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t home_menu = 0x101;
constexpr std::uint32_t application = 0x300;
constexpr std::uint32_t software_keyboard = 0x401;
constexpr std::uint32_t mii_selector = 0x402;
constexpr std::uint32_t error_message = 0x406;

constexpr std::uint32_t largest_message = 0x1000;
// Copie des deux écrans, celui du haut en relief, à quatre octets par pixel.
constexpr std::uint32_t largest_capture = (256 * 400 * 2 + 256 * 320 + 0x7000) * 4;

constexpr Result invalid_state = result::make(result::Level::status, result::Summary::invalid_state, result::Module::applet, result::no_data_value);

} // namespace

void AppletService::handle(Request& request) {
    switch (request.command()) {
    case 0x01:  // GetLockHandle
        request.reply(result::success, 3, 2);
        request.set(2, 0);
        request.set(3, 0);
        return request.set_handles(4, {lock_});
    case 0x02:  // Initialize
        request.reply(result::success, 1, 3);
        return request.set_handles(2, {notification_, parameter_ready_});
    case 0x03:  // Enable : le menu HOME réveille l'application qu'il vient de lancer
        post({home_menu, Command::wake_up, {}, nullptr});
        return request.reply(result::success);
    case 0x04:  // Finalize
    case 0x22:  // PrepareToCloseApplication
    case 0x27:  // CloseApplication : le programme se termine ensuite lui-même
    case 0x3e:  // ReplySleepQuery
    case 0x3f:  // ReplySleepNotificationComplete
    case 0x40:  // SendCaptureBufferInfo
    case 0x43:  // NotifyToWait
    case 0x55:  // SetScreenCapPostPermission
        return request.reply(result::success);
    case 0x05:  // GetAppletManInfo
        request.reply(result::success, 5);
        request.set(2, 0);
        request.set(3, 0);
        request.set(4, home_menu);
        return request.set(5, application);
    case 0x09: {  // IsRegistered
        const auto wanted = request.word(1);
        const auto known = wanted == home_menu || wanted == application || (wanted != 0 && wanted == applet_id_);
        request.reply(result::success, 2);
        return request.set(2, known);
    }
    case 0x0b:  // InquireNotification : jamais de bouton HOME ni de veille
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0x0c: return send_parameter(request);
    case 0x0d: return receive_parameter(request, true);
    case 0x0e: return receive_parameter(request, false);
    case 0x0f: {  // CancelParameter
        const auto canceled = !messages_.empty();
        messages_.clear();
        request.reply(result::success, 2);
        return request.set(2, canceled);
    }
    case 0x18:  // PrepareToStartLibraryApplet
    case 0x19:  // PrepareToStartSystemApplet
        if (applet_) return request.reply(invalid_state);
        applet_id_ = request.word(1);
        return request.reply(result::success);
    case 0x1e:  // StartLibraryApplet
    case 0x1f:  // StartSystemApplet
        return start_applet(request);
    case 0x44:  // GetSharedFont
        if (!font_) load_font();
        request.reply(result::success, 2, 2);
        request.set(2, font_->home);
        return request.set_handles(3, {font_});
    case 0x4b:  // AppletUtility
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0x4f:  // SetApplicationCpuTimeLimit
        processor_share_ = request.word(2);
        return request.reply(result::success);
    case 0x50:  // GetApplicationCpuTimeLimit
        request.reply(result::success, 2);
        return request.set(2, processor_share_);
    case 0x101:  // GetTargetPlatform
    case 0x102:  // CheckNew3DS : c'est la première console
        request.reply(result::success, 2);
        return request.set(2, 0);
    default: return request.unsupported("APT");
    }
}

void AppletService::load_font() {
    auto& memory = kernel_.memory;
    const auto& font = SystemFont::shared();
    const auto size = (font.size() + page_size - 1) / page_size * page_size;
    const auto physical = memory.allocate_system(size);
    font_ = std::make_shared<MemoryBlock>();
    font_->home = memory.linear_address(physical);
    for (std::uint32_t offset = 0; offset < size; offset += page_size) font_->pages.push_back(physical + offset);
    font.write(memory.physical().range(physical, size), font_->home);
}

void AppletService::post(Message message) {
    messages_.push_back(std::move(message));
    kernel_.signal(*parameter_ready_);
}

// Message d'un autre programme : le lire sans l'ôter, ou l'ôter.
void AppletService::receive_parameter(Request& request, bool remove) {
    if (messages_.empty()) return request.reply(invalid_state);
    const auto& message = messages_.front();
    const auto output = request.reply_buffer(0);
    const auto room = std::min(output.size, request.word(2));
    const auto size = request.write({output.address, room}, message.bytes);
    request.reply(result::success, 4, 4);
    request.set(2, message.sender);
    request.set(3, static_cast<std::uint32_t>(message.command));
    request.set(4, size);
    request.set_handles(5, {message.object});
    request.set(7, size << 14U | 2U);  // tampon de réponse n° 0
    request.set(8, output.address);
    if (!remove) return;
    messages_.pop_front();
    if (!messages_.empty()) kernel_.signal(*parameter_ready_);
}

// Message de l'application à un petit programme : la demande d'une mémoire où copier son
// image, ou la réponse à une question.
void AppletService::send_parameter(Request& request) {
    const auto target = request.word(2), command = request.word(3), size = request.word(4);
    if (target == 0 || target != applet_id_) return request.reply(result::success);
    if (size > largest_message) return request.reply(invalid_state);
    const auto bytes = request.read(request.word(8), size);
    if (command == static_cast<std::uint32_t>(Command::message)) {
        if (applet_) applet_->answer(bytes);
    } else if (command == static_cast<std::uint32_t>(Command::request) || command == static_cast<std::uint32_t>(Command::system_request)) {
        const auto wanted = Record{bytes}.get<std::uint32_t>(0);
        if (wanted == 0 || wanted > largest_capture) return request.reply(invalid_state);
        post({applet_id_, Command::response, {}, capture_block(wanted)});
    }
    request.reply(result::success);
}

std::shared_ptr<MemoryBlock> AppletService::capture_block(std::uint32_t size) {
    if (capture_ == 0) capture_ = kernel_.memory.allocate_system((largest_capture + page_size - 1) / page_size * page_size);
    auto block = std::make_shared<MemoryBlock>();
    for (std::uint32_t offset = 0; offset < size; offset += page_size) block->pages.push_back(capture_ + offset);
    return block;
}

void AppletService::start_applet(Request& request) {
    const auto wanted = request.word(1), size = request.word(2);
    if (applet_ || wanted == 0 || wanted != applet_id_ || size > largest_message) return request.reply(invalid_state);
    auto configuration = request.read(request.word(6), size);
    switch (wanted) {
    case software_keyboard:
        applet_ = std::make_unique<SoftwareKeyboard>(std::move(configuration),
                                                     SharedBlock{kernel_.memory.physical(), request.object<MemoryBlock>(4)}, language_);
        break;
    case mii_selector: applet_ = std::make_unique<MiiSelector>(configuration, language_); break;
    case error_message: applet_ = std::make_unique<ErrorMessage>(std::move(configuration), language_); break;
    default: {
        // Absent : il rend la main aussitôt, sans rien changer à sa configuration.
        std::array<char, 64> text{};
        std::snprintf(text.data(), text.size(), "APT : programme du système 0x%03x absent", static_cast<unsigned>(wanted));
        kernel_.log(text.data());
        applet_id_ = 0;
        post({wanted, Command::wake_up_after_exit, std::move(configuration), nullptr});
    }
    }
    input_ = {};
    request.reply(result::success);
}

void AppletService::finish_applet() {
    post({applet_id_, Command::wake_up_after_exit, applet_->result(), nullptr});
    applet_.reset();
    applet_id_ = 0;
}

Controls AppletService::update(const Controls& controls) {
    if (applet_) {
        kept_ = controls;
        applet_->update(input_.read(controls));
        if (auto question = applet_->take_question()) post({applet_id_, Command::message, std::move(*question), nullptr});
        if (applet_->finished()) finish_applet();
        return {};
    }
    kept_.buttons &= controls.buttons;
    kept_.touched = kept_.touched && controls.touched;
    auto left = controls;
    left.buttons &= ~kept_.buttons;
    left.touched = left.touched && !kept_.touched;
    return left;
}

void AppletService::draw(Screen screen, Canvas& canvas) const {
    if (applet_) applet_->draw(screen, canvas);
}

} // namespace ravenemu::n3ds
