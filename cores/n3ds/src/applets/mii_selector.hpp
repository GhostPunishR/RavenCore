#pragma once

#include "applets/message_box.hpp"
#include "applets/system_applet.hpp"
#include "services/config_service.hpp"

#include <optional>

// Choix d'un Mii (« appletEd »). La console n'en a qu'un, celui de son propriétaire, au
// visage neutre. Structures d'échange : MiiSelectorConf et MiiSelectorReturn de libctru
// (applets/miiselector.h, mii.h). Les Mii invités, dessinés par Nintendo, manquent.
namespace ravenemu::n3ds {

class MiiSelector final : public SystemApplet {
public:
    MiiSelector(const Bytes& configuration, Language language);

    void update(const AppletInput& input) override;
    void draw(Screen screen, Canvas& canvas) const override;
    [[nodiscard]] bool finished() const noexcept override { return !box_; }
    [[nodiscard]] Bytes result() override;

    // Relu dans un programme fait de la même configuration.
    template <class Archive>
    void serialize(Archive& archive) {
        auto open = box_.has_value();
        archive(open, chosen_);
        archive.require(!open || box_);
        if (open) archive(*box_);
        else box_.reset();
    }

private:
    std::optional<MessageBox> box_;
    bool can_cancel_{}, can_choose_{}, chosen_{};
};

} // namespace ravenemu::n3ds
