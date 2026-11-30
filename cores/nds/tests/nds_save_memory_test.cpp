#include "cartridge/save_memory.hpp"

#include "check.hpp"

#include <cstdint>
#include <initializer_list>
#include <vector>

// Puce de sauvegarde de la cartouche, prise seule ; valeurs attendues d'après GBATEK.
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;

// Puce de sauvegarde, d'après GBATEK (« DS Cartridge Backup », « DS Firmware
// Serial Flash Memory ») : une commande par sélection de la puce.
void save_memory_test() {
    SaveMemory chip;
    const auto command = [&](std::initializer_list<std::uint8_t> bytes) {
        std::vector<std::uint8_t> replies;
        for (const auto byte : bytes) replies.push_back(chip.transfer(byte));
        chip.deselect();
        return replies;
    };
    check(command({0x05, 0x00}) == std::vector<std::uint8_t>{0xff, 0xff}, "pas de puce : 0xFF");
    // EEPROM de 0,5 Kio : adresse d'un octet, 0Ah/0Bh pour 100h-1FFh.
    chip.set_type(SaveType::eeprom_512);
    check(command({0x05, 0})[1] == 0xf0, "EEPROM de 0,5 Kio : état F0h");
    command({0x02, 0x10, 'A', 'B'});
    check(command({0x03, 0x10, 0})[2] == 0xff, "écriture sans WREN : ignorée");
    command({0x06});
    check(command({0x05, 0})[1] == 0xf2, "WREN : WEL levé");
    command({0x02, 0x10, 'A', 'B'});
    check(command({0x05, 0})[1] == 0xf0 && command({0x03, 0x10, 0, 0}) == std::vector<std::uint8_t>{0xff, 0xff, 'A', 'B'},
          "écriture puis lecture ; WEL retombé en fin d'écriture");
    command({0x06});
    command({0x0a, 0x05, 'H'});
    check(chip.data()[0x105] == 'H' && command({0x0b, 0x05, 0})[2] == 'H', "WRHI et RDHI : 100h-1FFh");
    command({0x06});
    command({0x02, 0x0e, 1, 2, 3, 4});
    check(chip.data()[0x0e] == 1 && chip.data()[0x0f] == 2 && chip.data()[0x00] == 3 && chip.data()[0x01] == 4,
          "écriture bouclée dans la page de 16 octets");
    // EEPROM de 8 Kio : adresse de 2 octets, protection par WP.
    chip.set_type(SaveType::eeprom_8k);
    command({0x06});
    command({0x02, 0x12, 0x34, 0x5a});
    check(chip.data()[0x1234] == 0x5a && chip.dirty() && command({0x03, 0x12, 0x34, 0})[3] == 0x5a,
          "EEPROM de 8 Kio : adresse de 2 octets ; écriture signalée à l'hôte");
    command({0x06});
    command({0x01, 0x0c});  // WRSR : toute la mémoire protégée
    command({0x06});
    command({0x02, 0x00, 0x00, 0x77});
    check(command({0x05, 0})[1] == 0x0c && chip.data()[0] == 0xff, "WP = 3 : écriture refusée, WEL retombé");
    // Flash de 256 Kio : RDID, PW, PP, PE, SE, FAST.
    chip.set_type(SaveType::flash_256k);
    check(command({0x9f, 0, 0, 0}) == std::vector<std::uint8_t>{0xff, 0x20, 0x40, 0x12}, "Flash : identifiant JEDEC");
    command({0x06});
    command({0x0a, 0x01, 0x02, 0x03, 0xf0});
    command({0x06});
    command({0x02, 0x01, 0x02, 0x03, 0x3c});
    check(chip.data()[0x10203] == 0x30, "PW écrit, PP ne fait que passer des bits à 0");
    check(command({0x0b, 0x01, 0x02, 0x03, 0x00, 0x00})[5] == 0x30, "FAST : un octet muet après l'adresse");
    command({0x06});
    command({0xdb, 0x01, 0x02, 0x80});
    check(chip.data()[0x10203] == 0xff, "PE : page de 0x100 octets effacée");
    command({0x06});
    command({0x02, 0x00, 0x00, 0x00, 0x00});
    command({0x06});
    command({0xd8, 0x00, 0x80, 0x00});
    check(chip.data()[0] == 0xff, "SE : secteur de 0x10000 octets effacé");
    command({0xb9});
    check(command({0x9f, 0})[1] == 0xff, "DP : la puce n'écoute plus");
    command({0xab});
    check(command({0x9f, 0})[1] == 0x20, "RDP : la puce répond de nouveau");
    // Type déduit de la taille d'un fichier.
    SaveMemory loaded;
    check(loaded.load(std::vector<std::uint8_t>(64 * 1024, 0x11)) && loaded.type() == SaveType::eeprom_64k &&
              !loaded.load(std::vector<std::uint8_t>(100)),
          "fichier de 64 Kio : EEPROM de 64 Kio ; taille inconnue refusée");
}

// Détection du type de la puce de sauvegarde, d'après GBATEK (« Detection (in
// emulators) ») : commande et adresse viennent d'une instruction, les données
// d'une autre.
void save_detection_test() {
    constexpr std::uint32_t command_instruction = 0x0380'0670U;
    constexpr std::uint32_t data_instruction = 0x0380'06b4U;
    SaveMemory chip;
    const auto command = [&](std::initializer_list<std::uint8_t> head, std::initializer_list<std::uint8_t> data) {
        std::vector<std::uint8_t> replies;
        for (const auto byte : head) replies.push_back(chip.transfer(byte, command_instruction));
        for (const auto byte : data) replies.push_back(chip.transfer(byte, data_instruction));
        chip.deselect();
        return replies;
    };
    chip.set_type(SaveType::automatic);
    check(command({0x05}, {0})[1] == 0x00 && chip.type() == SaveType::automatic, "RDSR avant détection : 00h");
    command({0x03, 0x00, 0x00, 0x00, 0x00}, {});
    check(chip.type() == SaveType::automatic, "tout depuis la même instruction : type encore inconnu");
    command({0x0b, 0x05}, {0x00});
    check(chip.type() == SaveType::eeprom_512, "1 octet d'adresse : EEPROM de 0,5 Kio");
    chip.set_type(SaveType::automatic);
    command({0x06}, {});
    command({0x02, 0x01, 0x23}, {0x5a});
    check(chip.type() == SaveType::eeprom_64k && chip.data()[0x0123] == 0x5a, "2 octets d'adresse : EEPROM de 64 Kio, écriture rejouée");
    chip.set_type(SaveType::automatic);
    command({0x03, 0x00, 0x00, 0x10}, {0x00});
    check(chip.type() == SaveType::flash_1m, "3 octets, lecture : Flash de 1 Mio en attendant une écriture");
    command({0x06}, {});
    command({0x02, 0x00, 0x00, 0x10}, {0x0f});
    command({0x06}, {});
    command({0x02, 0x00, 0x00, 0x10}, {0xf0});
    check(chip.type() == SaveType::eeprom_128k && chip.data()[0x10] == 0xf0, "puis WR : EEPROM de 128 Kio, qui écrit sans effacer");
    chip.set_type(SaveType::automatic);
    command({0x03, 0x00, 0x00, 0x10}, {0x00});
    command({0x06}, {});
    command({0x0a, 0x00, 0x00, 0x10}, {0x3c});
    check(chip.type() == SaveType::flash_1m && chip.data()[0x10] == 0x3c, "puis PW : la Flash se confirme");
    chip.set_type(SaveType::automatic);
    command({0x06}, {});
    command({0xd8, 0x01, 0x00, 0x00}, {});
    check(chip.type() == SaveType::flash_1m, "effacement sans données : décidé en fin de commande, Flash");
    chip.set_type(SaveType::automatic);
    check(chip.load(std::vector<std::uint8_t>(512 * 1024, 0)) && chip.type() == SaveType::flash_512k,
          "fichier de 512 Kio sur une puce inconnue : Flash de 512 Kio");
}

} // namespace

int main() {
    save_memory_test();
    save_detection_test();
    return 0;
}
