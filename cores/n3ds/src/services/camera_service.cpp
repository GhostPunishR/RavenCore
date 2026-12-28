#include "services/camera_service.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <bit>
#include <vector>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t queue_size = 0x500 * 8;  // file de chaque entrée, en octets
constexpr std::uint32_t largest_side = 640;
constexpr std::uint32_t largest_image = largest_side * 480 * 2;
constexpr auto invalid_value = result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::cam,
                                            result::out_of_range_value);

// Images de l'écran que dure une image de la caméra, pour chaque cadence. Les
// cadences variables gardent leur plus grande valeur : la scène ne change pas.
constexpr std::array<std::uint8_t, 13> periods{4, 4, 4, 6, 7, 12, 3, 3, 2, 2, 4, 3, 2};

// Lignes entières qui tiennent dans la file et divisent l'image. Nul si les
// dimensions sont impossibles.
std::uint32_t most_lines(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0 || width > largest_side || height > largest_side) return 0;
    auto lines = std::min(queue_size / (width * 2), height);
    while (height % lines != 0) --lines;
    return lines;
}

} // namespace

template <class Action>
void CameraService::for_cameras(const Request& request, Action action) {
    for (unsigned index = 0; index < cameras_.size(); ++index)
        if ((request.word(1) >> index & 1U) != 0) action(cameras_[index]);
}

template <class Action>
void CameraService::for_ports(const Request& request, Action action) {
    for (unsigned index = 0; index < ports_.size(); ++index)
        if ((request.word(1) >> index & 1U) != 0) action(ports_[index]);
}

const CameraService::Camera* CameraService::camera_on(unsigned port) const noexcept {
    const auto candidates = activated_ & (port == 0 ? 3U : 4U);
    return candidates == 0 ? nullptr : &cameras_[static_cast<unsigned>(std::countr_zero(candidates))];
}

void CameraService::picture_done() {
    for (unsigned index = 0; index < ports_.size(); ++index) {
        auto& port = ports_[index];
        const auto* camera = camera_on(index);
        if (!port.capturing || camera == nullptr || ++port.waited < periods[camera->frame_rate]) continue;
        port.waited = 0;
        kernel_.signal(*port.picture_begins);
        if (!port.receiving) continue;
        port.receiving = false;
        port.finished = true;
        kernel_.signal(*port.received);
    }
}

// Demande l'image suivante. L'image est noire quel que soit le moment : on
// l'écrit d'avance, et l'événement attend la fin de la vraie.
void CameraService::receive(Request& request) {
    const auto number = request.word(2), size = request.word(3);
    if (number != 1 && number != 2) return request.reply(invalid_value);
    if (size == 0 || size > largest_image) return request.reply(invalid_value);
    const auto* camera = camera_on(number - 1);
    std::vector<std::uint8_t> picture(size);
    if (camera == nullptr || camera->formats[camera->settings] == Format::yuv422)
        for (std::size_t index = 1; index < picture.size(); index += 2) picture[index] = 0x80;  // sans couleur
    request.write({request.word(1), size}, picture);
    auto& port = ports_[number - 1];
    port.receiving = true;
    port.finished = false;
    port.received->signaled = false;  // l'image précédente, si personne ne l'a attendue
    request.reply(result::success, 1, 2);
    request.set_handles(2, {port.received});
}

// Répond `count` valeurs de la première entrée désignée.
void CameraService::answer_port(Request& request, unsigned count, std::array<std::uint32_t, 4> (*values)(const Port&)) {
    const auto selected = request.word(1) & 3U;
    if (selected == 0) return request.reply(invalid_value);
    const auto answers = values(ports_[selected == 2 ? 1 : 0]);
    request.reply(result::success, 1 + count);
    for (unsigned index = 0; index < count; ++index) request.set(2 + index, answers[index]);
}

void CameraService::handle_port(Request& request) {
    using Values = std::array<std::uint32_t, 4>;
    const auto answer_event = [&](std::shared_ptr<Event> Port::* event) {
        const auto selected = request.word(1) & 3U;
        if (selected == 0) return request.reply(invalid_value);
        request.reply(result::success, 1, 2);
        request.set_handles(2, {ports_[selected == 2 ? 1 : 0].*event});
    };
    const auto answer_flag = [&](bool Port::* flag) {
        const auto selected = request.word(1) & 3U;
        if (selected == 0) return request.reply(invalid_value);
        request.reply(result::success, 2);
        request.set(2, ports_[selected == 2 ? 1 : 0].*flag ? 1 : 0);
    };
    switch (request.command()) {
    case 0x01:  // StartCapture
        for_ports(request, [](Port& port) {
            port.capturing = true;
            port.waited = 0;
        });
        return request.reply(result::success);
    case 0x02:  // StopCapture
        for_ports(request, [](Port& port) { port.capturing = false; });
        return request.reply(result::success);
    case 0x03: return answer_flag(&Port::capturing);        // IsBusy
    case 0x04: return request.reply(result::success);       // ClearBuffer
    case 0x05: return answer_event(&Port::picture_begins);  // GetVsyncInterruptEvent
    case 0x06: return answer_event(&Port::overrun);         // GetBufferErrorInterruptEvent
    case 0x07: return receive(request);                     // SetReceiving
    case 0x08: return answer_flag(&Port::finished);         // IsFinishedReceiving
    case 0x09:  // SetTransferLines
        for_ports(request, [&](Port& port) { port.transfer_size = request.word(2) * request.word(3) * 2; });
        return request.reply(result::success);
    case 0x0b:  // SetTransferBytes
        for_ports(request, [&](Port& port) { port.transfer_size = request.word(2); });
        return request.reply(result::success);
    case 0x0c: return answer_port(request, 1, [](const Port& port) { return Values{port.transfer_size}; });  // GetTransferBytes
    case 0x0a:    // GetMaxLines
    case 0x0d: {  // GetMaxBytes
        const auto width = request.word(1), lines = most_lines(width, request.word(2));
        if (lines == 0) return request.reply(invalid_value);
        request.reply(result::success, 2);
        return request.set(2, request.command() == 0x0a ? lines : lines * width * 2);
    }
    case 0x0e:  // SetTrimming
        for_ports(request, [&](Port& port) { port.trims = (request.word(2) & 0xffU) != 0; });
        return request.reply(result::success);
    case 0x0f: return answer_flag(&Port::trims);  // IsTrimming
    case 0x10:  // SetTrimmingParams
        for_ports(request, [&](Port& port) {
            port.trimming = {request.word(2), request.word(3), request.word(4), request.word(5)};
        });
        return request.reply(result::success);
    case 0x11: return answer_port(request, 4, [](const Port& port) { return port.trimming; });  // GetTrimmingParams
    case 0x12: {  // SetTrimmingParamsCenter
        const auto width = request.word(2), height = request.word(3);
        const auto left = (request.word(4) - width) / 2, top = (request.word(5) - height) / 2;
        for_ports(request, [&](Port& port) { port.trimming = {left, top, left + width, top + height}; });
        return request.reply(result::success);
    }
    case 0x2a:  // GetLatestVsyncTiming
        request.clear(request.reply_buffer(0));
        return request.reply(result::success, 1, 2);
    default: return request.unsupported("cam");
    }
}

void CameraService::handle_camera(Request& request) {
    const auto answer_camera = [&](bool Camera::* setting) {
        const auto selected = request.word(1) & 7U;
        if (selected == 0) return request.reply(invalid_value);
        request.reply(result::success, 2);
        request.set(2, cameras_[static_cast<unsigned>(std::countr_zero(selected))].*setting ? 1 : 0);
    };
    switch (request.command()) {
    case 0x13:  // Activate
        activated_ = request.word(1) & 7U;
        return request.reply(result::success);
    case 0x14:  // SwitchContext
        for_cameras(request, [&](Camera& camera) { camera.settings = request.word(2) == 2 ? 1 : 0; });
        return request.reply(result::success);
    case 0x19:  // SetAutoExposure
        for_cameras(request, [&](Camera& camera) { camera.automatic_exposure = (request.word(2) & 0xffU) != 0; });
        return request.reply(result::success);
    case 0x1a: return answer_camera(&Camera::automatic_exposure);  // IsAutoExposure
    case 0x1b:                                                     // SetAutoWhiteBalance
        for_cameras(request, [&](Camera& camera) { camera.automatic_white_balance = (request.word(2) & 0xffU) != 0; });
        return request.reply(result::success);
    case 0x1c: return answer_camera(&Camera::automatic_white_balance);  // IsAutoWhiteBalance
    case 0x20:                                                          // SetFrameRate
        if (request.word(2) >= periods.size()) return request.reply(invalid_value);
        for_cameras(request, [&](Camera& camera) { camera.frame_rate = static_cast<std::uint8_t>(request.word(2)); });
        return request.reply(result::success);
    case 0x25:  // SetOutputFormat
        if (request.word(2) > 1) return request.reply(invalid_value);
        for_cameras(request, [&](Camera& camera) {
            for (unsigned index = 0; index < camera.formats.size(); ++index)
                if ((request.word(3) >> index & 1U) != 0) camera.formats[index] = static_cast<Format>(request.word(2));
        });
        return request.reply(result::success);
    case 0x2b:  // GetStereoCameraCalibrationData : caméras parfaitement alignées
        request.reply_zeros(16);
        request.set(3, std::bit_cast<std::uint32_t>(1.0F));  // même échelle
        return request.set(13, 480U << 16U | 640U);
    case 0x32: return request.reply_zeros(6);  // GetImageQualityCalibrationData
    case 0x36: return request.reply_zeros(1);  // GetSuitableY2rStandardCoefficient
    case 0x3a:                                 // DriverFinalize
        activated_ = 0;
        for (auto& port : ports_) port.capturing = port.receiving = false;
        return request.reply(result::success);
    case 0x3b:  // GetActivatedCamera
        request.reply(result::success, 2);
        return request.set(2, activated_);
    case 0x3c:  // GetSleepCamera
        request.reply(result::success, 2);
        return request.set(2, kept_in_sleep_);
    case 0x3d:  // SetSleepCamera
        kept_in_sleep_ = request.word(1) & 7U;
        return request.reply(result::success);
    case 0x15:  // SetExposure
    case 0x16:  // SetWhiteBalance
    case 0x17:  // SetWhiteBalanceWithoutBaseUp
    case 0x18:  // SetSharpness
    case 0x1d:  // FlipImage
    case 0x1e:  // SetDetailSize
    case 0x1f:  // SetSize
    case 0x21:  // SetPhotoMode
    case 0x22:  // SetEffect
    case 0x23:  // SetContrast
    case 0x24:  // SetLensCorrection
    case 0x26:  // SetAutoExposureWindow
    case 0x27:  // SetAutoWhiteBalanceWindow
    case 0x28:  // SetNoiseFilter
    case 0x29:  // SynchronizeVsyncTiming
    case 0x33:  // SetPackageParameterWithoutContext
    case 0x34:  // SetPackageParameterWithContext
    case 0x35:  // SetPackageParameterWithContextDetail
    case 0x38:  // PlayShutterSound
    case 0x39:  // DriverInitialize
    case 0x3e:  // SetBrightnessSynchronization
        return request.reply(result::success);
    default: return request.unsupported("cam");
    }
}

void CameraService::handle(Request& request) {
    const auto command = request.command();
    return command <= 0x12 || command == 0x2a ? handle_port(request) : handle_camera(request);
}

} // namespace ravenemu::n3ds
