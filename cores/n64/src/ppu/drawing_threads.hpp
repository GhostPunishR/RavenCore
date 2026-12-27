#pragma once

#include "memory/drawing_claims.hpp"
#include "ppu/drawing_partition.hpp"
#include "ppu/raster/command_processor.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>

// Les commandes du RDP exécutées sur un ou deux fils à part. La machine les
// confie dans l'ordre (push) et continue ; Rdram attend un tracé (wait_for)
// avant de toucher à une page dont il se sert encore. Le résultat est donc,
// octet pour octet, celui de commandes exécutées sur-le-champ.
//
// À deux, chaque fil exécute toutes les commandes, avec ses propres réglages et
// ses propres textures, mais ne trace qu'une ligne sur deux. Ils ne s'attendent
// que là où DrawingPartition le demande.
//
// Le rang d'une commande est le nombre de mots confiés jusqu'à sa fin. Sans fil
// (set_count(0), ou fil impossible à créer), rien n'est différé.
namespace ravenemu::n64 {

class DrawingThreads final : public DrawingWaiter {
public:
    static constexpr unsigned most = 2;

    DrawingThreads(CommandProcessor& commands, RdramCells& ram) noexcept : commands_(commands), second_(ram), wanted_(suitable_count()) {}
    DrawingThreads(const DrawingThreads&) = delete;
    DrawingThreads& operator=(const DrawingThreads&) = delete;
    ~DrawingThreads() { stop(); }

    void set_count(unsigned count) noexcept;
    // Confie une commande et rend son rang. Les fils peuvent ne la voir qu'à
    // publish.
    DrawingRank push(CommandWords command, DrawingOrder order) noexcept;
    void publish() noexcept;
    DrawingRank wait_for(DrawingRank rank) noexcept override;
    void finish() noexcept { wait_for(pushed_); }
    // Les réglages viennent d'être remplacés, tout étant fini.
    void restart() noexcept { second_.copy_state(commands_); }

private:
    static constexpr std::size_t capacity = std::size_t{1} << 15U; // en mots
    // Les fils sont prévenus au plus tard après tant de mots.
    static constexpr std::size_t published_together = 1024;
    static constexpr DrawingRank none = ~DrawingRank{0};
    // Les deux bits hauts d'une commande ne servent pas : ils portent son ordre.
    static constexpr std::uint64_t meeting_mark = std::uint64_t{1} << 63U;
    static constexpr std::uint64_t alone_mark = std::uint64_t{1} << 62U;

    struct Painter {
        std::atomic<DrawingRank> finished{0};                 // mots exécutés
        std::atomic<DrawingRank> awaited_by_machine{none};    // rang que la machine attend
        std::atomic<DrawingRank> awaited_by_painter{none};    // et que l'autre fil attend
        std::atomic<bool> idle{false};                        // le fil dort, ou va dormir
        std::thread thread;
    };

    [[nodiscard]] static unsigned suitable_count() noexcept;
    void start() noexcept;
    void stop() noexcept;
    [[nodiscard]] DrawingRank finished() const noexcept;
    void run(unsigned index) noexcept;
    void execute_next(unsigned index, DrawingRank rank) noexcept;
    void meet(Painter& other, DrawingRank rank) noexcept;

    CommandProcessor& commands_; // du premier fil, et de la machine sans fil
    CommandProcessor second_;
    unsigned wanted_;       // nombre de fils voulus
    unsigned count_ = 0;    // et créés, à la première commande
    DrawingRank pushed_ = 0; // lu par la machine seule
    std::array<std::uint64_t, capacity> words_{};

    // Partagé entre les fils.
    std::atomic<DrawingRank> published_{0}; // mots que les fils peuvent prendre
    std::array<Painter, most> painters_;
    bool stopping_ = false; // sous `mutex_`
    std::mutex mutex_;
    std::condition_variable wake_; // des mots à prendre, ou l'arrêt
    std::condition_variable done_; // un rang attendu est atteint
};

} // namespace ravenemu::n64
