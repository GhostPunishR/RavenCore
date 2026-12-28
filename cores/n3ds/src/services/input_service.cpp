#include "services/input_service.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

// Disposition de la mémoire partagée d'après libctru (hid.c). Chaque partie
// commence par l'instant du dernier relevé n° 0, l'instant d'avant et le numéro
// du relevé le plus récent.
constexpr std::uint32_t pad_section = 0;
constexpr std::uint32_t pad_entries = 10;   // boutons tenus, pressés, relâchés, stick
constexpr std::uint32_t touch_section = 42;
constexpr std::uint32_t touch_entries = 50;  // position, puis 1 si l'écran est touché
constexpr std::uint32_t entry_count = 8;

// Le stick compte aussi comme quatre boutons passé un seuil.
std::uint32_t stick_buttons(const Controls& controls) noexcept {
    constexpr int threshold = 40;
    std::uint32_t result = 0;
    if (controls.stick_x > threshold) result |= 1U << 28U;
    if (controls.stick_x < -threshold) result |= 1U << 29U;
    if (controls.stick_y > threshold) result |= 1U << 30U;
    if (controls.stick_y < -threshold) result |= 1U << 31U;
    return result;
}

std::uint32_t pair(std::uint16_t low, std::uint16_t high) noexcept { return std::uint32_t{high} << 16U | low; }

} // namespace

InputService::InputService(Kernel& kernel) : kernel_(kernel) {
    shared_->pages = {kernel.memory.allocate_system(page_size)};
    for (auto& event : events_) event = std::make_shared<Event>(Reset::one_shot);
}

void InputService::put(std::uint32_t word, std::uint32_t value) {
    std::memcpy(kernel_.memory.physical().range(shared_->pages[0] + word * 4U, 4).data(), &value, 4);
}

void InputService::begin_entry(std::uint32_t section, std::uint32_t index) {
    if (index == 0) {
        const auto page = kernel_.memory.physical().range(shared_->pages[0] + section * 4U, 16);
        std::copy_n(page.begin(), 8, page.begin() + 8);
        const auto now = kernel_.now();
        std::memcpy(page.data(), &now, 8);
    }
    put(section + 4, index);
}

void InputService::update(const Controls& controls) {
    const auto held = controls.buttons | stick_buttons(controls);
    const auto pad = pad_entries + next_ * 4U;
    put(pad, held);
    put(pad + 1, held & ~held_);
    put(pad + 2, held_ & ~held);
    put(pad + 3, pair(static_cast<std::uint16_t>(controls.stick_x), static_cast<std::uint16_t>(controls.stick_y)));
    begin_entry(pad_section, next_);
    const auto touch = touch_entries + next_ * 2U;
    put(touch, controls.touched ? pair(controls.touch_x, controls.touch_y) : 0U);
    put(touch + 1, controls.touched);
    begin_entry(touch_section, next_);
    held_ = held;
    next_ = (next_ + 1U) % entry_count;
    kernel_.signal(*events_[0]);
    kernel_.signal(*events_[1]);
}

void InputService::handle(Request& request) {
    switch (request.command()) {
    case 0x0a:  // GetIPCHandles
        request.reply(result::success, 1, 7);
        return request.set_handles(2, {shared_, events_[0], events_[1], events_[2], events_[3], events_[4]});
    case 0x11:  // EnableAccelerometer
    case 0x12:  // DisableAccelerometer
    case 0x13:  // EnableGyroscopeLow
    case 0x14:  // DisableGyroscopeLow
        return request.reply(result::success);
    case 0x15: {  // GetGyroscopeLowRawToDpsCoefficient
        constexpr float units_per_degree = 14.375F;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &units_per_degree, 4);
        request.reply(result::success, 2);
        return request.set(2, bits);
    }
    case 0x17:  // GetSoundVolume, 0 à 63
        request.reply(result::success, 2);
        return request.set(2, 63);
    default: return request.unsupported("hid:USER");
    }
}

} // namespace ravenemu::n3ds
