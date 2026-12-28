#pragma once

#include "cpu/recompiler/arm64_assembler.hpp"
#include "cpu/recompiler/float_cache.hpp"
#include "cpu/recompiler/instruction.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Traduit une suite d'instructions du programme, un bloc, en code ARM64.
//
// Un bloc commence par retirer sa longueur du compte de la tranche : s'il n'y tient
// pas en entier, il rend la main sans rien faire, et l'interpréteur finit la
// tranche. Il rend aussi la main devant ce qu'il ne sait pas faire : instruction
// rare, page absente, accès non aligné. Les deux passent donc par les mêmes états,
// à l'instruction près.
namespace ravenemu::n3ds {
class ProcessMemory;
}

namespace ravenemu::n3ds::recompiler {

// Place de l'état du programme, en octets depuis son registre R0.
struct Layout {
    std::uint32_t negative;
    std::uint32_t zero;
    std::uint32_t carry;
    std::uint32_t overflow;
    std::uint32_t sticky_overflow;
    std::uint32_t floats;
    std::uint32_t float_control;
    std::uint32_t local_storage;
    std::uint32_t reservation;
    std::uint32_t reserved_address;
};

// Sorties communes à tous les blocs, en mots depuis le début de la mémoire du code.
struct Stubs {
    std::size_t indirect;     // saut vers l'adresse de host::target
    std::size_t lookup;       // bloc host::target pas encore connu
    std::size_t interpret;    // une instruction pour l'interpréteur, à host::target
    std::size_t out_of_time;  // le reste de la tranche pour l'interpréteur
};

class BlockCompiler {
public:
    static constexpr std::size_t longest = 48;  // instructions

    // Saut à diriger vers le bloc `target` quand il existera.
    struct Link {
        std::size_t place;
        std::uint32_t target;
    };

    // `layout` et `stubs` doivent durer autant que lui.
    BlockCompiler(const ProcessMemory& memory, const Layout& layout, const Stubs& stubs) noexcept
        : memory_(memory), layout_(layout), stubs_(stubs), floats_(code_, layout.floats) {}
    BlockCompiler(const BlockCompiler&) = delete;
    BlockCompiler& operator=(const BlockCompiler&) = delete;

    // Compile le bloc qui commence à `key` (bit 0 : en Thumb) pour qu'il soit rangé
    // au mot `origin`. Rend faux si ce code peut changer : il s'interprète.
    [[nodiscard]] bool compile(std::uint32_t key, std::size_t origin);
    [[nodiscard]] const std::vector<std::uint32_t>& code() const noexcept { return code_.code(); }
    [[nodiscard]] const std::vector<Link>& links() const noexcept { return links_; }

private:
    using Place = Assembler::Place;
    enum class Done : std::uint8_t { next, left, unsupported };

    struct Exit {
        enum class Kind : std::uint8_t { link, indirect, interpret };
        Kind kind;
        std::uint32_t executed;  // instructions du bloc passées à cette sortie
        std::uint32_t target;
        FloatCache::Pending floats;
        std::vector<Place> from;
    };
    // Second opérande d'un calcul : un registre, éventuellement décalé.
    struct Shifted {
        Host reg;
        Shift shift{Shift::lsl};
        unsigned amount{};
    };
    // Décalage d'un accès : une constante, ou un registre.
    struct Offset {
        bool constant;
        std::uint32_t value;
        Shifted shifted;
    };

    // Lecture du programme (block_compiler.cpp).
    [[nodiscard]] bool scan(std::uint32_t key);
    void find_live_flags() noexcept;
    // Déroulé d'un bloc.
    [[nodiscard]] bool translate_all();
    void open_region(const Instruction& instruction);
    void close_region();
    [[nodiscard]] Done translate(const Instruction& instruction);
    [[nodiscard]] Done translate_arm(const Instruction& instruction);
    [[nodiscard]] Done translate_branch(const Instruction& instruction);
    // Sorties.
    void leave(Exit::Kind kind, std::uint32_t target);
    void leave_when(Place jump) { cold_exit().from.push_back(jump); }
    [[nodiscard]] Exit& cold_exit();
    void emit_exit(const Exit& exit);
    void jump_out(std::size_t stub);
    [[nodiscard]] Done branch_to(Host value, bool exchange, bool thumb);

    // Calculs (compile_alu.cpp).
    [[nodiscard]] Done translate_data(const Instruction& instruction, arm::ArmOp operation);
    void logical(const Instruction& instruction, arm::ArmOp operation);
    void logical_result(const Instruction& instruction, arm::ArmOp operation, Host destination, bool with_flags);
    void merge_flags(Host result, std::uint32_t kept, bool new_carry);
    void arithmetic(const Instruction& instruction, arm::ArmOp operation, Host destination, bool with_flags);
    [[nodiscard]] bool arithmetic_value(std::uint32_t code, Host destination, Host left, std::uint32_t value, bool with_flags);
    [[nodiscard]] Shifted operand(const Instruction& instruction, arm::ArmOp operation);
    [[nodiscard]] Shifted immediate_shift(Host reg, std::uint32_t type, std::uint32_t amount);
    [[nodiscard]] Host shift_by_register(std::uint32_t opcode, bool carry);
    void shifted_out(std::uint32_t opcode, arm::ArmOp operation);
    [[nodiscard]] Host plain(const Shifted& shifted, Host temporary);
    [[nodiscard]] Host source(const Instruction& instruction, unsigned index, Host temporary);

    // Produits et médias (compile_media.cpp).
    [[nodiscard]] Done translate_media(const Instruction& instruction, arm::ArmOp operation);
    [[nodiscard]] Done multiply(const Instruction& instruction);
    [[nodiscard]] Done multiply_long(const Instruction& instruction);
    [[nodiscard]] Done signed_multiply(const Instruction& instruction);
    [[nodiscard]] Done high_multiply(const Instruction& instruction);
    [[nodiscard]] Done dual_multiply(const Instruction& instruction);
    [[nodiscard]] Done extend(const Instruction& instruction);
    [[nodiscard]] Done pack(const Instruction& instruction);
    [[nodiscard]] Done reverse(const Instruction& instruction);
    [[nodiscard]] Done saturate(const Instruction& instruction);
    void half(Host destination, Host value, bool top);
    void mark_if_overflowed(Host wide);

    // Mémoire (compile_memory.cpp).
    [[nodiscard]] Done translate_memory(const Instruction& instruction, arm::ArmOp operation);
    [[nodiscard]] Done single_transfer(const Instruction& instruction, arm::ArmOp operation);
    [[nodiscard]] Done halfword_transfer(const Instruction& instruction);
    [[nodiscard]] Done block_transfer(const Instruction& instruction);
    [[nodiscard]] Done exclusive(const Instruction& instruction);
    // Vrai si le mot, qui ne peut pas changer, a été lu dès la compilation.
    [[nodiscard]] bool read_constant(std::uint32_t address, unsigned rd);
    // Adresse de l'accès. La base avancée, si l'instruction l'écrit, est dans
    // host::target.
    [[nodiscard]] Host address_of(const Instruction& instruction, const Offset& offset);
    void displace(Host destination, Host base, std::uint32_t amount, bool up);
    // Place de l'accès : host::scratch, la page de l'hôte, et host::scratch2, le
    // décalage dans la page. Sort du bloc si l'interpréteur doit le faire.
    void find_page(Host address, Host table, std::uint32_t align);
    // La même chose pour `words` mots de suite, dont le premier est à host::scratch.
    void find_words(Host address, Host table, unsigned words);

    // Unité flottante (compile_float.cpp).
    [[nodiscard]] Done translate_float(const Instruction& instruction);
    [[nodiscard]] Done float_compute(std::uint32_t opcode);
    void float_arithmetic(std::uint32_t operation, Host destination, Host previous, Host left, Host right, bool wide);
    [[nodiscard]] Done float_extension(std::uint32_t opcode);
    void float_compare(std::uint32_t opcode);
    void float_status();
    [[nodiscard]] Done float_move(std::uint32_t opcode);
    [[nodiscard]] Done float_move_pair(std::uint32_t opcode);
    [[nodiscard]] Done float_transfer(std::uint32_t opcode);
    void load_words(unsigned first, unsigned count);
    void store_words(unsigned first, unsigned count);
    // Un registre du programme, simple ou double ; un double passe par la mémoire.
    [[nodiscard]] Host read_float(unsigned index, bool wide, Host temporary);
    [[nodiscard]] Host float_destination(unsigned index, bool wide);
    void finish_float(unsigned index, bool wide);

    [[nodiscard]] static bool is_float(const Instruction& instruction) noexcept;
    [[nodiscard]] bool live(std::uint32_t flags) const noexcept { return (current_->live & flags) != 0; }

    const ProcessMemory& memory_;
    const Layout& layout_;
    const Stubs& stubs_;
    Assembler code_;
    FloatCache floats_;
    std::vector<Instruction> block_;
    std::vector<Exit> exits_;
    std::vector<Link> links_;
    const Instruction* current_{};
    std::size_t origin_{};
    std::uint32_t executed_{};     // instructions avant celle en cours
    std::uint32_t total_{};        // et dans tout le bloc, une fois connu
    bool in_region_{};             // sous la condition de l'instruction en cours
    Place region_{};               // saut qui passe par-dessus
    bool has_cold_exit_{};         // l'instruction en cours a déjà sa sortie
    bool status_moved_{};          // la comparaison a déjà fait le FMSTAT qui la suit
};

} // namespace ravenemu::n3ds::recompiler
