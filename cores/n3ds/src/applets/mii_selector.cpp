#include "applets/mii_selector.hpp"

#include "applets/applet_words.hpp"
#include "applets/mii_data.hpp"
#include "applets/record.hpp"
#include "services/owner_profile.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ravenemu::n3ds {

namespace {

namespace field {
constexpr std::size_t can_cancel = 0x0, title = 0x8, title_room = 64, allowed = 0x9a;
// Réponse, qui prend la place du début de la configuration.
constexpr std::size_t none_chosen = 0x0, guest = 0x8, mii = 0xc, answer_size = 0x84;
} // namespace field

} // namespace

MiiSelector::MiiSelector(const Bytes& configuration, Language language) {
    const Record state{configuration};
    const auto words = applet_words(language);
    can_choose_ = state.get<std::uint8_t>(field::allowed) != 0;
    can_cancel_ = state.get<std::uint8_t>(field::can_cancel) != 0 || !can_choose_;
    auto title = state.text(field::title, field::title_room);
    if (title.empty()) title = words.choose_mii;
    std::vector<std::u16string> choices;
    if (can_cancel_) choices.emplace_back(words.cancel);
    if (can_choose_) choices.emplace_back(owner_name.begin(), owner_name.end());
    box_.emplace(std::move(title), std::move(choices), std::u16string{words.next});
}

void MiiSelector::update(const AppletInput& input) {
    const auto choice = box_ ? box_->update(input) : std::nullopt;
    if (!choice) return;
    chosen_ = can_choose_ && (*choice == 1 || !can_cancel_);
    box_.reset();
}

void MiiSelector::draw(Screen screen, Canvas& canvas) const {
    if (screen == Screen::top) canvas.darken();
    else if (box_) box_->draw(canvas);
}

SystemApplet::Bytes MiiSelector::result() {
    Record answer{Bytes(field::answer_size)};
    answer.set(field::none_chosen, std::uint32_t{!chosen_});
    answer.set(field::guest, 0xffff'ffffU);  // aucun Mii invité
    auto bytes = answer.bytes();
    if (chosen_) std::ranges::copy(owner_mii(), bytes.begin() + static_cast<std::ptrdiff_t>(field::mii));
    return bytes;
}

} // namespace ravenemu::n3ds
