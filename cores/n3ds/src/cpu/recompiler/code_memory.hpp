#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// Mémoire où le recompilateur range son code. Elle n'est jamais à la fois
// inscriptible et exécutable : `write` ouvre les pages qu'il faut, puis les ferme.
namespace ravenemu::n3ds::recompiler {

class CodeMemory {
public:
    // Vrai si cet hôte peut exécuter le code produit : ARM64, sous Linux, Android ou macOS.
    [[nodiscard]] static bool supported() noexcept;

    // `words` mots, ou rien si le système refuse la mémoire exécutable.
    explicit CodeMemory(std::size_t words) noexcept;
    ~CodeMemory();
    CodeMemory(const CodeMemory&) = delete;
    CodeMemory& operator=(const CodeMemory&) = delete;

    [[nodiscard]] bool ready() const noexcept { return base_ != nullptr; }
    [[nodiscard]] std::size_t size() const noexcept { return words_; }
    [[nodiscard]] const std::uint32_t* at(std::size_t word) const noexcept { return base_ + word; }
    // Rend faux si le système ne rend plus la page inscriptible ou exécutable.
    [[nodiscard]] bool write(std::size_t word, std::span<const std::uint32_t> code) noexcept;

private:
    std::uint32_t* base_{};
    std::size_t words_{};
};

} // namespace ravenemu::n3ds::recompiler
