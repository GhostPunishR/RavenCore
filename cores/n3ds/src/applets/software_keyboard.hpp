#pragma once

#include "applets/button_bar.hpp"
#include "applets/keyboard_layout.hpp"
#include "applets/message_box.hpp"
#include "applets/record.hpp"
#include "applets/shared_block.hpp"
#include "applets/system_applet.hpp"
#include "services/config_service.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Le clavier à l'écran (« swkbd ») : un texte ou un nombre, demandé au joueur. Structure
// d'échange : celle de libctru (applets/swkbd.h) ; le texte passe par une mémoire partagée.
//
// Au stylet, ou à la manette : la croix choisit une touche, A la presse, B efface, X met
// en majuscule, Y espace, L et R déplacent le curseur, Select change de page, Start valide.
namespace ravenemu::n3ds {

class SoftwareKeyboard final : public SystemApplet {
public:
    SoftwareKeyboard(Bytes configuration, SharedBlock shared, Language language);

    void update(const AppletInput& input) override;
    void draw(Screen screen, Canvas& canvas) const override;
    [[nodiscard]] bool finished() const noexcept override { return stage_ == Stage::finished; }
    [[nodiscard]] Bytes result() override { return state_.bytes(); }
    // Le jeu peut vérifier le texte avant que le clavier ne se ferme.
    [[nodiscard]] std::optional<Bytes> take_question() override;
    void answer(std::span<const std::uint8_t> bytes) override;

private:
    enum class Stage : std::uint8_t { typing, question, waiting, refused, finished };
    enum class Slot : std::uint8_t { left, middle, right };
    enum class Password : std::uint8_t { none, hidden, hidden_later };

    void read_configuration(Language language);
    void press(const Key& key);
    void press_button(std::size_t index);
    void move_focus(int dx, int dy);
    void insert(char16_t code);
    void erase();
    void show_page(KeyboardPage page, bool shifted);
    [[nodiscard]] bool accepts(char16_t code) const noexcept;
    [[nodiscard]] bool valid() const noexcept;
    void finish(std::int32_t result, bool keep_text);
    [[nodiscard]] std::u16string shown_text() const;
    void draw_text(Canvas& canvas) const;
    void draw_keys(Canvas& canvas) const;

    Record state_;
    SharedBlock shared_;
    Stage stage_{Stage::typing};
    std::u16string confirm_label_;

    std::u16string text_, hint_;
    std::size_t longest_{}, cursor_{}, digits_allowed_{};
    std::uint32_t filters_{}, rule_{};
    Password password_{};
    bool darken_{};
    unsigned since_typed_{};  // images depuis le dernier caractère

    KeyboardOptions options_;
    KeyboardPage page_{};
    bool shifted_{};
    std::vector<Key> keys_;
    ButtonBar bar_;
    std::vector<Slot> slots_;           // bouton du jeu qui correspond à chacun
    std::optional<std::size_t> focus_;  // touche, puis bouton, choisie à la croix
    std::size_t chosen_{};              // bouton pressé, le temps que le jeu réponde
    std::optional<MessageBox> refusal_;
};

} // namespace ravenemu::n3ds
