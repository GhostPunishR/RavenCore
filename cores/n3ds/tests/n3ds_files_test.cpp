#include "check.hpp"
#include "service_client.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

/** « fs:USER » : sauvegarde, données supplémentaires et carte SD. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;

constexpr std::uint32_t path_a = buffer + 0x1000;
constexpr std::uint32_t path_b = buffer + 0x2000;
constexpr std::uint32_t data = buffer + 0x4000;
constexpr std::uint32_t ascii = 3, utf16 = 4;

struct Files {
    std::shared_ptr<Storage> storage = std::make_shared<Storage>();
    Client client{[this] {
        Settings settings;
        settings.storage = storage;
        return settings;
    }(), [] {
        auto program = idle_program();
        program.save_size = 0x4000;
        return program;
    }()};
    std::shared_ptr<Service> fs = client.open("fs:USER");
    std::uint32_t archive{};

    std::uint32_t put(std::string_view text, std::uint32_t address = path_a) {
        client.kernel().memory.space().write_bytes(address, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
        client.kernel().memory.space().write(address + static_cast<std::uint32_t>(text.size()), std::uint8_t{0});
        return static_cast<std::uint32_t>(text.size()) + 1U;
    }
    Result open_archive(std::uint32_t id) {
        const auto code = client.send(*fs, 0x80c, {id, 1, 1, 0, path_a});
        if (code == 0) archive = client.word(2);
        return code;
    }
    Result open_extra(std::uint32_t id) {
        client.write(path_a, 1);
        client.write(path_a + 4, id);
        client.write(path_a + 8, 0);
        const auto code = client.send(*fs, 0x80c, {6, 2, 12, 0, path_a});
        if (code == 0) archive = client.word(2);
        return code;
    }
    // Commande sur un seul chemin, dont l'adresse suit `extra`.
    Result create_file(std::string_view path, std::uint32_t size) {
        return client.send(*fs, 0x808, {0, archive, 0, ascii, put(path), 0, size, 0, 0, path_a});
    }
    Result create_folder(std::string_view path) { return client.send(*fs, 0x809, {0, archive, 0, ascii, put(path), 0, 0, path_a}); }
    Result remove(std::uint32_t command, std::string_view path) {
        return client.send(*fs, command, {0, archive, 0, ascii, put(path), 0, path_a});
    }
    Result rename(std::uint32_t command, std::string_view from, std::string_view to) {
        const auto from_size = put(from), to_size = put(to, path_b);
        return client.send(*fs, command, {0, archive, 0, ascii, from_size, archive, 0, ascii, to_size, 0, path_a, 0, path_b});
    }
    std::shared_ptr<Service> open(std::string_view path, std::uint32_t flags) {
        code = client.send(*fs, 0x802, {0, archive, 0, ascii, put(path), flags, 0, 0, path_a});
        return code == 0 ? client.object<Session>(3)->service : nullptr;
    }
    Result write(Service& file, std::uint32_t offset, std::string_view text) {
        put(text, data);
        return client.send(file, 0x803, {offset, 0, static_cast<std::uint32_t>(text.size()), 0, 0, data});
    }
    std::string read(Service& file, std::uint32_t offset, std::uint32_t size) {
        if (client.send(file, 0x802, {offset, 0, size, 0, data}) != 0) return "erreur";
        std::string text(client.word(2), '\0');
        client.kernel().memory.space().read_bytes(data, {reinterpret_cast<std::uint8_t*>(text.data()), text.size()});
        return text;
    }
    Result code{};
};

void card_test() {
    Files files;
    auto& client = files.client;
    check(client.send(*files.fs, 0x817) == 0 && client.word(2) == 1, "carte présente");
    check(files.open_archive(9) == 0, "carte ouverte");
    check(!files.open("/notes.txt", 1) && files.code == 0xc880'4478, "fichier absent");
    const auto file = files.open("/notes.txt", 7);
    check(file && files.write(*file, 0, "bonjour") == 0 && client.word(2) == 7, "écriture");
    check(files.write(*file, 10, "!") == 0 && files.read(*file, 0, 100) == std::string("bonjour\0\0\0!", 11), "agrandi, trou à zéro");
    check(client.send(*file, 0x805, {3, 0}) == 0 && files.read(*file, 0, 100) == "bon", "rétréci");
    const auto reader = files.open("/notes.txt", 1);
    check(reader && result::failed(files.write(*reader, 0, "x")) && result::failed(client.send(*reader, 0x805, {0, 0})), "ouvert en lecture");
    check(files.create_file("/notes.txt", 0) == 0xc820'44be, "fichier déjà là");
    bool refused = false;
    try {
        client.send(*file, 0x803, {0, 0, 0x100, 0, 0, 0x7000'0000});
    } catch (const MemoryFault&) {
        refused = true;
    }
    check(refused && files.read(*file, 0, 100) == "bon", "source hors du programme, fichier intact");
    check(client.send(*files.fs, 0x814) == 0 && client.word(2) == 0x200 && client.word(4) == 4096 && client.word(5) == 4095, "place de la carte");
    check(files.storage->card().find({u"notes.txt"})->bytes.size() == 3, "vu par l'hôte");
    // Le même nom en UTF-16.
    for (std::uint32_t index = 0; const char character : std::string_view{"/notes.txt"})
        client.kernel().memory.space().write(path_a + 2U * index++, static_cast<std::uint16_t>(character));
    client.kernel().memory.space().write(path_a + 20U, std::uint16_t{0});
    check(client.send(*files.fs, 0x802, {0, files.archive, 0, utf16, 22, 1, 0, 0, path_a}) == 0, "chemin en UTF-16");
    check(client.send(*files.fs, 0x803, {0, 9, 1, 1, utf16, 22, 1, 0, 0, path_a, 0, path_a}) == 0, "ouverture directe");
    check(client.send(*files.fs, 0x80e, {files.archive, 0}) == 0 && !files.open("/notes.txt", 1), "archive fermée");
}

void folders_test() {
    Files files;
    auto& client = files.client;
    check(files.open_archive(9) == 0, "carte ouverte");
    check(files.create_folder("/jeu") == 0 && files.create_folder("/jeu/niveaux/") == 0 && files.create_file("/jeu/Partie1.sav", 0x1'2345) == 0, "création");
    check(result::failed(files.create_folder("/autre/a")) && files.create_folder("/jeu") == 0xc820'44be, "création refusée");
    for (const auto* path : {"jeu", "", "/../a", "/a:b"}) check(files.create_folder(path) == 0xe0e0'46be, "chemin mal formé");
    check(client.send(*files.fs, 0x809, {0, files.archive, 0, ascii, 0x401, 0, 0, path_a}) == 0xe0e0'46bf, "chemin trop long");

    const auto size = files.put("/jeu");
    check(client.send(*files.fs, 0x80b, {files.archive, 0, ascii, size, 0, path_a}) == 0, "dossier ouvert");
    const auto folder = client.object<Session>(3)->service;
    check(client.send(*folder, 0x801, {8, 0, data}) == 0 && client.word(2) == 2, "deux entrées");
    auto& space = client.kernel().memory.space();
    check(space.read<std::uint16_t>(data) == u'P' && space.read<std::uint16_t>(data + 24) == 0, "nom");
    std::string short_name(12, '\0');
    space.read_bytes(data + 0x20c, {reinterpret_cast<std::uint8_t*>(short_name.data()), short_name.size()});
    check(short_name == std::string("PARTIE1\0\0\0SA", 12), "nom court");
    check(client.read(data + 0x21c) == 1U << 16U && client.read(data + 0x220) == 0x1'2345, "taille");
    check(space.read<std::uint16_t>(data + 0x228) == u'n' && client.read(data + 0x228 + 0x21c) == 1, "dossier");
    check(client.send(*folder, 0x801, {8, 0, data}) == 0 && client.word(2) == 0, "fin de la liste");

    check(files.rename(0x80a, "/jeu", "/jeux") == 0 && files.open("/jeux/Partie1.sav", 1), "dossier renommé");
    check(files.rename(0x805, "/jeux/Partie1.sav", "/p") == 0 && result::failed(files.rename(0x805, "/absent", "/q")), "fichier déplacé");
    check(files.create_file("/r", 0) == 0 && (files.rename(0x805, "/p", "/r") & 0x3ffU) == 1020, "destination prise");
    check(result::failed(files.remove(0x804, "/jeux")) && files.remove(0x804, "/p") == 0, "fichier supprimé");
    check(result::failed(files.remove(0x806, "/jeux")) && files.remove(0x806, "/jeux/niveaux") == 0, "dossier supprimé");
    check(files.create_folder("/jeux/a") == 0 && files.remove(0x807, "/jeux") == 0, "dossier et contenu supprimés");
}

void save_test() {
    Files files;
    auto& client = files.client;
    check(files.open_archive(4) == 0xc8a0'4554, "sauvegarde à préparer");
    // Blocs de 512 octets, deux dossiers, trois fichiers ; la taille vient du programme.
    check(client.send(*files.fs, 0x84c, {4, 1, 1, 0x200, 2, 3, 0, 0, 1, 0, path_a}) == 0 && files.open_archive(4) == 0, "sauvegarde préparée");
    check(client.send(*files.fs, 0x845, {4, 1, 1, 0, path_a}) == 0 && client.word(2) == 0x4000 && client.word(3) == 2 && client.word(4) == 3 &&
              client.word(5) == 1, "description");
    check(files.create_file("/partie", 0x100) == 0, "fichier créé");
    const auto file = files.open("/partie", 3);
    check(file && files.write(*file, 0xfe, "fin") == 0 && files.read(*file, 0xfe, 16) == "fin", "écriture");
    check(client.send(*files.fs, 0x80d, {files.archive, 0, 0, 0, 0}) == 0, "validation");
    check(client.send(*files.fs, 0x812, {files.archive, 0}) == 0 && client.word(2) == 0x4000 - 0x200, "place libre");
    check(files.create_file("/trop", 0x4000) == 0x0860'44d2, "sauvegarde pleine");
    check(result::failed(client.send(*files.fs, 0x84c, {9, 1, 1, 0x200, 2, 3, 0, 0, 1, 0, path_a})), "la carte ne se prépare pas");

    check(client.send(*files.fs, 0x865, {7, 8, 0x1000, 0x123, 0}) == 0, "valeur de contrôle gardée");
    check(client.send(*files.fs, 0x866, {0x1000, 0x123, 0}) == 0 && client.word(2) == 1 && client.word(3) == 7 && client.word(4) == 8, "et rendue");
    check(client.send(*files.fs, 0x866, {0x1000, 0x124, 0}) == 0 && client.word(2) == 0, "valeur absente");

    // Une autre console, avec les octets gardés par l'hôte.
    Files later;
    check(later.storage->load_save(files.storage->save_bytes()) && later.open_archive(4) == 0, "partie suivante");
    const auto kept = later.open("/partie", 1);
    check(kept && later.read(*kept, 0xfe, 16) == "fin", "sauvegarde retrouvée");
}

void extra_test() {
    Files files;
    auto& client = files.client;
    check(files.open_extra(0x77) == 0xc880'4478, "données absentes");
    client.write(data, 0x1234'5678);
    const auto create = [&](std::uint32_t id) { return client.send(*files.fs, 0x851, {1, id, 0, 0, 4, 4, 0x1000, 0, 4, 0, data}); };
    check(create(0x77) == 0 && create(0x77) == 0xc820'44be && files.open_extra(0x77) == 0, "données créées");
    check(client.send(*files.fs, 0x853, {1, 0x77, 0, 0, 4, 0, data + 0x100}) == 0 && client.word(2) == 4 && client.read(data + 0x100) == 0x1234'5678, "icône");
    check(!files.open("/score", 7), "la taille se fixe à la création");
    check(files.create_file("/score", 8) == 0, "fichier créé");
    const auto file = files.open("/score", 3);
    check(file && files.write(*file, 4, "abcd") == 0 && result::failed(client.send(*file, 0x805, {9, 0})), "taille fixe");
    check(files.write(*file, 5, "abcd") != 0 && client.word(2) == 0 && files.read(*file, 4, 8) == "abcd", "écriture trop longue");
    check(client.send(*files.fs, 0x854, {1, 0x77, 0, 0}) == 0 && client.word(2) == 8 && client.word(4) == 7 && client.word(6) == 0x200, "blocs");
    check(create(0x78) == 0 && client.send(*files.fs, 0x855, {16, 1, 8, 0, 0, data}) == 0 && client.word(2) == 2 && client.read(data + 8) == 0x78, "liste");
    check(client.send(*files.fs, 0x855, {4, 1, 4, 0, 0, data}) == 0 && client.word(2) == 1, "liste coupée");
    check(client.send(*files.fs, 0x852, {1, 0x77, 0, 0}) == 0 && result::failed(files.open_extra(0x77)), "données effacées");
}

// Les commandes des premières versions de la console, que les anciens jeux gardent.
void early_commands_test() {
    Files files;
    auto& client = files.client;
    auto& fs = *files.fs;
    // 512 octets par bloc, deux dossiers, trois fichiers, doublés.
    check(client.send(fs, 0x80f, {512, 2, 3, 1, 1, 1}) == 0 && files.open_archive(4) == 0, "sauvegarde préparée");
    check(client.send(fs, 0x845, {4, 1, 1, 0, path_a}) == 0 && client.word(3) == 2 && client.word(4) == 3 && client.word(5) == 1, "description");

    client.write(data, 0x1234'5678);
    const auto create = [&] { return client.send(fs, 0x830, {1, 0x77, 0, 4, 4, 4, 4U << 4U | 0xaU, data}); };
    check(create() == 0 && create() == 0xc820'44be && files.open_extra(0x77) == 0, "données créées");
    check(client.send(fs, 0x832, {1, 0x77, 0, 4, 4U << 4U | 0xcU, data + 0x100}) == 0 && client.word(2) == 4 &&
              client.read(data + 0x100) == 0x1234'5678, "icône");
    check(client.send(fs, 0x83f, {1, 0x77, 0}) == 0 && client.word(6) == 0x200 && client.word(2) == client.word(4) && client.word(2) != 0, "blocs");
    check(client.send(fs, 0x835, {1, 0x78}) == 0xc880'4478 && client.send(fs, 0x835, {1, 0x77, 0xdead}) == 0 && result::failed(files.open_extra(0x77)),
          "données effacées");
}

// Une archive peut être essayée sans rester ouverte.
void check_archive_test() {
    Files files;
    auto& client = files.client;
    check(client.send(*files.fs, 0x870, {4, 1, 1, 0, path_a}) == 0xc8a0'4554, "sauvegarde à préparer");
    check(client.send(*files.fs, 0x870, {9, 1, 1, 0, path_a}) == 0, "carte SD présente");
}

// Valeurs de contrôle du programme lui-même, par l'archive de sa sauvegarde ou non.
void own_value_test() {
    Files files;
    auto& client = files.client;
    auto& fs = *files.fs;
    check(client.send(fs, 0x86f, {5}) == 0 && client.word(2) == 0 && client.word(4) == 0, "aucune valeur");
    check(client.send(fs, 0x86e, {5, 7, 8}) == 0 && client.send(fs, 0x86f, {5}) == 0 && client.word(2) == 1 && client.word(4) == 7 &&
              client.word(5) == 8, "valeur gardée");
    check(client.send(fs, 0x86f, {6}) == 0 && client.word(2) == 0, "autre emplacement");
    check(client.send(fs, 0x80f, {512, 1, 1, 1, 1, 0}) == 0 && files.open_archive(4) == 0, "sauvegarde ouverte");
    const auto archive = files.archive;
    check(client.send(fs, 0x876, {archive, 0, 5}) == 0 && client.word(2) == 1 && client.word(4) == 7 && client.word(5) == 8, "la même valeur");
    check(client.send(fs, 0x875, {archive, 0, 6, 9, 0}) == 0 && client.send(fs, 0x86f, {6}) == 0 && client.word(4) == 9, "par l'archive");
    check(files.open_archive(9) == 0 && result::failed(client.send(fs, 0x876, {files.archive, 0, 5})) &&
              result::failed(client.send(fs, 0x875, {files.archive, 0, 5, 1, 0})), "la carte SD n'en a pas");
    check(result::failed(client.send(fs, 0x876, {0x1234, 0, 5})), "archive inconnue");
}

} // namespace

int main() {
    card_test();
    folders_test();
    save_test();
    extra_test();
    early_commands_test();
    check_archive_test();
    own_value_test();
}
