#pragma once

#include "memory/drawing_claims.hpp"
#include "ppu/raster/command_processor.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>

// Les commandes du RDP exécutées sur un fil à part. La machine les confie dans
// l'ordre (push) et continue ; Rdram attend un tracé (wait_for) avant de
// toucher à une page dont il se sert encore. Le résultat est donc, octet pour
// octet, celui de commandes exécutées sur-le-champ.
//
// Le rang d'une commande est le nombre de mots confiés jusqu'à sa fin. Sans fil
// (set_threaded(false), ou fil impossible à créer), rien n'est différé.
namespace ravenemu::n64 {

class DrawingThread final : public DrawingWaiter {
public:
    explicit DrawingThread(CommandProcessor& commands) noexcept : commands_(commands) {}
    DrawingThread(const DrawingThread&) = delete;
    DrawingThread& operator=(const DrawingThread&) = delete;
    ~DrawingThread() { stop(); }

    void set_threaded(bool threaded) noexcept;
    // Confie une commande et rend son rang. Le fil peut ne la voir qu'à
    // publish.
    DrawingRank push(CommandWords command) noexcept;
    void publish() noexcept;
    DrawingRank wait_for(DrawingRank rank) noexcept override;
    void finish() noexcept { wait_for(pushed_); }

private:
    static constexpr std::size_t capacity = std::size_t{1} << 15U; // en mots
    // Le fil est prévenu au plus tard après tant de mots.
    static constexpr std::size_t published_together = 1024;

    [[nodiscard]] bool start() noexcept;
    void stop() noexcept;
    void run() noexcept;
    void execute_next(DrawingRank rank) noexcept;

    CommandProcessor& commands_;
    bool threaded_ = true;
    DrawingRank pushed_ = 0; // lu par la machine seule
    std::array<std::uint64_t, capacity> words_{};

    // Partagé entre les deux fils.
    std::atomic<DrawingRank> published_{0}; // mots que le fil peut prendre
    std::atomic<DrawingRank> finished_{0};  // et mots exécutés
    std::atomic<DrawingRank> awaited_{none}; // rang que la machine attend
    std::atomic<bool> idle_{false};         // le fil dort, ou va dormir
    bool stopping_ = false;                 // sous `mutex_`
    std::mutex mutex_;
    std::condition_variable wake_; // des mots à prendre, ou l'arrêt
    std::condition_variable done_; // le rang attendu est atteint
    std::thread worker_;           // créé à la première commande

    static constexpr DrawingRank none = ~DrawingRank{0};
};

} // namespace ravenemu::n64
