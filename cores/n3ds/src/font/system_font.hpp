#pragma once

#include <cstdint>
#include <span>
#include <vector>

// La police que le système prête aux programmes, au format des consoles (GBATEK,
// « 3DS Files - Video Fonts », et font.h de libctru). Ses caractères sont ceux de
// StrokeFont : rien ne vient de Nintendo.
namespace ravenemu::n3ds {

class SystemFont {
public:
    // La même pour tous, préparée au premier appel.
    [[nodiscard]] static const SystemFont& shared();

    // Octets de sa mémoire partagée : un en-tête de 0x80 octets, puis la police.
    [[nodiscard]] std::uint32_t size() const noexcept { return static_cast<std::uint32_t>(bytes_.size()); }
    // L'écrit pour un programme qui la verra à cette adresse : ses renvois sont des adresses.
    void write(std::span<std::uint8_t> memory, std::uint32_t address) const;

private:
    SystemFont();

    std::vector<std::uint8_t> bytes_;
    std::vector<std::uint32_t> links_;  // places des renvois, comptés depuis le début
};

} // namespace ravenemu::n3ds
