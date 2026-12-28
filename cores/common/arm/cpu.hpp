#pragma once

#include "arm/registers.hpp"

#include <array>
#include <bit>
#include <concepts>
#include <cstdint>
#include <optional>

// Interpréteur ARM commun aux cœurs RavenCore : ARMv4T (ARM7TDMI), ARMv5TE
// (ARM946E-S) et ARMv6K (ARM11 MPCore), en ARM comme en Thumb. Écrit pour
// RavenCore d'après GBATEK (« ARM CPU Reference », « THUMB Instruction Set ») et,
// pour l'ARMv6K, le manuel de référence de l'architecture ARM (DDI 0100I) ; aucun
// code d'un autre émulateur.
//
// Le CPU ne connaît que son bus : lectures du code et des données, cycles
// internes, coprocesseurs et appels au BIOS. Le bus compte lui-même le coût
// de chaque accès ; le CPU lui signale les cycles internes (I) de GBATEK.
// Les cycles propres à l'ARM9 (recouvrement des accès, verrous du pipeline)
// restent à mesurer : ses instructions comptent pour l'instant ceux de l'ARM7.
//
// Le décodage est fait à la compilation : une table donne la fonction de chaque
// instruction, écrite une fois en patron et instanciée pour les bits qui la
// choisissent (`Bits` : l'instruction réduite à ces bits, les autres à 0).
namespace ravenemu::arm {

namespace detail {

constexpr std::uint32_t sign_extend(std::uint32_t value, unsigned bits) noexcept {
    const auto shift = 32U - bits;
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(value << shift) >> shift);
}

// Conditions des bits 31-28 (GBATEK, « ARM CPU Flags & Condition Field »).
constexpr bool condition_holds(std::uint32_t code, bool n, bool z, bool c, bool v) noexcept {
    switch (code & 15U) {
    case 0: return z;
    case 1: return !z;
    case 2: return c;
    case 3: return !c;
    case 4: return n;
    case 5: return !n;
    case 6: return v;
    case 7: return !v;
    case 8: return c && !z;
    case 9: return !c || z;
    case 10: return n == v;
    case 11: return n != v;
    case 12: return !z && n == v;
    case 13: return z || n != v;
    case 14: return true;
    default: return false;  // NV : réservé à l'ARMv5 (instructions inconditionnelles)
    }
}

// Pour chaque condition, un bit par valeur de NZCV où elle est vraie.
inline constexpr auto condition_table = [] {
    std::array<std::uint16_t, 16> table{};
    for (std::uint32_t code = 0; code < 16; ++code)
        for (std::uint32_t flags = 0; flags < 16; ++flags)
            if (condition_holds(code, (flags & 8U) != 0, (flags & 4U) != 0, (flags & 2U) != 0, (flags & 1U) != 0))
                table[code] = static_cast<std::uint16_t>(table[code] | (1U << flags));
    return table;
}();

} // namespace detail

// L'ARMv6K ne sert ici qu'à des programmes en mode utilisateur : le système de la
// 3DS est pris par l'hôte. Ni RFE, ni SRS, ni données gros-boutistes (SETEND BE).
enum class Architecture { armv4t, armv5te, armv6k };
enum class ArmOp : std::uint8_t;  // arm_decoder.hpp

// Accès MRC ou MCR à un coprocesseur : MCR/MRC Pn,opcode1,Rd,Cn,Cm,opcode2.
struct CoprocessorAccess {
    unsigned coprocessor{};
    unsigned opcode1{};
    unsigned crn{};
    unsigned crm{};
    unsigned opcode2{};
};

// Contrat du bus. Les adresses des lectures et écritures de 16 et 32 bits
// arrivent déjà alignées ; le CPU fait lui-même les rotations de GBATEK. Seul
// l'ARMv6K, qui sait lire et écrire partout, les donne telles quelles pour LDR,
// STR, LDRH, LDRSH et STRH.
// `coprocessor_read` rend std::nullopt et `coprocessor_write` false pour un
// coprocesseur absent : le CPU lève alors l'exception d'instruction indéfinie.
// `software_interrupt` rend true quand l'hôte a exécuté lui-même la fonction
// du BIOS (BIOS HLE) ; sinon le CPU saute au vecteur SWI.
// `refill` compte le rechargement du pipeline après un saut ou une exception :
// les deux lectures de code (N puis S) à la cible, que GBATEK ajoute à la
// lecture de l'instruction elle-même (B : 2S + 1N).
// `end_slice` arrête `Cpu::run` après l'instruction en cours.
// Facultatifs, pour l'ARMv6K : `float_instruction(regs, opcode)` exécute une
// instruction de la VFP et rend false si elle n'existe pas ; et
// `undefined_instruction(address)` rend true si l'hôte traite lui-même
// l'instruction indéfinie ou le point d'arrêt rencontré à cette adresse.
template <typename B>
concept Bus = requires(B& bus, std::uint32_t address, std::uint32_t value, int cycles, CoprocessorAccess access,
                       bool thumb) {
    { bus.code16(address) } -> std::convertible_to<std::uint32_t>;
    { bus.code32(address) } -> std::convertible_to<std::uint32_t>;
    { bus.read8(address) } -> std::convertible_to<std::uint32_t>;
    { bus.read16(address) } -> std::convertible_to<std::uint32_t>;
    { bus.read32(address) } -> std::convertible_to<std::uint32_t>;
    bus.write8(address, value);
    bus.write16(address, value);
    bus.write32(address, value);
    bus.internal(cycles);
    { bus.coprocessor_read(access) } -> std::same_as<std::optional<std::uint32_t>>;
    { bus.coprocessor_write(access, value) } -> std::same_as<bool>;
    { bus.software_interrupt(value, thumb) } -> std::same_as<bool>;
    bus.refill(address, thumb);
    bus.end_slice();
};

template <Architecture Arch, Bus BusType>
class Cpu {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(regs, vector_base, load_interworking, current_, branch_target_, branched_, irq_line_);
        if constexpr (armv6) archive(regs.ge, exclusive_, exclusive_address_);
    }
    static constexpr bool armv5 = Arch != Architecture::armv4t;  // et au-delà
    static constexpr bool armv6 = Arch == Architecture::armv6k;

    explicit Cpu(BusType& bus) noexcept : bus_(bus) {}

    // Mise sous tension : superviseur, état ARM, IRQ et FIQ masquées, PC au
    // vecteur de reset (GBATEK, « ARM CPU Exceptions »).
    void reset() noexcept {
        regs = Registers{};
        branch_target_ = vector_base;
        irq_line_ = false;
    }

    // Reprend l'exécution à `address`, en Thumb si `thumb` (démarrage direct).
    void jump(std::uint32_t address, bool thumb) noexcept {
        regs.thumb = thumb;
        branch_target_ = address & (thumb ? ~1U : ~3U);
    }

    // Exécute une instruction, ou entre dans le gestionnaire d'IRQ si la ligne
    // est levée et les IRQ permises.
    void step() {
        run(irq_line_, [] { return false; });
    }

    // Exécute des instructions tant que `running()`, au moins une. La ligne IRQ
    // `line` ne se lit qu'ici : quand elle change en route, ou quand les IRQ
    // redeviennent permises (`end_slice`), `running()` doit rendre false, et
    // l'appelant relance.
    template <typename Running>
    void run(bool line, Running running) {
        irq_line_ = line;
        if (line && !regs.irq_disabled) {
            enter_exception(mode::irq, 0x18, branch_target_ + 4, false);
            bus_.refill(branch_target_, false);
            if (!running()) return;
        }
        while (regs.thumb ? run_state<true>(running) : run_state<false>(running)) {}
    }

    // Ligne IRQ du processeur, tenue par le contrôleur d'interruptions.
    void set_irq_line(bool asserted) noexcept { irq_line_ = asserted; }
    [[nodiscard]] bool irq_line() const noexcept { return irq_line_; }

    // Adresse de la prochaine instruction.
    [[nodiscard]] std::uint32_t pc() const noexcept { return branch_target_; }
    // Adresse de l'instruction en cours d'exécution (pendant un accès au bus).
    [[nodiscard]] std::uint32_t instruction_address() const noexcept { return current_; }

    // Pendant un appel de `software_interrupt` : refaire la même instruction
    // ensuite. Un BIOS pris par l'hôte s'en sert pour attendre (IntrWait).
    void repeat_instruction() noexcept { branch(current_); }

    // ARMv6K : oublie la réservation de LDREX (CLREX, changement de fil).
    void clear_exclusive() noexcept { exclusive_ = false; }
    // Où elle est gardée, pour du code recompilé qui la lit et l'écrit sur place.
    [[nodiscard]] const bool* reservation() const noexcept { return &exclusive_; }
    [[nodiscard]] const std::uint32_t* reserved_address() const noexcept { return &exclusive_address_; }

    Registers regs;
    // ARMv5 : 0xFFFF0000 quand CP15 place les vecteurs en haut (bit 13).
    std::uint32_t vector_base{};
    // ARMv5 : LDR, LDM et POP vers PC changent d'état selon le bit 0 de la
    // valeur lue, sauf en mode « pré-ARMv5 » de CP15 (bit 15).
    bool load_interworking{armv5};

private:
    struct Shifted {
        std::uint32_t value;
        bool carry;
    };

    using Handler = void (*)(Cpu&, std::uint32_t);
    template <auto Method>
    static void call(Cpu& cpu, std::uint32_t opcode) {
        (cpu.*Method)(opcode);
    }
    static const std::array<Handler, 4096> arm_handlers;    // par les bits 27-20 et 7-4 (arm_decoder.hpp)
    static const std::array<Handler, 1024> thumb_handlers;  // par les bits 15-6 (thumb_decoder.hpp)

    // Instructions d'un même état, ARM ou Thumb, dont seul un saut fait sortir :
    // rend true s'il faut continuer dans l'autre.
    template <bool Thumb, typename Running>
    bool run_state(Running& running) {
        auto& bus = bus_;
        do {
            const auto address = branch_target_;
            current_ = address;
            branched_ = false;
            // L'adresse de la suivante est posée d'avance : seul un saut la change.
            branch_target_ = address + (Thumb ? 2U : 4U);
            regs.r[15] = address + (Thumb ? 4U : 8U);
            if constexpr (Thumb) {
                const auto opcode = static_cast<std::uint32_t>(bus.code16(address)) & 0xffffU;
                thumb_handlers[opcode >> 6U](*this, opcode);
            } else {
                const auto opcode = static_cast<std::uint32_t>(bus.code32(address));
                const auto code = opcode >> 28U;
                if (code == 14U || condition(code)) arm_handlers[((opcode >> 16U) & 0xff0U) | ((opcode >> 4U) & 15U)](*this, opcode);
                else if (code == 15U) execute_unconditional(opcode);
            }
            if (branched_) {
                bus.refill(branch_target_, regs.thumb);
                if (regs.thumb != Thumb) return running();
            }
        } while (running());
        return false;
    }

    // Condition lue dans une table plutôt que par un aiguillage : sans saut.
    [[nodiscard]] bool condition(std::uint32_t code) const noexcept {
        const auto flags = (regs.n ? 8U : 0U) | (regs.z ? 4U : 0U) | (regs.c ? 2U : 0U) | (regs.v ? 1U : 0U);
        return ((std::uint32_t{detail::condition_table[code]} >> flags) & 1U) != 0;
    }

    // Saut : la prochaine instruction est lue à `target`, aligné selon l'état.
    void branch(std::uint32_t target) noexcept {
        branch_target_ = target & (regs.thumb ? ~1U : ~3U);
        branched_ = true;
    }
    // Saut qui choisit l'état d'après le bit 0 (BX, BLX).
    void branch_exchange(std::uint32_t target) noexcept {
        regs.thumb = (target & 1U) != 0;
        branch(target);
    }
    // PC chargé depuis la mémoire (LDR, LDM, POP).
    void load_pc(std::uint32_t value) noexcept {
        if (armv5 && load_interworking) branch_exchange(value);
        else branch(value);
    }
    void write_register(unsigned index, std::uint32_t value) noexcept {
        if (index == 15) branch(value);
        else regs.r[index] = value;
    }
    void set_nz(std::uint32_t value) noexcept {
        regs.n = (value >> 31U) != 0;
        regs.z = value == 0;
    }

    // CPSR écrit par MSR ou rétabli du SPSR : une IRQ en attente peut devenir
    // permise, et part alors avant l'instruction suivante.
    void write_cpsr(std::uint32_t value, std::uint32_t mask) noexcept {
        regs.set_cpsr(value, mask);
        if (irq_line_ && !regs.irq_disabled) bus_.end_slice();
    }

    void enter_exception(std::uint32_t next_mode, std::uint32_t offset, std::uint32_t return_address,
                         bool disable_fiq) noexcept {
        const auto saved = regs.cpsr();
        regs.switch_mode(next_mode);
        regs.set_spsr(saved, 0xffff'ffffU);
        regs.r[14] = return_address;
        regs.thumb = false;
        regs.irq_disabled = true;
        if (disable_fiq) regs.fiq_disabled = true;
        branch(vector_base + offset);
    }
    [[nodiscard]] bool host_takes_undefined() {
        if constexpr (armv6 && requires { { bus_.undefined_instruction(current_) } -> std::same_as<bool>; })
            return bus_.undefined_instruction(current_);
        else return false;
    }
    void undefined_instruction() {
        if (host_takes_undefined()) return;
        enter_exception(mode::undefined, 0x04, current_ + (regs.thumb ? 2U : 4U), false);
    }
    void breakpoint() {
        if (host_takes_undefined()) return;
        enter_exception(mode::abort, 0x0c, current_ + 4, false);
    }
    void software_interrupt(std::uint32_t comment) {
        if (bus_.software_interrupt(comment, regs.thumb)) return;
        enter_exception(mode::supervisor, 0x08, current_ + (regs.thumb ? 2U : 4U), false);
    }

    // Décalages du second opérande (GBATEK, « Data Processing »).
    template <std::uint32_t Type>
    [[nodiscard]] Shifted shift_by_immediate(std::uint32_t value, std::uint32_t amount) const noexcept;
    template <std::uint32_t Type>
    [[nodiscard]] Shifted shift_by_register(std::uint32_t value, std::uint32_t amount) const noexcept;
    std::uint32_t add_with_flags(std::uint32_t left, std::uint32_t right, bool carry_in, bool set_flags) noexcept;
    static int multiply_cycles(std::uint32_t operand, bool signed_operand) noexcept;

    // ARM
    template <ArmOp Op, std::uint32_t Bits>
    void execute_arm(std::uint32_t opcode);
    void execute_unconditional(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_data(std::uint32_t opcode, Shifted operand);
    template <std::uint32_t Bits>
    void arm_data_immediate(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_data_shift_immediate(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_data_shift_register(std::uint32_t opcode);
    void arm_status_read(std::uint32_t opcode);
    void arm_status_write(std::uint32_t opcode, std::uint32_t value);
    void arm_multiply(std::uint32_t opcode);
    void arm_multiply_long(std::uint32_t opcode);
    void arm_multiply_double_accumulate(std::uint32_t opcode);
    void arm_signed_multiply(std::uint32_t opcode);
    void arm_saturating(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_single_transfer(std::uint32_t opcode, std::uint32_t offset);
    template <std::uint32_t Bits>
    void arm_halfword_transfer(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_doubleword_transfer(std::uint32_t opcode, std::uint32_t address);
    void arm_swap(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_block_transfer(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_block_store(std::uint32_t opcode, std::uint32_t list, std::uint32_t address, std::uint32_t new_base);
    template <std::uint32_t Bits>
    void arm_block_load(std::uint32_t opcode, std::uint32_t list, std::uint32_t address, std::uint32_t new_base);
    template <std::uint32_t Bits>
    void arm_branch(std::uint32_t opcode);
    void arm_coprocessor_register(std::uint32_t opcode);
    bool arm_float(std::uint32_t opcode);

    // ARMv6K (media.hpp, exclusive.hpp)
    template <std::uint32_t Bits>
    void arm_parallel(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_extend(std::uint32_t opcode);
    void arm_pack(std::uint32_t opcode);
    void arm_select(std::uint32_t opcode);
    void arm_saturate(std::uint32_t opcode);
    void arm_reverse(std::uint32_t opcode);
    void arm_dual_multiply(std::uint32_t opcode);
    void arm_high_multiply(std::uint32_t opcode);
    void arm_sum_of_differences(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void arm_exclusive(std::uint32_t opcode);
    [[nodiscard]] bool changes_nothing(std::uint32_t opcode) const noexcept;
    [[nodiscard]] bool changes_nothing_in_thumb(std::uint32_t opcode) const noexcept;
    template <std::uint32_t Bits>
    void thumb_media(std::uint32_t opcode);

    // Suite de mots de LDM, STM, PUSH et POP : un par registre de `list`, du
    // plus petit au plus grand, aux adresses croissantes. `set` reçoit chaque
    // registre et le mot lu, `get` rend le mot à écrire. D'un bloc quand le bus
    // le donne (`read_block`, `write_block`), sinon mot par mot.
    template <typename Set>
    void load_registers(std::uint32_t list, std::uint32_t address, Set&& set);
    template <typename Get>
    void store_registers(std::uint32_t list, std::uint32_t address, Get&& get);

    // Chargements communs à l'ARM et au Thumb, avec les règles d'alignement
    // propres à chaque architecture (GBATEK, « ARM CPU Memory Alignments »).
    [[nodiscard]] static constexpr std::uint32_t transfer_address(std::uint32_t address, std::uint32_t size) noexcept {
        return armv6 ? address : address & ~(size - 1U);
    }
    std::uint32_t load_word(std::uint32_t address);
    std::uint32_t load_halfword(std::uint32_t address);
    std::uint32_t load_signed_halfword(std::uint32_t address);
    std::uint32_t load_signed_byte(std::uint32_t address);

    // Thumb
    template <std::uint32_t Bits>
    void execute_thumb(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_shift_or_add(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_immediate(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_alu(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_high_register(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_load_store(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_load_store_immediate(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_address(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_push_pop(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_multiple(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_branch(std::uint32_t opcode);
    template <std::uint32_t Bits>
    void thumb_long_branch(std::uint32_t opcode);

    BusType& bus_;
    std::uint32_t current_{};        // adresse de l'instruction en cours
    std::uint32_t branch_target_{};  // adresse de la suivante
    bool branched_{};
    bool irq_line_{};
    bool exclusive_{};                 // ARMv6K : réservation de LDREX
    std::uint32_t exclusive_address_{};
};

} // namespace ravenemu::arm

#include "arm/arm_alu.hpp"
#include "arm/arm_multiply.hpp"
#include "arm/arm_memory.hpp"
#include "arm/arm_control.hpp"
#include "arm/media.hpp"
#include "arm/exclusive.hpp"
#include "arm/arm_decoder.hpp"
#include "arm/thumb.hpp"
#include "arm/thumb_decoder.hpp"
