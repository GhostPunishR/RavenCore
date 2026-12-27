#pragma once

#include "cpu/exceptions.hpp"
#include "cpu/float_unit.hpp"
#include "cpu/instruction_index.hpp"
#include "cpu/system_control.hpp"
#include "machine/scheduler.hpp"
#include "memory/bus.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

// Le VR4300 : processeur MIPS III de 64 bits, interprété instruction par
// instruction. Ses caches ne sont pas émulés : la mémoire est toujours à jour.
//
// Une instruction qui échoue (adresse, débordement, coprocesseur éteint) entre
// dans son exception et s'arrête là : les fonctions d'accès rendent faux, et
// l'appelant n'écrit alors aucun registre.
namespace ravenemu::n64 {

class Cpu {
public:
    Cpu(Bus& bus, InterruptPins& pins, Scheduler& scheduler) noexcept
        : bus_(bus), rdram_(bus.rdram()), scheduler_(scheduler), system_(pins, scheduler) {}

    [[nodiscard]] std::uint64_t reg(unsigned index) const noexcept { return registers_[index]; }
    void set_reg(unsigned index, std::uint64_t value) noexcept {
        if (index != 0) registers_[index] = value;
    }
    [[nodiscard]] std::uint64_t program_counter() const noexcept { return pc_; }
    void jump(std::uint64_t address) noexcept {
        pc_ = address;
        next_pc_ = address + 4U;
        delay_slot_ = false;
    }
    [[nodiscard]] SystemControl& system() noexcept { return system_; }
    [[nodiscard]] FloatUnit& floats() noexcept { return floats_; }

    // Exécute jusqu'à la prochaine date de l'ordonnanceur.
    void run() noexcept;
    void step() noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(system_, floats_, registers_, high_, low_, pc_, next_pc_, current_pc_, delay_slot_, current_delay_slot_, linked_, coprocessor2_);
        if constexpr (Archive::loading) pages_ = {};
    }

private:
    enum class Access : std::uint8_t { load, store, fetch };

    // Traductions récentes d'adresses passées par le TLB, par pages de 4 Kio.
    struct CachedPage {
        std::uint64_t page = ~std::uint64_t{0};
        std::uint32_t physical = 0;
        std::uint32_t version = 0;
        bool writable = false;
    };

    // Champs d'une instruction.
    [[nodiscard]] static constexpr unsigned rs(std::uint32_t op) noexcept { return (op >> 21U) & 31U; }
    [[nodiscard]] static constexpr unsigned rt(std::uint32_t op) noexcept { return (op >> 16U) & 31U; }
    [[nodiscard]] static constexpr unsigned rd(std::uint32_t op) noexcept { return (op >> 11U) & 31U; }
    [[nodiscard]] static constexpr unsigned shift(std::uint32_t op) noexcept { return (op >> 6U) & 31U; }
    [[nodiscard]] static constexpr std::uint64_t immediate(std::uint32_t op) noexcept {
        return static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int16_t>(op)));
    }
    [[nodiscard]] static constexpr std::uint64_t extend(std::uint32_t value) noexcept {
        return static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(value)));
    }

    // cpu.cpp : exceptions et adresses ; interpreter.cpp : lecture et décodage
    void raise(Exception code, unsigned coprocessor = 0, bool refill = false) noexcept;
    void raise_address(Exception code, std::uint64_t address, bool translation, bool refill) noexcept;
    [[nodiscard]] bool translate(std::uint64_t address, Access access, std::uint32_t& physical) noexcept;
    [[nodiscard]] bool translate_slow(std::uint64_t address, Access access, std::uint32_t& physical) noexcept;
    [[nodiscard]] bool translate_mapped(std::uint64_t address, Access access, std::uint32_t& physical) noexcept;
    [[nodiscard]] bool find_recent_page(std::uint64_t address, bool writing, std::uint32_t& physical) const noexcept;
    [[nodiscard]] bool fetch(std::uint32_t& instruction) noexcept;

    template <class T>
    [[nodiscard]] bool load(std::uint64_t address, T& value) noexcept;
    template <class T>
    [[nodiscard]] bool store(std::uint64_t address, std::uint64_t value) noexcept;

    // instructions.hpp : une fonction par instruction
    using Instruction = void (*)(Cpu&, std::uint32_t) noexcept;
    template <std::size_t... index>
    [[nodiscard]] static constexpr std::array<Instruction, instruction_count> make_instructions(std::index_sequence<index...>) noexcept;
    void execute(std::uint32_t op) noexcept;
    template <unsigned index>
    void instruction(std::uint32_t op) noexcept;
    template <unsigned index>
    void compute(std::uint32_t op) noexcept;
    template <unsigned index>
    void take_branch(std::uint32_t op) noexcept;
    template <unsigned index>
    void access_memory(std::uint32_t op) noexcept;
    template <unsigned index>
    [[nodiscard]] std::uint64_t value_to_store(std::uint32_t op) const noexcept;
    template <unsigned index, class T>
    void receive(std::uint32_t op, T value) noexcept;
    template <unsigned index>
    [[nodiscard]] bool execute_float(std::uint32_t op) noexcept;
    template <unsigned index>
    void execute_other(std::uint32_t op) noexcept;

    // quick_run.cpp : les mêmes instructions, quand elles ne peuvent pas échouer
    enum class Outcome : std::uint8_t {
        done,
        branched, // `pc_`, `next_pc_` et `delay_slot_` disent la suite
        raised,   // une exception flottante
        refused   // rien n'est fait : à step() de l'exécuter
    };
    using QuickInstruction = Outcome (*)(Cpu&, std::uint32_t, std::uint64_t) noexcept;
    template <unsigned first, std::size_t... offset>
    [[nodiscard]] static constexpr std::array<QuickInstruction, sizeof...(offset)> make_quick_group(std::index_sequence<offset...>) noexcept;
    template <std::size_t... code>
    [[nodiscard]] static constexpr std::array<QuickInstruction, 64> make_quick_codes(std::index_sequence<code...>) noexcept;
    template <unsigned code>
    [[nodiscard]] static Outcome quick_code(Cpu& cpu, std::uint32_t op, std::uint64_t pc) noexcept;
    template <unsigned index>
    [[nodiscard]] Outcome quick_instruction(std::uint32_t op, std::uint64_t pc) noexcept;
    [[nodiscard]] bool reaches_memory(std::uint64_t address, unsigned size, bool writing, std::uint32_t& physical) const noexcept;
    template <unsigned index>
    [[nodiscard]] bool leads_to_itself(std::uint32_t op, std::uint64_t pc) const noexcept;
    [[nodiscard]] bool run_quickly() noexcept;

    // branches
    void branch(std::uint32_t op, bool taken) noexcept;
    void branch_likely(std::uint32_t op, bool taken) noexcept;
    void jump_to(std::uint64_t target) noexcept;
    void skip_waiting_loop() noexcept;

    // integer_unit.cpp
    void add_checked(unsigned target, std::uint64_t a, std::uint64_t b) noexcept;
    void subtract_checked(unsigned target, std::uint64_t a, std::uint64_t b) noexcept;
    void add_checked_wide(unsigned target, std::uint64_t a, std::uint64_t b) noexcept;
    void subtract_checked_wide(unsigned target, std::uint64_t a, std::uint64_t b) noexcept;
    void multiply(std::uint32_t op) noexcept;
    void multiply_wide(std::uint32_t op) noexcept;
    void divide(std::uint32_t op) noexcept;
    void divide_wide(std::uint32_t op) noexcept;
    void trap_if(bool condition) noexcept {
        if (condition) raise(Exception::trap);
    }

    // memory_unit.cpp, et instructions.hpp pour les modèles
    void load_word_part(std::uint32_t op, bool left) noexcept;
    void load_double_part(std::uint32_t op, bool left) noexcept;
    void store_word_part(std::uint32_t op, bool left) noexcept;
    void store_double_part(std::uint32_t op, bool left) noexcept;
    template <class T>
    void load_linked(std::uint32_t op) noexcept;
    template <class T>
    void store_conditional(std::uint32_t op) noexcept;
    void cache_operation(std::uint32_t op) noexcept;

    // coprocessors.cpp
    void execute_system(std::uint32_t op) noexcept;
    void execute_unused_coprocessor(std::uint32_t op) noexcept;
    void write_system(unsigned index, std::uint64_t value) noexcept;
    [[nodiscard]] bool require_coprocessor(unsigned number) noexcept;

    Bus& bus_;
    Rdram& rdram_;
    Scheduler& scheduler_;
    SystemControl system_;
    FloatUnit floats_;

    std::array<std::uint64_t, 32> registers_{};
    std::uint64_t high_ = 0;
    std::uint64_t low_ = 0;
    std::uint64_t pc_ = 0;      // instruction à exécuter
    std::uint64_t next_pc_ = 4; // et celle qui suivra
    std::uint64_t current_pc_ = 0;
    bool delay_slot_ = false;         // `pc_` suit un branchement
    bool current_delay_slot_ = false; // l'instruction en cours suit un branchement
    bool linked_ = false;             // LL sans ERET depuis
    std::uint64_t coprocessor2_ = 0;  // le registre unique du coprocesseur 2, absent
    std::array<CachedPage, 256> pages_{};
};

} // namespace ravenemu::n64
