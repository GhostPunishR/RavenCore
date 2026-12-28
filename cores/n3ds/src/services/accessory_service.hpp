#pragma once

#include "infrared/circle_pad_pro.hpp"
#include "infrared/received_packets.hpp"
#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>

// « ir:USER », la liaison infrarouge avec un accessoire. Le seul qui puisse répondre est
// le Circle Pad Pro, si l'hôte l'a branché.
namespace ravenemu::n3ds {

class AccessoryService final : public Service {
public:
    AccessoryService(Kernel& kernel, bool circle_pad_pro) noexcept : kernel_(kernel), circle_pad_pro_(circle_pad_pro) {}
    void handle(Request& request) override;
    // Une image commence, avec ces commandes.
    void update(const Controls& controls) noexcept { pad_.hold(controls); }
    // Du temps a passé : l'accessoire a pu répondre.
    void receive();

    template <class Archive>
    void serialize(Archive& archive) {
        archive.optional_object(memory_);
        archive.object(received_);
        archive.object(sent_);
        archive.object(link_changed_);
        archive(circle_pad_pro_, pad_, packets_, send_size_, shows_status_, own_id_);
        archive.choice(link_, Link::connected);
        archive.require(packets_.fits(shared()) && (memory_ || link_ == Link::none));
    }

private:
    enum class Link : std::uint8_t { none, connecting, connected };

    [[nodiscard]] SharedBlock shared() const { return {kernel_.memory.physical(), memory_}; }
    [[nodiscard]] bool start(const Request& request, bool shows_status);
    void stop();
    void connect(std::uint32_t machine);
    void disconnect();
    [[nodiscard]] bool send(const Request& request);
    void show_status() const;

    Kernel& kernel_;
    bool circle_pad_pro_;  // branché
    CirclePadPro pad_;
    std::shared_ptr<MemoryBlock> memory_;  // du programme ; absente avant l'ouverture de la liaison
    ReceivedPackets packets_;
    std::uint32_t send_size_{};
    bool shows_status_{};  // l'état de la liaison est au début de la mémoire partagée
    std::uint8_t own_id_{};
    Link link_{};
    std::shared_ptr<Event> received_ = std::make_shared<Event>(Reset::one_shot);
    std::shared_ptr<Event> sent_ = std::make_shared<Event>(Reset::one_shot);
    std::shared_ptr<Event> link_changed_ = std::make_shared<Event>(Reset::one_shot);
};

} // namespace ravenemu::n3ds
