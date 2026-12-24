#pragma once

#include "memory/memory.hpp"
#include "ppu/engine2d.hpp"
#include "ppu/raster/render_thread.hpp"
#include "ppu/raster/renderer.hpp"
#include "ppu/vram.hpp"

#include <array>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <span>
#include <thread>

// Lignes des moteurs 2D dessinées sur un fil à part. La machine confie chaque
// ligne à son début (push), avec une copie des registres de ce moment
// (Engine2d::LineSource), et continue. Elle attend toutes les lignes confiées
// (finish) avant ce qui change ce qu'elles lisent :
// - une écriture dans la VRAM des écrans, une palette ou l'OAM ;
// - une écriture de VRAMCNT ;
// - le V-Blank : l'image est alors entière, et la 3D peut passer à la suivante ;
// - l'état instantané, ou la lecture de l'image par l'hôte.
// Attendre n'est pas perdre son temps : la machine dessine elle-même les
// lignes que le fil n'a pas prises. L'image est donc, octet pour octet, celle
// de lignes dessinées à leur début.
// Le fil prend `batch` lignes à la fois, et n'est réveillé que toutes les
// `published_together` lignes. Sans fil (set_threaded(false), ou fil impossible
// à créer), chaque ligne est dessinée sur-le-champ.
namespace ravenemu::nds {

class LineThread {
public:
    using Pixels = std::span<std::uint32_t, Engine2d::width>;

    LineThread(const Vram& vram, const Memory& memory, const Renderer& renderer, RenderThread& render_thread) noexcept
        : vram_(vram), memory_(memory), renderer_(renderer), render_thread_(render_thread) {}
    LineThread(const LineThread&) = delete;
    LineThread& operator=(const LineThread&) = delete;
    ~LineThread();

    void set_threaded(bool threaded);
    // Des lignes confiées ne sont peut-être pas encore dessinées.
    [[nodiscard]] bool busy() const noexcept { return count_ != 0; }
    // Ligne du moteur A (`main`) ou B, dans `out` ; `source` et `out` restent en
    // place jusqu'à `finish`.
    void push(bool main, unsigned line, const Engine2d::LineSource& source, Pixels out);
    // Toutes les lignes confiées sont dessinées.
    void finish() {
        if (count_ != 0) finish_lines();
    }

private:
    struct Line {
        const Engine2d::LineSource* source;
        std::uint32_t* out;
        std::uint8_t line;
        bool main;
    };
    static constexpr unsigned published_together = 16;
    static constexpr unsigned batch = 4;

    void draw(const Line& line) const;
    void draw_batch(std::unique_lock<std::mutex>& lock);
    void finish_lines();
    void publish(unsigned count);
    void stop();
    void run();

    const Vram& vram_;
    const Memory& memory_;
    const Renderer& renderer_;
    RenderThread& render_thread_;
    bool threaded_{true};
    std::array<Line, 2 * 192> lines_{};  // une image des deux moteurs
    unsigned count_{};                   // lignes confiées ; lu par la machine seule
    // Partagé entre les deux fils, sous `mutex_`.
    std::mutex mutex_;
    std::condition_variable wake_;  // lignes à prendre, ou arrêt
    std::condition_variable done_;  // dernière ligne prise dessinée
    unsigned published_{};          // lignes que le fil peut prendre
    unsigned taken_{};
    unsigned drawn_{};
    bool stopping_{};
    std::thread worker_;  // créé à la première ligne
};

} // namespace ravenemu::nds
