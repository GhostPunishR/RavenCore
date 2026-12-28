#include "cartridge/code_compression.hpp"
#include "cartridge/exefs.hpp"
#include "cartridge/program.hpp"

#include "check.hpp"
#include "test_files.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>

/** Les fichiers de jeu : .3dsx, NCSD, NCCH, code compressé, fichiers abîmés ou chiffrés. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

template <class Error = FileError>
bool refused(Bytes file) {
    try {
        (void)read_program(FileView{std::move(file)});
    } catch (const Error&) {
        return true;
    }
    return false;
}

std::uint32_t word(const Segment& segment, std::size_t offset) { return little_endian<std::uint32_t>(segment.bytes, offset); }

Homebrew homebrew() {
    Homebrew result;
    // Un mot libre, une adresse absolue vers les données, un décalage vers les constantes.
    result.code = words({0xe320'f000U, 0x0000'2004U, 0x0000'1000U, 0x1000'1000U});
    result.read_only = words({0x0000'0000U});
    result.data = words({1, 2});
    result.bss = 0x1ff8;
    result.relocations[0].absolute = words({0x0001'0001U});  // sauter 1, ajuster 1
    result.relocations[0].relative = words({0x0002'0002U});  // sauter 2, ajuster 2
    result.relocations[1].absolute = words({0x0001'0000U});  // ajuster 1
    result.romfs = words({0x28, 0x1234'5678U});
    return result;
}

void homebrew_test() {
    const auto program = read_program(FileView{make_3dsx(homebrew())});
    check(program.homebrew && program.code.address == 0x0010'0000 && program.code.size == 0x1000, "code");
    check(program.read_only.address == 0x0010'1000 && program.data.address == 0x0010'2000 && program.data.size == 0x2000,
          "constantes, données et BSS sur leurs pages");
    check(program.data.bytes.size() == 8, "la BSS n'est pas dans le fichier");
    check(word(program.code, 0) == 0xe320'f000U && word(program.code, 4) == 0x0010'2004U, "adresse absolue");
    check(word(program.code, 8) == 0x0000'0ff8U && word(program.code, 12) == 0x0000'0ff4U, "adresses relatives, sur 32 et 31 bits");
    check(word(program.read_only, 0) == 0x0010'0000U, "relocation des constantes");
    check(program.romfs.size() == 8 && program.romfs.bytes(4, 4)[0] == 0x78, "RomFS du .3dsx");

    auto wrong = homebrew();
    wrong.relocations[0].absolute = words({0x0004'0001U});
    check(refused(make_3dsx(wrong)), "relocation après la fin du code");
    wrong = homebrew();
    wrong.code[7] = 0x20;  // genre de relocation inconnu
    check(refused(make_3dsx(wrong)), "relocation inconnue");
    auto huge = make_3dsx(homebrew());
    put(huge, 0x10, 0xffff'fff0U);
    check(refused(huge), "code démesuré");
}

Game game() {
    Game result;
    result.code_size = 0x1004;
    result.read_only_size = 0x10;
    result.data_size = 0x20;
    result.bss = 0x1000;
    put(result.code, 0, 0xeaff'fffeU);
    put(result.code, 0x2000, 0xcafe);
    put(result.code, 0x3000 + 0x1c, 0xbeef);
    result.files = words({0x28, 0xabcd});
    return result;
}

void game_test() {
    for (const bool cartridge : {false, true}) {
        const auto content = make_ncch(game());
        const auto program = read_program(FileView{cartridge ? make_ncsd(content) : content});
        check(program.title == "RAVEN" && program.id == game_id && !program.homebrew, "identité du jeu");
        check(program.code.size == 0x2000 && program.code.bytes.size() == 0x1004 && word(program.code, 0) == 0xeaff'fffeU, "code");
        check(program.read_only.address == 0x0010'2000 && word(program.read_only, 0) == 0xcafe, "constantes");
        check(program.data.address == 0x0010'3000 && program.data.size == 0x2000 && word(program.data, 0x1c) == 0xbeef, "données et BSS");
        check(program.stack_size == 0x4000 && program.application_memory == 96U << 20U && program.priority == 0x18, "réglages");
        check(program.romfs.size() == 8 && program.romfs.bytes(4, 2)[1] == 0xab, "le RomFS commence à ses fichiers");
        check(!program.old_linear_memory, "mémoire linéaire récente par défaut");
    }
    for (const std::uint32_t version : {0x022bU, 0x022cU}) {
        auto file = make_ncch(game());
        put(file, 0x574, 0xfc00'0000U | version);  // descripteur « version du noyau »
        check(read_program(FileView{file}).old_linear_memory == (version == 0x022bU), "place de la mémoire linéaire");
    }
}

// L'empreinte qui réserve un état instantané à son programme.
void fingerprint_test() {
    const auto of = [](const Homebrew& homebrew) { return read_program(FileView{make_3dsx(homebrew)}).fingerprint; };
    const auto original = of(homebrew());
    check(original == of(homebrew()) && original != std::array<std::uint8_t, 32>{}, "toujours la même");
    auto other = homebrew();
    other.code[0] ^= 1U;
    check(of(other) != original, "autre code");
    other = homebrew();
    other.bss += 0x1000;
    check(of(other) != original, "autre taille");
    other = homebrew();
    other.romfs[4] ^= 1U;
    check(of(other) != original, "mêmes instructions, autres fichiers");
}

void encrypted_test() {
    // Un identifiant de titre différent : l'en-tête étendu est chiffré.
    auto file = make_ncch(game());
    put(file, 0x400, 0x1122'3344U);
    check(refused<EncryptedFileError>(file), "en-tête étendu chiffré");
    put(file, 0x18f, 4, 1);
    check(!refused(file), "« pas de chiffrement » : l'en-tête fait foi");
    file = make_ncch(game());
    put(file, 0xa03, 0xf3, 1);
    check(refused<EncryptedFileError>(file), "ExeFS chiffré");
    file = make_ncch(game());
    put(file, little_endian<std::uint32_t>(file, 0x1b0) * 0x200U, 0x9999'9999U);
    check(refused<EncryptedFileError>(file), "RomFS chiffré");
}

void compression_test() {
    // De la fin vers le début : quatre octets recopiés, puis deux copies de 18
    // octets prises 4 octets plus loin. Les deux premiers octets restent tels quels.
    Bytes packed{0xaa, 0xbb};
    const Bytes stream{1U, 0xf0U, 1U, 0xf0U, 'A', 'B', 'C', 'D', 0x0cU};
    put(packed, 2, std::span{stream});
    const auto compressed = static_cast<std::uint32_t>(stream.size() + 9);
    packed.push_back(0xff);  // remplissage
    put(packed, packed.size(), 9U << 24U | compressed);
    put(packed, packed.size(), 42U - static_cast<std::uint32_t>(packed.size()) - 4U);
    const auto code = decompress_code(packed, 0x1000);
    bool repeated = code.size() == 42 && code[0] == 0xaa && code[1] == 0xbb;
    for (std::size_t index = 0; index < 40 && repeated; ++index) repeated = code[2 + index] == "ABCD"[index % 4];
    check(repeated, "code décompressé");

    const auto fails = [](Bytes bytes, std::size_t limit = 0x1000) {
        try {
            (void)decompress_code(std::move(bytes), limit);
        } catch (const FileError&) {
            return true;
        }
        return false;
    };
    check(fails(packed, 41) && fails({1, 2, 3}), "trop grand, trop court");
    for (std::size_t index = 2; index < packed.size(); ++index) {
        // Abîmé : refusé, ou décompressé dans ses bornes (ASan le vérifie).
        for (const unsigned change : {0x01U, 0x80U, 0xffU}) {
            auto damaged = packed;
            damaged[index] = static_cast<std::uint8_t>(damaged[index] ^ change);
            (void)fails(damaged);
        }
    }

    auto compressed_game = game();
    compressed_game.code = packed;
    compressed_game.compressed = true;
    compressed_game.code_size = 42;
    compressed_game.read_only_size = compressed_game.data_size = 0;
    const auto program = read_program(FileView{make_ncch(compressed_game)});
    check(program.code.bytes == code, "code compressé d'un jeu");
}

void damaged_test() {
    check(refused({}) && refused(Bytes(0x1000)), "fichier vide ou inconnu");
    for (const auto& file : {make_3dsx(homebrew()), make_ncch(game()), make_ncsd(make_ncch(game()))}) {
        for (std::size_t size = 0; size < file.size(); size += 37) {
            // Tronqué : refusé, ou lu sans sortir du fichier.
            (void)refused(Bytes{file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size)});
        }
    }
    auto file = make_ncch(game());
    for (const auto& [offset, value] : {std::pair{0x210, 0x0010'0001U}, std::pair{0x210, 0x03ff'f000U}, std::pair{0x214, 1U},
                                       std::pair{0x218, 0xffff'ffffU}, std::pair{0x220, 0x0010'0000U}, std::pair{0x23c, 0xffff'f000U},
                                       std::pair{0x1a0, 0xffff'ffffU}, std::pair{0xa0c, 0U}}) {
        auto damaged = file;
        put(damaged, static_cast<std::size_t>(offset), value);
        check(refused(damaged), "champ abîmé accepté");
    }
    put(file, 0x180, 0);
    check(refused(file), "contenu sans programme (manuel)");
}

} // namespace

int main() {
    homebrew_test();
    game_test();
    fingerprint_test();
    encrypted_test();
    compression_test();
    damaged_test();
    return 0;
}
