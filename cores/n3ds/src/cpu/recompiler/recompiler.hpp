#pragma once

#include "cpu/recompiler/block_compiler.hpp"
#include "cpu/recompiler/code_memory.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

// Garde les blocs compilés et les enchaîne : un bloc saute directement au suivant
// dès qu'il existe. Les deux processeurs émulés partagent les mêmes, car leur état
// n'y figure que par un pointeur.
namespace ravenemu::n3ds::recompiler {

class Recompiler {
public:
    enum class Reason : std::uint32_t {
        lookup,          // interne : bloc à trouver
        interpret_one,   // l'instruction à `target` revient à l'interpréteur
        interpret_rest,  // et ici toute la fin de la tranche : elle ne contient pas le
                         // bloc entier, ou ce code peut changer et ne se recompile pas
    };
    struct Stop {
        std::uint32_t target;     // prochaine instruction ; bit 0 : en Thumb
        std::uint32_t remaining;  // instructions que la tranche peut encore exécuter
        Reason reason;
    };

    static constexpr std::size_t largest_block = 4096;  // mots, plus que n'en prend aucun bloc

    // Rien si cet hôte ne peut pas exécuter le code produit.
    [[nodiscard]] static std::unique_ptr<Recompiler> create(const ProcessMemory& memory, const Layout& layout);
    Recompiler(const ProcessMemory& memory, const Layout& layout);

    // Exécute des blocs à partir de `target`. `state` : les registres du programme.
    Stop run(void* state, std::uint32_t target, std::uint32_t remaining);
    // Un bloc commence à cette adresse.
    [[nodiscard]] bool knows(std::uint32_t target) const { return version_ == code_version() && places_.contains(target); }

private:
    static constexpr std::size_t memory_words = std::size_t{8} << 20U;  // 32 Mio
    static constexpr std::uint32_t no_block = 0xffff'fffeU;

    // Blocs déjà rencontrés, que les sauts calculés cherchent eux-mêmes.
    struct Entry {
        std::uint64_t key{no_block};
        const std::uint32_t* code{};
    };
    static constexpr std::size_t entry_count = 4096;

    struct Result {
        std::uint64_t target;
        std::uint64_t rest;  // le compte de la tranche, puis la raison
    };
    using Enter = Result (*)(void* state, const void* reads, const void* writes, const void* entries, const void* code,
                             std::uint64_t remaining);

    [[nodiscard]] std::uint32_t code_version() const noexcept;
    void write_stubs();
    [[nodiscard]] std::size_t emit_entry(Assembler& code) const;
    void emit_departure(Assembler& code) const;
    void reset();
    [[nodiscard]] const std::uint32_t* find(std::uint32_t target);
    [[nodiscard]] const std::uint32_t* compile(std::uint32_t target);

    const ProcessMemory& memory_;
    Layout layout_;
    CodeMemory code_;
    Stubs stubs_{};
    BlockCompiler compiler_;
    std::array<Entry, entry_count> entries_{};
    std::unordered_map<std::uint32_t, std::size_t> places_;               // début de chaque bloc
    std::unordered_map<std::uint32_t, std::vector<std::size_t>> waiting_;  // sauts vers un bloc à venir
    std::size_t first_free_{};  // après les sorties communes
    std::size_t next_{};
    std::uint32_t version_{};
    bool broken_{};  // le système a refusé d'écrire le code
};

} // namespace ravenemu::n3ds::recompiler
