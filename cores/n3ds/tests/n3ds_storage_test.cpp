#include "check.hpp"
#include "storage/storage.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

/** Fichiers modifiables de la console : arborescence, place, octets gardés par l'hôte. */
namespace {

using namespace ravenemu::n3ds;
using ravenemu::testing::check;
using Status = FileTree::Status;

FileTree small_tree() { return FileTree{{0x1000, 8}}; }

void entries_test() {
    auto tree = small_tree();
    check(tree.create_folder({u"jeu"}) == Status::done && tree.create_file({u"jeu", u"a"}, 0x201) == Status::done, "création");
    check(tree.create_file({u"jeu", u"a"}, 0) == Status::already_exists && tree.create_folder({}) == Status::already_exists, "nom pris");
    check(tree.create_file({u"absent", u"a"}, 0) == Status::not_found && tree.create_file({u"jeu", u"a", u"b"}, 0) == Status::not_found, "dossier absent");
    for (const auto* name : {u"", u".", u"..", u"a/b", u"a\\b", u"c:", u"\x01"})
        check(tree.create_file({name}, 0) == Status::bad_name, "nom refusé");
    check(tree.create_file({std::u16string(256, u'a')}, 0) == Status::bad_name, "nom trop long");
    check(tree.find({}) && tree.find({})->folder && tree.find({u"jeu", u"a"})->bytes.size() == 0x201 && !tree.find({u"A"}), "recherche");
    check(tree.remove({u"jeu"}, false) == Status::wrong_kind && tree.remove({u"jeu"}, true) == Status::not_empty, "suppression refusée");
    check(tree.remove({}, true, true) == Status::not_found, "la racine reste");
    check(tree.free_bytes() == 0x1000 - 0x400, "blocs entiers");
    check(tree.remove({u"jeu"}, true, true) == Status::done && tree.free_bytes() == 0x1000 && !tree.find({u"jeu"}), "dossier et contenu");
}

void move_test() {
    auto tree = small_tree();
    check(tree.create_folder({u"a"}) == Status::done && tree.create_folder({u"a", u"b"}) == Status::done, "dossiers");
    check(tree.create_file({u"f"}, 1) == Status::done && tree.move({u"f"}, {u"a", u"g"}, false) == Status::done, "déplacement");
    check(!tree.find({u"f"}) && tree.find({u"a", u"g"}), "à sa nouvelle place");
    check(tree.move({u"a"}, {u"a", u"b", u"c"}, true) == Status::wrong_kind, "dossier dans lui-même");
    check(tree.move({u"a"}, {u"a"}, true) == Status::already_exists && tree.move({u"a"}, {}, true) != Status::done, "destination prise");
    check(tree.move({u"a", u"g"}, {u"h"}, true) == Status::wrong_kind && tree.move({u"z"}, {u"h"}, false) == Status::not_found, "source");

    // Des déplacements répétés n'approfondissent pas l'arborescence sans fin.
    FileTree deep{{0, 1000}};
    FilePath path;
    for (unsigned level = 0; level < FileTree::maximum_depth; ++level) {
        path.emplace_back(u"d");
        check(deep.create_folder(path) == Status::done, "profondeur permise");
    }
    path.emplace_back(u"d");
    check(deep.create_folder(path) == Status::full, "trop profond");
    check(deep.create_folder({u"e"}) == Status::done && deep.move({u"d"}, {u"e", u"d"}, true) == Status::full, "déplacement trop profond");
}

void space_test() {
    auto tree = small_tree();
    check(tree.create_file({u"a"}, 0x1001) == Status::full && !tree.find({u"a"}) && tree.free_bytes() == 0x1000, "trop grand");
    check(tree.create_file({u"a"}, 0xffff'ffff'ffff'ffffULL) == Status::full, "taille démesurée");
    check(tree.create_file({u"a"}, 0x800) == Status::done, "création");
    auto file = tree.find({u"a"});
    check(!tree.writable(*file, 0x800, 0x801) && !tree.writable(*file, 0xffff'ffff'ffff'ff00ULL, 0x200), "écriture trop longue");
    const auto before = tree.revision();
    const auto place = tree.writable(*file, 0x900, 0x100);
    check(place && place->size() == 0x100 && file->bytes.size() == 0xa00 && tree.free_bytes() == 0x600, "fichier agrandi");
    check(tree.revision() != before && file->bytes[0x8ff] == 0, "trou à zéro");
    check(tree.remove({u"a"}, false) == Status::done && tree.free_bytes() == 0x1000, "place rendue");
    check(!tree.writable(*file, 0, 1) && tree.resize(*file, 4) == Status::not_found && tree.free_bytes() == 0x1000, "fichier ôté, encore ouvert");
    for (const auto* name : {u"1", u"2", u"3", u"4", u"5", u"6", u"7", u"8"}) check(tree.create_file({name}, 0) == Status::done, "entrées");
    check(tree.create_file({u"9"}, 0) == Status::full, "trop d'entrées");
}

Storage filled_storage() {
    Storage storage;
    storage.set_save(Storage::make_area({3, 5, true}, 0x10000));
    check(storage.save()->tree->create_folder({u"é"}) == Status::done, "dossier");
    check(storage.save()->tree->create_file({u"é", u"partie"}, 3) == Status::done, "fichier");
    storage.save()->tree->find({u"é", u"partie"})->bytes = {1, 2, 3};
    auto extra = Storage::make_area({1, 1, false}, 0x400);
    extra.icon = {9, 8, 7};
    check(storage.add_extra(0x123, std::move(extra)), "données supplémentaires");
    check(storage.set_secure_value({0x1000, 5}, 0x1122'3344'5566'7788ULL), "valeur de contrôle");
    return storage;
}

void bytes_test() {
    const auto bytes = filled_storage().save_bytes();
    Storage storage;
    check(storage.load_save(bytes) && storage.save_bytes() == bytes, "aller et retour");
    const auto file = storage.save()->tree->find({u"é", u"partie"});
    check(file && file->bytes == std::vector<std::uint8_t>{1, 2, 3} && storage.save()->tree->free_bytes() == 0x10000 - 0x200, "fichier");
    check(storage.save()->format.folders == 3 && storage.save()->format.files == 5 && storage.save()->format.duplicated, "description");
    check(storage.extra(0x123)->icon.size() == 3 && storage.secure_value({0x1000, 5}) == 0x1122'3344'5566'7788ULL, "le reste");

    // Rien ne change quand les octets sont tronqués ; abîmés, ils ne font rien tomber.
    for (std::size_t size = 0; size < bytes.size(); ++size)
        check(!storage.load_save(std::span{bytes}.first(size)), "octets tronqués");
    check(storage.save_bytes() == bytes, "contenu gardé");
    for (std::size_t place = 0; place < bytes.size(); ++place) {
        auto damaged = bytes;
        damaged[place] ^= 0xffU;
        Storage other;
        if (other.load_save(damaged)) check(!other.save_bytes().empty(), "octets abîmés mais lisibles");
    }
    Storage empty;
    check(!empty.load_save({}) && empty.load_save(Storage{}.save_bytes()) && !empty.save(), "stockage vide");
}

// L'hôte garde la sauvegarde quand ce compte change : il ne doit jamais retomber sur une valeur déjà vue.
void revision_test() {
    Storage storage;
    auto last = storage.save_revision();
    const auto grows = [&](const char* what) {
        const auto now = storage.save_revision();
        check(now > last, what);
        last = now;
    };
    for (int turn = 0; turn < 2; ++turn) {
        storage.set_save(Storage::make_area({1, 1, false}, 0x400));
        grows("sauvegarde préparée");
        check(storage.save()->tree->create_file({u"partie"}, 4) == Status::done, "fichier");
        grows("fichier créé");
        check(storage.save()->tree->writable(*storage.save()->tree->find({u"partie"}), 0, 4).has_value(), "écriture");
        grows("fichier écrit");
    }
    check(storage.add_extra(1, Storage::make_area({1, 1, false}, 0x400)) && !storage.add_extra(1, Storage::make_area({}, 0)), "une seule fois");
    grows("données créées");
    check(storage.extra(1)->tree->create_file({u"a"}, 4) == Status::done, "fichier");
    grows("données écrites");
    check(storage.remove_extra(1) && !storage.remove_extra(1), "effacées une fois");
    grows("données effacées");
    check(storage.set_secure_value({1, 2}, 3), "valeur de contrôle");
    grows("valeur gardée");
    check(storage.load_save(filled_storage().save_bytes()), "relue");
    grows("sauvegarde relue");
    check(storage.card().create_file({u"photo"}, 4) == Status::done && storage.save_revision() == last, "la carte SD ne compte pas");
}

} // namespace

int main() {
    entries_test();
    move_test();
    space_test();
    bytes_test();
    revision_test();
}
