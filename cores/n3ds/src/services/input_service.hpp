#pragma once

#include "input/controls.hpp"
#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <array>
#include <cstdint>
#include <memory>

// « hid:USER » : boutons, stick et écran tactile, posés dans une mémoire partagée
// où le programme lit les huit derniers relevés.
namespace ravenemu::n3ds {

class InputService final : public Service {
public:
    explicit InputService(Kernel& kernel);
    void handle(Request& request) override;
    // Nouveau relevé, annoncé au programme.
    void update(const Controls& controls);

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(shared_);
        for (auto& event : events_) archive.object(event);
        archive(next_, held_);
        archive.require(!shared_->pages.empty() && next_ < entry_count);
    }

private:
    static constexpr std::uint32_t entry_count = 8;  // relevés gardés dans la mémoire partagée

    // Position d'une partie de la mémoire partagée, en mots de 32 bits.
    void begin_entry(std::uint32_t section, std::uint32_t index);
    void put(std::uint32_t word, std::uint32_t value);

    Kernel& kernel_;
    std::shared_ptr<MemoryBlock> shared_ = std::make_shared<MemoryBlock>();
    std::array<std::shared_ptr<Event>, 5> events_;  // manette (deux fois), accéléromètre, gyroscope, mise au point
    std::uint32_t next_{};
    std::uint32_t held_{};
};

} // namespace ravenemu::n3ds
