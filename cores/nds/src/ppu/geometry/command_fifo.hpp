#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// File des commandes de géométrie (GBATEK, « DS 3D Geometry Commands ») :
// un FIFO de 256 entrées et un PIPE de 4 ; une entrée porte une commande de
// 8 bits et un paramètre de 32 bits. Une entrée va au PIPE si le FIFO est
// vide et le PIPE pas plein, sinon au FIFO ; quand le PIPE tombe sous 3
// entrées, 2 entrées passent du FIFO au PIPE. Une commande sans paramètre
// occupe une entrée, une commande à N paramètres en occupe N.
// Commandes valides : 10h-1Ch, 20h-2Bh, 30h-34h, 40h-41h, 50h, 60h, 70h-72h ;
// les autres sont ignorées sans prendre de paramètre.
namespace ravenemu::nds::geometry {

namespace detail {

constexpr std::int8_t count_parameters(unsigned command) noexcept {
    switch (command) {
    case 0x10: return 1;   // MTX_MODE
    case 0x11: return 0;   // MTX_PUSH
    case 0x12:             // MTX_POP
    case 0x13:             // MTX_STORE
    case 0x14: return 1;   // MTX_RESTORE
    case 0x15: return 0;   // MTX_IDENTITY
    case 0x16: return 16;  // MTX_LOAD_4x4
    case 0x17: return 12;  // MTX_LOAD_4x3
    case 0x18: return 16;  // MTX_MULT_4x4
    case 0x19: return 12;  // MTX_MULT_4x3
    case 0x1a: return 9;   // MTX_MULT_3x3
    case 0x1b:             // MTX_SCALE
    case 0x1c: return 3;   // MTX_TRANS
    case 0x20:             // COLOR
    case 0x21:             // NORMAL
    case 0x22: return 1;   // TEXCOORD
    case 0x23: return 2;   // VTX_16
    case 0x24:             // VTX_10
    case 0x25:             // VTX_XY
    case 0x26:             // VTX_XZ
    case 0x27:             // VTX_YZ
    case 0x28:             // VTX_DIFF
    case 0x29:             // POLYGON_ATTR
    case 0x2a:             // TEXIMAGE_PARAM
    case 0x2b: return 1;   // PLTT_BASE
    case 0x30:             // DIF_AMB
    case 0x31:             // SPE_EMI
    case 0x32:             // LIGHT_VECTOR
    case 0x33: return 1;   // LIGHT_COLOR
    case 0x34: return 32;  // SHININESS
    case 0x40: return 1;   // BEGIN_VTXS
    case 0x41: return 0;   // END_VTXS
    case 0x50:             // SWAP_BUFFERS
    case 0x60: return 1;   // VIEWPORT
    case 0x70: return 3;   // BOX_TEST
    case 0x71: return 2;   // POS_TEST
    case 0x72: return 1;   // VEC_TEST
    default: return -1;
    }
}
inline constexpr auto parameter_counts = [] {
    std::array<std::int8_t, 256> counts{};
    for (unsigned command = 0; command < counts.size(); ++command) counts[command] = count_parameters(command);
    return counts;
}();

} // namespace detail

// Nombre de paramètres d'une commande, -1 si elle n'existe pas.
constexpr int parameter_count(unsigned command) noexcept {
    return command < detail::parameter_counts.size() ? detail::parameter_counts[command] : -1;
}

// Entrées occupées par une commande valide.
constexpr std::size_t entries_of(unsigned command) noexcept {
    const auto count = parameter_count(command);
    return count <= 0 ? 1U : static_cast<std::size_t>(count);
}

struct Entry {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(command, parameter);
        archive.require(parameter_count(command) >= 0);  // seules les commandes connues entrent
    }
    std::uint8_t command{};
    std::uint32_t parameter{};
};

class CommandFifo {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        const auto middle = entries_.begin() + static_cast<std::ptrdiff_t>(first_ + pipe_);
        std::vector<Entry> pipe(entries_.begin() + static_cast<std::ptrdiff_t>(first_), middle);
        std::vector<Entry> fifo(middle, entries_.end());
        archive.dynamic(pipe, pipe_capacity);
        archive.dynamic(fifo, 16 * fifo_capacity);
        // Le FIFO ne se remplit qu'une fois le tube plein, et le tube se
        // recharge du FIFO : une entrée en attente n'est jamais derrière un tube vide.
        archive.require(fifo.empty() || !pipe.empty());
        if constexpr (Archive::loading) {
            first_ = 0;
            pipe_ = pipe.size();
            entries_ = std::move(pipe);
            entries_.insert(entries_.end(), fifo.begin(), fifo.end());
            tests_ = static_cast<std::size_t>(std::count_if(entries_.begin(), entries_.end(), is_test));
        }
    }
    static constexpr std::size_t fifo_capacity = 256;
    static constexpr std::size_t pipe_capacity = 4;

    void push(Entry entry) {
        if (pipe_ == total() && pipe_ < pipe_capacity) ++pipe_;
        entries_.push_back(entry);
        tests_ += is_test(entry) ? 1U : 0U;
    }
    [[nodiscard]] Entry front() const { return entries_[first_]; }
    void pop() {
        tests_ -= is_test(entries_[first_]) ? 1U : 0U;
        --pipe_;
        if (++first_ == entries_.size()) {
            entries_.clear();
            first_ = 0;
        } else if (first_ == 4 * fifo_capacity) {  // la place des entrées sorties est rendue
            entries_.erase(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(first_));
            first_ = 0;
        }
        if (pipe_ < 3) pipe_ += std::min<std::size_t>(2, waiting());
    }
    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }
    [[nodiscard]] std::size_t total() const noexcept { return entries_.size() - first_; }
    // Entrées du FIFO seul (GXSTAT bits 16-24), au plus 256.
    [[nodiscard]] std::size_t fifo_count() const noexcept { return std::min(waiting(), fifo_capacity); }
    [[nodiscard]] bool full() const noexcept { return waiting() >= fifo_capacity; }
    // Un test (BOX_TEST, POS_TEST ou VEC_TEST) attend son tour.
    [[nodiscard]] bool holds_test() const noexcept { return tests_ != 0; }

private:
    // Les tests sont les dernières commandes, et seules les commandes connues entrent.
    static constexpr bool is_test(const Entry& entry) noexcept { return entry.command >= 0x70; }
    [[nodiscard]] std::size_t waiting() const noexcept { return total() - pipe_; }

    // Le tube, puis le FIFO, à partir de `first_` ; vide dès que tout est sorti.
    std::vector<Entry> entries_;
    std::size_t first_{};
    std::size_t pipe_{};   // entrées dans le tube, 4 au plus
    std::size_t tests_{};  // entrées de tests ; déduit des autres
};

// GXFIFO (0x04000400) : un mot de commandes groupées (jusqu'à quatre, 00h
// ensuite pour aucune), puis les paramètres de chacune, dans l'ordre.
// `emit` reçoit chaque entrée prête.
class PackedCommands {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(commands_, count_, index_, remaining_);
        // Commandes connues ; des paramètres restent à venir pour la commande
        // en cours seulement, au plus son nombre de paramètres.
        archive.require(count_ <= commands_.size() && index_ <= count_);
        for (unsigned slot = 0; slot < count_; ++slot) archive.require(parameter_count(commands_[slot]) >= 0);
        archive.require(remaining_ == 0 ||
                        (index_ < count_ && static_cast<int>(remaining_) <= parameter_count(commands_[index_])));
    }
    template <typename Emit>
    void write(std::uint32_t word, Emit&& emit) {
        if (remaining_ > 0) {
            emit(Entry{commands_[index_], word});
            if (--remaining_ == 0) advance(emit);
            return;
        }
        count_ = 0;
        for (unsigned slot = 0; slot < 4; ++slot) {
            const auto command = static_cast<std::uint8_t>(word >> (8U * slot));
            if (slot > 0 && command == 0) break;
            if (parameter_count(command) >= 0) commands_[count_++] = command;
        }
        index_ = 0;
        start(emit);
    }

private:
    // Les commandes sans paramètre partent aussitôt ; la première qui en
    // attend arrête la file.
    template <typename Emit>
    void start(Emit&& emit) {
        while (index_ < count_) {
            const auto count = parameter_count(commands_[index_]);
            if (count > 0) {
                remaining_ = static_cast<unsigned>(count);
                return;
            }
            emit(Entry{commands_[index_], 0});
            ++index_;
        }
    }
    template <typename Emit>
    void advance(Emit&& emit) {
        ++index_;
        start(emit);
    }

    std::array<std::uint8_t, 4> commands_{};
    unsigned count_{};
    unsigned index_{};
    unsigned remaining_{};
};

} // namespace ravenemu::nds::geometry
