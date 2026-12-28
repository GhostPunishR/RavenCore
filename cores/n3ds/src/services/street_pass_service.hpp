#pragma once

#include "kernel/kernel.hpp"
#include "services/service.hpp"
#include "storage/storage.hpp"
#include "storage/street_pass_boxes.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <utility>

// « cecd:u », StreetPass (3dbrew, « CECD Services »). Le jeu y prépare sa boîte et y
// range ses messages, que la console garde avec sa sauvegarde ; il ne croise jamais
// personne, et n'en reçoit donc aucun.
namespace ravenemu::n3ds {

class StreetPassService final : public Service {
public:
    StreetPassService(Kernel& kernel, std::shared_ptr<Storage> storage) : kernel_(kernel), storage_(std::move(storage)) {}
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(opened_.title, opened_.item, opened_.writable);
        archive.object(encounter_);
        archive.object(state_changed_);
        archive.require(opened_.item == 0 || StreetPassBoxes::is_openable(static_cast<StreetPassBoxes::Item>(opened_.item)));
    }

private:
    // Ce que le programme a ouvert en dernier ; numéro nul : rien.
    struct Opened {
        std::uint32_t title{};
        std::uint32_t item{};
        bool writable{};
    };

    [[nodiscard]] StreetPassBoxes boxes() const { return StreetPassBoxes{storage_->street_pass()}; }
    Result open(std::uint32_t title, std::uint32_t item, std::uint32_t flags, std::uint32_t& size);
    Result read(Request& request, unsigned buffer_index, std::uint32_t& size);
    Result write(Request& request, unsigned buffer_index);
    void read_message(Request& request, bool sealed);
    void write_message(Request& request, bool sealed);
    void remove(Request& request);
    void system_information(Request& request);

    Kernel& kernel_;
    std::shared_ptr<Storage> storage_;
    Opened opened_;
    std::shared_ptr<Event> encounter_ = std::make_shared<Event>(Reset::one_shot);
    std::shared_ptr<Event> state_changed_ = std::make_shared<Event>(Reset::one_shot);
};

} // namespace ravenemu::n3ds
