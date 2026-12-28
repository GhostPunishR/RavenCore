#include "services/applet_service.hpp"

#include "font/system_font.hpp"
#include "services/request.hpp"

#include <utility>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t home_menu = 0x101;
constexpr std::uint32_t application = 0x300;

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
        waiting_ = Command::wake_up;
        request.kernel().signal(*parameter_ready_);
        return request.reply(result::success);
    case 0x04:  // Finalize
    case 0x0c:  // SendParameter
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
        const auto known = request.word(1) == home_menu || request.word(1) == application;
        request.reply(result::success, 2);
        return request.set(2, known);
    }
    case 0x0b:  // InquireNotification : jamais de bouton HOME ni de veille
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0x0d: return receive_parameter(request, true);
    case 0x0e: return receive_parameter(request, false);
    case 0x0f: {  // CancelParameter
        const auto canceled = std::exchange(waiting_, Command::none) != Command::none;
        request.reply(result::success, 2);
        return request.set(2, canceled);
    }
    case 0x44:  // GetSharedFont
        if (!font_) load_font(request.kernel().memory);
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

void AppletService::load_font(ProcessMemory& memory) {
    const auto& font = SystemFont::shared();
    const auto size = (font.size() + page_size - 1) / page_size * page_size;
    const auto physical = memory.allocate_system(size);
    font_ = std::make_shared<MemoryBlock>();
    font_->home = memory.linear_address(physical);
    for (std::uint32_t offset = 0; offset < size; offset += page_size) font_->pages.push_back(physical + offset);
    font.write(memory.physical().range(physical, size), font_->home);
}

// Message d'un autre programme : le lire sans l'ôter, ou l'ôter.
void AppletService::receive_parameter(Request& request, bool remove) {
    if (waiting_ == Command::none)
        return request.reply(result::make(result::Level::status, result::Summary::invalid_state, result::Module::applet,
                                          result::no_data_value));
    const auto command = remove ? std::exchange(waiting_, Command::none) : waiting_;
    request.reply(result::success, 4, 4);
    request.set(2, home_menu);
    request.set(3, static_cast<std::uint32_t>(command));
    request.set(4, 0);                  // sans données
    request.set_handles(5, {nullptr});  // ni objet
    request.set(7, 2);                  // tampon de réponse n° 0, vide
    request.set(8, request.reply_buffer(0).address);
}

} // namespace ravenemu::n3ds
