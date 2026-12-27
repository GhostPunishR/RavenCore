#pragma once

#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/rdram.hpp"
#include "ppu/command_queue.hpp"
#include "ppu/drawing_partition.hpp"
#include "ppu/drawing_threads.hpp"
#include "ppu/raster/command_processor.hpp"
#include "ppu/raster/drawing_forecast.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// DP (0x04100000 et 0x04200000) : le RDP, processeur de dessin, vu de ses
// registres. Il lit une liste de commandes, en mémoire centrale ou dans la
// DMEM du RSP, entre l'adresse START et l'adresse END, et l'exécute.
//
// Une liste s'allonge en réécrivant END seul. Une nouvelle liste donnée avant
// que la précédente soit entièrement lue attend son tour ; il n'y a de place
// que pour une.
namespace ravenemu::n64 {

class DisplayProcessor {
public:
    DisplayProcessor(Rdram& ram, std::span<const std::uint8_t> signal_memory, MipsInterface& mips, Scheduler& scheduler) noexcept
        : ram_(ram), signal_memory_(signal_memory), mips_(mips), scheduler_(scheduler), commands_(ram.cells()), partition_(ram.size()),
          drawing_(commands_, ram.cells()) {
        ram_.claims().set_waiter(&drawing_);
    }
    ~DisplayProcessor() { ram_.claims().set_waiter(nullptr); }
    DisplayProcessor(const DisplayProcessor&) = delete;
    DisplayProcessor& operator=(const DisplayProcessor&) = delete;

    // Dessiner sur un ou deux autres fils, ou sur-le-champ (0) : même résultat.
    void set_drawing_threads(unsigned count) noexcept { drawing_.set_count(count); }

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    [[nodiscard]] std::uint32_t read_span(std::uint32_t address) const noexcept { return span_[(address >> 2U) & 3U]; }
    void write_span(std::uint32_t address, std::uint32_t value) noexcept { span_[(address >> 2U) & 3U] = value; }

    // Event::display_processor.
    void advance() noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        drawing_.finish();
        archive(commands_, start_, end_, current_, waiting_end_, status_, span_, queue_, busy_until_, syncing_);
        archive.require(((start_ | end_ | current_ | waiting_end_) & ~address_mask) == 0 && busy_until_ <= Scheduler::latest);
        if constexpr (Archive::loading) {
            forecast_.restart(commands_.state());
            drawing_.restart();
        }
    }

private:
    static constexpr std::uint32_t address_mask = 0x00FFFFF8;

    enum Status : std::uint32_t {
        from_signal_memory = 0x001,
        frozen = 0x002,
        clock_running = 0x008,
        pipe_busy = 0x020,
        command_busy = 0x040,
        ready = 0x080,
        reading = 0x100, // il reste des commandes à lire
        end_valid = 0x200,
        start_valid = 0x400,
    };

    void write_status(std::uint32_t value) noexcept;
    void set_end(std::uint32_t address) noexcept;
    // Lit la suite de la liste, puis de celle qui attend, même gelé.
    void read_ahead() noexcept;
    void take_waiting_list() noexcept;
    [[nodiscard]] std::uint64_t fetch() noexcept;
    // Exécute ce qui est lu, une tranche de temps à la fois.
    void run() noexcept;
    void execute_waiting() noexcept;

    Rdram& ram_;
    std::span<const std::uint8_t> signal_memory_;
    MipsInterface& mips_;
    Scheduler& scheduler_;
    CommandProcessor commands_;
    DrawingForecast forecast_;
    DrawingPartition partition_;
    DrawingThreads drawing_;

    std::uint32_t start_ = 0;
    std::uint32_t end_ = 0;
    std::uint32_t current_ = 0;
    std::uint32_t waiting_end_ = 0;
    std::uint32_t status_ = 0;
    std::array<std::uint32_t, 4> span_{};

    CommandQueue queue_;
    Cycles busy_until_ = 0;
    bool syncing_ = false; // SYNC_FULL attend la fin des tracés
};

} // namespace ravenemu::n64
