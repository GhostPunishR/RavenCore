#include "machine/console.hpp"

#include "kernel/system_pages.hpp"
#include "services/accessory_service.hpp"
#include "services/account_service.hpp"
#include "services/applet_service.hpp"
#include "services/background_download_service.hpp"
#include "services/backlight_service.hpp"
#include "services/camera_service.hpp"
#include "services/connection_service.hpp"
#include "services/direct_sound_service.hpp"
#include "services/error_service.hpp"
#include "services/file_service.hpp"
#include "services/friends_service.hpp"
#include "services/graphics_service.hpp"
#include "services/http_service.hpp"
#include "services/infrared_service.hpp"
#include "services/input_service.hpp"
#include "services/local_wireless_service.hpp"
#include "services/microphone_service.hpp"
#include "services/module_service.hpp"
#include "services/network_daemon_service.hpp"
#include "services/news_service.hpp"
#include "services/nfc_service.hpp"
#include "services/power_service.hpp"
#include "services/secure_connection_service.hpp"
#include "services/security_service.hpp"
#include "services/service_manager.hpp"
#include "services/socket_service.hpp"
#include "services/sound_service.hpp"
#include "services/street_pass_service.hpp"
#include "services/title_service.hpp"
#include "services/video_conversion_service.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>

namespace ravenemu::n3ds {

namespace {

// Un programme amateur refuse de jouer du son sans le microprogramme du processeur
// sonore, que chacun extrait de sa console vers la carte SD. Le cœur n'en a pas
// besoin : un fichier vide de tout code en tient lieu, sauf si la carte a le vrai.
void place_sound_program(FileTree& card) {
    const FilePath folder{u"3ds"}, path{u"3ds", u"dspfirm.cdc"};
    if (card.find(path)) return;
    constexpr std::uint32_t size = 0x300;  // un en-tête, sans aucune partie (GBATEK, « DSP1 »)
    if (!card.find(folder) && card.create_folder(folder) != FileTree::Status::done) return;
    if (card.create_file(path, size) != FileTree::Status::done) return;
    const auto header = card.writable(*card.find(path), 0x100, 8);
    if (header) std::ranges::copy(std::array<std::uint8_t, 8>{'D', 'S', 'P', '1', size & 0xffU, size >> 8U, 0, 0}, header->begin());
}

} // namespace

Console::Console(const Program& program, const Settings& settings)
    : graphics_processor_(memory_, settings.drawing_helpers), storage_(settings.storage ? settings.storage : std::make_shared<Storage>()),
      romfs_(program.romfs), fingerprint_(program.fingerprint), top_(std::size_t{screen_width(Screen::top)} * screen_height),
      bottom_(std::size_t{screen_width(Screen::bottom)} * screen_height) {
    kernel_.logger = settings.log;
    if (!settings.recompile) kernel_.recompile(false);
    graphics_processor_.set_log(settings.log);
    kernel_.start(program);
    map_system_pages(kernel_.memory, settings.local_time);

    services_ = std::make_shared<ServiceManager>();
    applets_ = std::make_shared<AppletService>(kernel_, settings.language, program, settings.arrival);
    graphics_ = std::make_shared<GraphicsService>(kernel_, video_, graphics_processor_);
    input_ = std::make_shared<InputService>(kernel_);
    sound_service_ = std::make_shared<SoundService>(kernel_, sound_processor_);
    microphone_ = std::make_shared<MicrophoneService>(kernel_);
    camera_ = std::make_shared<CameraService>(kernel_);
    accessories_ = std::make_shared<AccessoryService>(kernel_, settings.circle_pad_pro);
    if (program.homebrew) place_sound_program(storage_->card());
    const auto add = [this](std::initializer_list<const char*> names, std::shared_ptr<Service> service) {
        for (const auto* name : names) services_->add(name, service);
        all_services_.push_back(std::move(service));
    };
    add({"APT:U", "APT:A", "APT:S"}, applets_);
    add({"gsp::Gpu"}, graphics_);
    add({"hid:USER"}, input_);
    add({"fs:USER"}, std::make_shared<FileService>(program, storage_));
    add({"dsp::DSP"}, sound_service_);
    add({"csnd:SND"}, std::make_shared<DirectSoundService>(kernel_, direct_mixer_));
    add({"mic:u"}, microphone_);
    add({"y2r:u"}, std::make_shared<VideoConversionService>(kernel_));
    add({"cfg:u", "cfg:s", "cfg:i"}, std::make_shared<ConfigService>(settings.language, settings.region));
    add({"ptm:u", "ptm:sysm"}, std::make_shared<PowerService>());
    add({"ir:u"}, std::make_shared<InfraredService>());
    add({"ir:USER"}, accessories_);
    add({"ndm:u"}, std::make_shared<NetworkDaemonService>());
    add({"ac:u", "ac:i"}, std::make_shared<ConnectionService>());
    add({"act:u"}, std::make_shared<AccountService>());
    add({"frd:u"}, std::make_shared<FriendsService>());
    add({"boss:U", "boss:P"}, std::make_shared<BackgroundDownloadService>());
    add({"news:u", "news:s"}, std::make_shared<NewsService>());
    add({"http:C"}, std::make_shared<HttpService>());
    add({"ssl:C"}, std::make_shared<SecureConnectionService>());
    add({"soc:U"}, std::make_shared<SocketService>());
    add({"nwm::UDS"}, std::make_shared<LocalWirelessService>());
    add({"nfc:u", "nfc:m"}, std::make_shared<NfcService>());
    add({"am:app", "am:net", "am:sys", "am:u"}, std::make_shared<TitleService>());
    add({"ps:ps"}, std::make_shared<SecurityService>());
    add({"gsp::Lcd"}, std::make_shared<BacklightService>());
    add({"cam:u"}, camera_);
    add({"ldr:ro"}, std::make_shared<ModuleService>(kernel_, program));
    add({"cecd:u"}, std::make_shared<StreetPassService>(kernel_, storage_));
    const auto errors = std::make_shared<ErrorService>();
    all_services_.insert(all_services_.end(), {services_, errors});
    kernel_.ports = [services = services_, errors](std::string_view name) -> std::shared_ptr<Service> {
        if (name == "srv:") return services;
        if (name == "err:f") return errors;
        return nullptr;
    };
}

Console::~Console() = default;

void Console::take_memory_of(Console& previous) noexcept {
    memory_.take_fcram_of(previous.memory_);
    kernel_.memory.follow_physical();
}

std::optional<ApplicationJump> Console::relaunch() const { return applets_->departure(); }

void Console::set_local_time(std::int64_t local_time) { set_time(kernel_.memory, local_time, kernel_.now()); }

void Console::run_frame(const Controls& controls) {
    sound_.clear();
    if (kernel_.finished()) return;
    const auto left = applets_->update(controls);
    input_->update(left);
    accessories_->update(left);
    while (next_sound_frame_ <= next_frame_) run_sound_frame();
    kernel_.run_until(next_frame_);
    const auto count = static_cast<std::ptrdiff_t>(next_frame_ / SoundProcessor::cycles_per_sample -
                                                   (next_frame_ - cycles_per_frame) / SoundProcessor::cycles_per_sample);
    sound_.assign(waiting_sound_.begin(), waiting_sound_.begin() + count);
    waiting_sound_.erase(waiting_sound_.begin(), waiting_sound_.begin() + count);
    next_frame_ += cycles_per_frame;
    graphics_->vertical_blank();
    camera_->picture_done();
}

void Console::run_sound_frame() {
    kernel_.run_until(next_sound_frame_);
    next_sound_frame_ += SoundProcessor::cycles_per_frame;
    auto frame = sound_processor_.render();
    direct_mixer_.mix_into(frame);
    waiting_sound_.insert(waiting_sound_.end(), frame.begin(), frame.end());
    sound_service_->frame_done();
    microphone_->record();
    accessories_->receive();
}

const std::vector<std::uint32_t>& Console::picture(Screen screen) {
    auto& output = screen == Screen::top ? top_ : bottom_;
    read_screen(memory_, video_, screen, output);
    Canvas canvas{output, screen_width(screen)};
    applets_->draw(screen, canvas);
    return output;
}

} // namespace ravenemu::n3ds
