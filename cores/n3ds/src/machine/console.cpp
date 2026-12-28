#include "machine/console.hpp"

#include "kernel/system_pages.hpp"
#include "services/applet_service.hpp"
#include "services/error_service.hpp"
#include "services/file_service.hpp"
#include "services/graphics_service.hpp"
#include "services/input_service.hpp"
#include "services/network_daemon_service.hpp"
#include "services/power_service.hpp"
#include "services/service_manager.hpp"

namespace ravenemu::n3ds {

Console::Console(const Program& program, const Settings& settings)
    : top_(std::size_t{screen_width(Screen::top)} * screen_height),
      bottom_(std::size_t{screen_width(Screen::bottom)} * screen_height) {
    kernel_.logger = settings.log;
    graphics_processor_.set_log(settings.log);
    kernel_.start(program);
    map_system_pages(kernel_.memory, settings.local_time);

    services_ = std::make_shared<ServiceManager>();
    graphics_ = std::make_shared<GraphicsService>(kernel_, video_, graphics_processor_);
    input_ = std::make_shared<InputService>(kernel_);
    const auto applets = std::make_shared<AppletService>();
    for (const auto* name : {"APT:U", "APT:A", "APT:S"}) services_->add(name, applets);
    services_->add("gsp::Gpu", graphics_);
    services_->add("hid:USER", input_);
    services_->add("fs:USER", std::make_shared<FileService>(program, settings.storage ? settings.storage : std::make_shared<Storage>()));
    services_->add("cfg:u", std::make_shared<ConfigService>(settings.language, settings.region));
    services_->add("ptm:u", std::make_shared<PowerService>());
    services_->add("ndm:u", std::make_shared<NetworkDaemonService>());
    kernel_.ports = [services = services_, errors = std::make_shared<ErrorService>()](
                        std::string_view name) -> std::shared_ptr<Service> {
        if (name == "srv:") return services;
        if (name == "err:f") return errors;
        return nullptr;
    };
}

Console::~Console() = default;

void Console::run_frame(const Controls& controls) {
    if (kernel_.finished()) return;
    input_->update(controls);
    kernel_.run_until(next_frame_);
    next_frame_ += cycles_per_frame;
    graphics_->vertical_blank();
}

const std::vector<std::uint32_t>& Console::picture(Screen screen) {
    auto& output = screen == Screen::top ? top_ : bottom_;
    read_screen(memory_, video_, screen, output);
    return output;
}

} // namespace ravenemu::n3ds
