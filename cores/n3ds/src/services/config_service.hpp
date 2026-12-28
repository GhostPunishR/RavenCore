#pragma once

#include "services/service.hpp"

#include <cstdint>
#include <vector>

// « cfg:u », « cfg:s » et « cfg:i », les réglages de la console : langue, pays,
// région, modèle.
namespace ravenemu::n3ds {

// Valeurs de la console.
enum class Language : std::uint8_t {
    japanese = 0,
    english = 1,
    french = 2,
    german = 3,
    italian = 4,
    spanish = 5,
    dutch = 8,
    portuguese = 9,
};
enum class Region : std::uint8_t { japan = 0, america = 1, europe = 2 };

class ConfigService final : public Service {
public:
    ConfigService(Language language, Region region) noexcept : language_(language), region_(region) {}
    void handle(Request& request) override;

private:
    void read_block(Request& request) const;
    // Contenu d'un réglage, vide s'il n'existe pas.
    [[nodiscard]] std::vector<std::uint8_t> block(std::uint32_t id) const;

    Language language_;
    Region region_;
};

} // namespace ravenemu::n3ds
