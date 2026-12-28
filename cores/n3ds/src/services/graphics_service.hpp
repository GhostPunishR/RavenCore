#pragma once

#include "kernel/kernel.hpp"
#include "ppu/display.hpp"
#include "ppu/graphics_processor.hpp"
#include "ppu/registers.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>
#include <span>

// « gsp::Gpu » : le programme y règle les écrans, y pose ses commandes graphiques
// et y reçoit les interruptions de l'image, par une mémoire partagée.
namespace ravenemu::n3ds {

class GraphicsService final : public Service {
public:
    GraphicsService(Kernel& kernel, VideoRegisters& registers, GraphicsProcessor& processor);
    void handle(Request& request) override;
    // Retour du balayage : nouveaux tampons d'image, puis interruptions des écrans.
    void vertical_blank();

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(shared_);
        archive.optional_object(relay_);
        archive(initialized_);
        archive.require(!shared_->pages.empty());
    }

private:
    enum class Interrupt : std::uint8_t { fill_0, fill_1, top_blank, bottom_blank, transfer, drawing, dma };

    // Tampon d'image d'un écran, tel que le programme le décrit.
    struct Buffer {
        std::uint32_t active{};
        std::uint32_t left{};
        std::uint32_t right{};
        std::uint32_t stride{};
        std::uint32_t format{};
        std::uint32_t select{};
    };
    static constexpr std::uint32_t command_size = 8;  // mots

    void write_registers(Request& request, bool masked);
    void repeat_register(Request& request);
    void read_registers(Request& request);
    void set_buffer(Screen screen, const Buffer& buffer);
    void take_new_buffer(Screen screen);
    void run_commands();
    void run_command(std::span<const std::uint32_t, command_size> command);
    void copy(std::uint32_t source, std::uint32_t destination, std::uint32_t size);
    void draw(std::uint32_t address, std::uint32_t size);
    void transfer(std::span<const std::uint32_t, command_size> command);
    void copy_lines(std::span<const std::uint32_t, command_size> command);
    void fill(std::uint32_t begin, std::uint32_t value, std::uint32_t end, std::uint32_t control, Interrupt done);
    void interrupt(Interrupt source);

    [[nodiscard]] std::uint8_t* shared(std::uint32_t offset, std::uint32_t size) noexcept {
        return kernel_.memory.physical().range(shared_->pages[0] + offset, size).data();
    }

    Kernel& kernel_;
    VideoRegisters& registers_;
    GraphicsProcessor& processor_;
    std::shared_ptr<MemoryBlock> shared_ = std::make_shared<MemoryBlock>();
    std::shared_ptr<Event> relay_;  // signalé à chaque interruption, une fois le programme inscrit
    bool initialized_{};
};

} // namespace ravenemu::n3ds
