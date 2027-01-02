#include "service_client.hpp"

#include "module_file.hpp"
#include "modules/relocation.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

/**
 * Modules de code (« ldr:ro ») : les adresses corrigées, les liens entre modules, leur
 * code exécuté, leur retrait, et des fichiers abîmés.
 */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;
using File = ModuleFile;
using Type = RelocationType;

// --- Adresses corrigées ---

// Mots attendus : ceux que l'assembleur et l'éditeur de liens GNU écrivent pour les
// mêmes instructions aux mêmes adresses.
void relocation_test() {
    constexpr std::uint32_t arm = 0x0034'5678, thumb = 0x0034'567d, thumb_middle = 0x0034'567f, back = 0x0018'0001, back_arm = 0x0018'0004;
    constexpr auto from_arm = 0U - 8U, from_thumb = 0U - 4U;
    const auto written = [](Type type, std::uint32_t place, std::uint32_t symbol, std::uint32_t addend, std::uint32_t word = 0) {
        check(relocate({type, place, symbol, addend}, word) == result::success, "correction acceptée");
        return word;
    };
    check(written(Type::none, 0x0020'0000, arm, 0, 0x1234) == 0x1234, "aucune");
    check(written(Type::absolute, 0x0020'0014, arm, 0) == 0x0034'5678 && written(Type::target, 0x0020'0018, thumb, 0) == 0x0034'567d, "adresse");
    check(written(Type::relative, 0x0020'001c, arm, 0) == 0x0014'565c && written(Type::relative, 0x0020'0020, thumb, 16) == 0x0014'566d, "distance");
    check(written(Type::call, 0x0020'0000, arm, from_arm) == 0xeb05'159c, "BL");
    check(written(Type::call, 0x0020'0000, thumb, from_arm) == 0xfa05'159d, "BLX");
    check(written(Type::call, 0x0020'0004, thumb_middle, from_arm) == 0xfb05'159c, "BLX vers un demi-mot du haut");
    check(written(Type::call, 0x0020'0008, back, from_arm) == 0xfafd'fffc, "BLX en arrière");
    check(written(Type::jump, 0x0020'000c, arm, from_arm, 0x1a00'0000) == 0x1a05'1599, "B conditionnel");
    // Les deux demi-mots d'un appel Thumb, dans l'ordre de la mémoire.
    check(written(Type::thumb_call, 0x0020'002c, thumb, from_thumb) == 0xfb26'f145U, "BL en Thumb");
    check(written(Type::thumb_call, 0x0020'000c, arm, from_thumb) == 0xeb34'f145U, "BLX en Thumb");
    check(written(Type::thumb_call, 0x0020'0012, arm, from_thumb) == 0xeb32'f145U, "BLX en Thumb, au milieu d'un mot");
    check(written(Type::thumb_call, 0x0020'0016, back_arm, from_thumb) == 0xeff6'f77fU, "BLX en Thumb, en arrière");
    check(written(Type::exception_table, 0x0020'0000, 0x8034'5678, 4) == 0x0014'567c, "table d'exceptions");

    const auto refused = [](Type type, std::uint32_t symbol) {
        std::uint32_t word = 0x55;
        const auto code = relocate({type, 0x0400'0000, symbol, 0}, word);
        check(word == 0x55 || code == result::success, "mot intact après un refus");
        return code;
    };
    check(refused(Type::call, 0x0600'0000) == 0xd901'2c23 && refused(Type::call, 0x0200'0000) == 0xd901'2c23, "appel trop loin");
    check(refused(Type::call, 0x05ff'fffc) == 0 && refused(Type::call, 0x0200'0004) == 0, "appel juste assez près");
    check(refused(Type::thumb_call, 0x0440'0000) == 0xd901'2c23 && refused(Type::thumb_call, 0x043f'fffd) == 0, "appel Thumb trop loin");
    check(refused(Type::jump, 0x0400'0101) == 0xd901'2c23, "un saut ne passe pas en Thumb");
    check(refused(static_cast<Type>(1), 0) == 0xd901'2c22, "type inconnu");
}

// --- Modules chargés par le service ---

constexpr std::uint32_t files = heap_begin + 0x10'0000;   // où le jeu lit ses fichiers
constexpr std::uint32_t buffers = heap_begin + 0x20'0000; // données des modules
constexpr std::uint32_t program_end = 0x0011'4000;        // du programme de service_client.hpp

// Où le jeu fait placer un module lu à `source` (3dbrew, « RO Services »).
constexpr std::uint32_t home(std::uint32_t source) { return source - (heap_begin - program_end); }

struct Machine {
    explicit Machine(Settings settings = {}) : client(std::move(settings)) {
        auto& memory = client.kernel().memory;
        check(memory.allocate(files, 0x10'0000, Access::read_write) == 0 && memory.allocate(buffers, 0x1'0000, Access::read_write) == 0, "mémoire");
        process = client.kernel().handles.add(std::make_shared<Process>());
        ro = client.open("ldr:ro");
        check(ro != nullptr, "ldr:ro");
    }
    std::uint32_t place(std::uint32_t source, const std::vector<std::uint8_t>& bytes) {
        check(client.kernel().memory.poke(source, bytes), "fichier en mémoire");
        return static_cast<std::uint32_t>(bytes.size());
    }
    Result start(const ModuleFile& program, std::uint32_t source = files) {
        const auto size = place(source, program.bytes());
        return client.send(*ro, 0x0001'00c2, {source, size, home(source), 0, process});
    }
    // Chaque module a une page de données et une page de zéros.
    Result load(std::uint32_t source, std::uint32_t size, bool linked = true, std::uint32_t level = 1, std::uint32_t command = 0x0009'02c2) {
        const auto data = buffers + (source - files) / 8U;
        return client.send(*ro, command, {source, home(source), size, data, 0, 0x800, data + 0x800, 0x800, linked ? 1U : 0U, level, 0, 0, process});
    }
    Result load(std::uint32_t source, const std::vector<std::uint8_t>& file, bool linked = true) { return load(source, place(source, file), linked); }
    Result load(std::uint32_t source, const ModuleFile& file, bool linked = true) { return load(source, file.bytes(), linked); }
    Result unload(std::uint32_t source) { return client.send(*ro, 0x0005'00c2, {home(source), 0, source, 0, process}); }
    Result link(std::uint32_t source) { return client.send(*ro, 0x0006'0042, {home(source), 0, process}); }
    Result unlink(std::uint32_t source) { return client.send(*ro, 0x0007'0042, {home(source), 0, process}); }

    // Mot de la mémoire du programme, sans égard à ses droits.
    std::uint32_t word(std::uint32_t address) {
        std::uint32_t value = 0;
        check(client.kernel().memory.peek(address, {reinterpret_cast<std::uint8_t*>(&value), 4}), "mot du programme");
        return value;
    }
    std::uint32_t field(std::uint32_t source, ModuleImage::Field field) { return word(home(source) + field); }
    // Appelle une fonction et rend ce qu'elle laisse à l'adresse `buffer`.
    std::uint32_t run(std::uint32_t function) {
        auto& kernel = client.kernel();
        client.write(buffer, 0);
        // Un fil du programme appelle `function`, garde r0, puis finit.
        constexpr std::array<std::uint32_t, 5> code{0xe12f'ff30, 0xe59f'1004, 0xe581'0000, 0xef00'0009, buffer};
        constexpr auto entry = call::code + 0xf00;
        kernel.memory.poke(entry, {reinterpret_cast<const std::uint8_t*>(code.data()), sizeof code});
        kernel.create_thread(entry, function, heap_end - 0x800, 0x18, 0);
        for (int frame = 0; frame < 2; ++frame) client.console().run_frame({});
        return client.read(buffer);
    }

    Client client;
    std::shared_ptr<Service> ro;
    std::uint32_t process{};
};

// Le programme exporte une fonction, qui double r0, et un mot de ses données.
ModuleFile main_program() {
    ModuleFile file;
    file.name = "|static|";
    file.describes_program = true;
    file.exports = {{"twice", File::at(File::code, 0xe00)}, {"number", File::at(File::data, 0x3800 + 4)}};
    file.numbered_exports = {File::at(File::code, 0xe00)};
    return file;
}
void prepare(Machine& machine) {
    constexpr std::array<std::uint32_t, 2> twice{0xe080'0000, 0xe12f'ff1e};  // add r0, r0, r0 ; bx lr
    machine.client.kernel().memory.poke(call::code + 0xe00, {reinterpret_cast<const std::uint8_t*>(twice.data()), sizeof twice});
    machine.client.write(call::scratch + 4, 1000);
    check(machine.start(main_program()) == result::success, "programme décrit");
}

// Le fichier du programme donne des adresses : elles restent ce qu'elles sont.
void placed_program_test() {
    Machine machine;
    auto file = main_program();
    file.program_segments = {call::code, call::code + 0x1000, call::lists, call::lists + 0x3000};
    check(machine.start(file) == result::success, "programme décrit");
    const auto segments = machine.field(files, ModuleImage::segments);
    for (std::uint32_t index = 0; index < file.program_segments.size(); ++index)
        check(machine.word(segments + index * 12U) == file.program_segments[index], "adresse inchangée");
}

// compute() : twice(donnée du module) + mot du programme + mot remis à zéro + constante.
ModuleFile computing_module() {
    ModuleFile file;
    file.name = "calcul";
    file.code_words = {
        0xe92d'4010,  // push {r4, lr}
        0xe59f'0024,  // ldr r0, =donnée
        0xe590'0000,  // ldr r0, [r0]
        0xebff'fffe,  // bl twice
        0xe59f'101c,  // ldr r1, =number
        0xe591'1000,  // ldr r1, [r1]
        0xe080'0001,  // add r0, r0, r1
        0xe59f'1014,  // ldr r1, =zéro
        0xe591'2000,  // ldr r2, [r1]
        0xe080'0002,  // add r0, r0, r2
        0xe581'0000,  // str r0, [r1]
        0xe8bd'8010,  // pop {r4, pc}
        0, 0, 0,      // les trois adresses
        0xe3a0'0063,  // mov r0, #99            appelée faute de mieux
        0xe12f'ff1e,  // bx lr
    };
    file.read_only_words = {0, 77};
    file.data_words = {5, 20, 0};
    file.zeroed_size = 0x20;
    file.on_unresolved = File::at(File::code, 0x3c);
    file.exports = {{"compute", File::at(File::code, 0)}, {"seven", File::at(File::read_only, 4)}};
    file.imports = {{"number", {{File::at(File::code, 0x34), Type::absolute}}}, {"twice", {{File::at(File::code, 0xc), Type::call, 0U - 8U}}}};
    file.inside = {{File::at(File::code, 0x30), Type::absolute, File::data, 4},
                   {File::at(File::code, 0x38), Type::absolute, File::zeroed, 0x10},
                   {File::at(File::data, 8), Type::absolute, File::read_only, 4},
                   {File::at(File::read_only, 0), Type::relative, File::code, 0}};
    return file;
}
constexpr std::uint32_t first = files + 0x4000, second = files + 0x8000, third = files + 0xc000;

void module_test(bool recompile) {
    Settings settings;
    settings.recompile = recompile;
    Machine machine{std::move(settings)};
    prepare(machine);
    auto& memory = machine.client.kernel().memory;
    const auto file = computing_module().bytes();
    const auto size = machine.place(first, file);
    check(machine.load(first, size) == result::success && machine.client.word(2) == size, "module chargé");

    const auto code = machine.field(first, ModuleImage::code);
    check(code == home(first) + ModuleImage::header_size + 8 && machine.word(code) == 0xe92d'4010, "l'en-tête donne l'adresse du code");
    check(machine.field(first, ModuleImage::magic) == ModuleImage::fixed_magic && machine.field(first, ModuleImage::fixed_size) == size, "module fixé");
    check(machine.field(files, ModuleImage::next_module) == home(first) && machine.field(first, ModuleImage::previous_module) == home(files) &&
              machine.field(first, ModuleImage::next_module) == 0,
          "modules enchaînés");
    const auto data = buffers + (first - files) / 8U;
    const auto constants = machine.client.read(data + 8) - 4;
    check(machine.client.read(data) == 5 && machine.word(constants + 4) == 77, "données copiées et corrigées");
    check(machine.word(constants) == code - constants, "constantes corrigées");
    check(machine.word(machine.field(first, ModuleImage::data) + 8) == constants + 4, "et celles du fichier aussi");
    check(memory.fixed_code(code) && memory.query(code).access == Access::read_execute, "code exécutable, et fixe");
    check(memory.query(first).access == Access::none && memory.query(first).state == PageState::aliased, "le fichier n'est plus accessible");

    check(machine.run(code) == 40 + 1000, "le module appelle le programme");
    check(machine.run(code) == 40 + 1000 + 1040, "et garde ses données");

    // Retiré, il redevient un fichier que le jeu peut charger de nouveau.
    check(machine.unload(first) == result::success && memory.query(code).state == PageState::free, "module retiré");
    check(memory.query(first).access == Access::read_write && machine.field(files, ModuleImage::next_module) == 0, "fichier rendu au jeu");
    std::vector<std::uint8_t> kept(size);
    check(memory.peek(first, kept) && std::equal(kept.begin(), kept.begin() + ModuleImage::header_size, file.begin()), "en-tête d'origine");
    check(machine.load(first, size, true, 0, 0x0004'02c2) == result::success && machine.field(first, ModuleImage::magic) == ModuleImage::file_magic,
          "chargé de nouveau, par l'ancienne commande");
    check(machine.run(code) == 1040, "avec des données neuves");
    check(machine.unload(first) == result::success && machine.client.send(*machine.ro, 0x0008'0042, {files, 0, machine.process}) == result::success,
          "service fini");
    check(memory.query(files).access == Access::read_write && memory.query(home(files)).state == PageState::free, "fichier du programme rendu");
}

// Un module qui ne fait que garder l'adresse de ce qu'il importe, dans ses données.
struct Wanting {
    enum Slot : std::uint32_t { named = 0, atexit = 4, numbered = 8, placed = 12, own = 16 };
    static ModuleFile file() {
        const auto slot = [](Slot place) { return std::vector<File::Patch>{{File::at(File::data, place), Type::absolute}}; };
        ModuleFile file;
        file.name = "demandeur";
        file.code_words = {0xe12f'ff1e, 0xe12f'ff1e};
        file.data_words = {1, 2, 3, 4, 5};
        file.on_unresolved = File::at(File::code, 4);
        file.imports = {{"__aeabi_atexit", slot(atexit)}, {"seven", slot(named)}};
        file.module_imports["calcul"].by_number = {{1, slot(numbered)}};
        file.module_imports["calcul"].by_place = {{File::at(File::data, 8), {{File::at(File::data, placed), Type::absolute, 2}}}};
        // Une adresse comptée depuis une place à part.
        file.based = {{File::at(File::code, 4), {{File::at(File::data, own), Type::absolute, 0x100}}}};
        return file;
    }
};
ModuleFile offering_module() {
    auto file = computing_module();
    file.numbered_exports = {File::at(File::code, 0), File::at(File::code, 0x3c)};
    file.exports.emplace_back("nnroAeabiAtexit_", File::at(File::code, 0x40));
    return file;
}

void link_test() {
    Machine machine;
    prepare(machine);
    const auto wanted = buffers + (first - files) / 8U;
    const auto slot = [&](Wanting::Slot place) { return machine.client.read(wanted + place); };
    check(machine.load(first, Wanting::file()) == result::success, "module sans ce qu'il demande");
    const auto unresolved = machine.field(first, ModuleImage::code) + 4;
    const auto lost = [&] {
        return slot(Wanting::named) == unresolved && slot(Wanting::atexit) == unresolved && slot(Wanting::numbered) == unresolved &&
               slot(Wanting::placed) == unresolved + 2;
    };
    check(lost() && slot(Wanting::own) == unresolved + 0x100, "tout mène à la fonction de secours");

    const auto offered = offering_module();
    check(machine.load(second, offered, false) == result::success && lost(), "un module chargé seul n'offre rien");
    const auto code = machine.field(second, ModuleImage::code);
    const auto found = [&] {
        return machine.word(slot(Wanting::named)) == 77 && slot(Wanting::atexit) == code + 0x40 && slot(Wanting::numbered) == code + 0x3c &&
               slot(Wanting::placed) == buffers + (second - files) / 8U + 8 + 2;
    };
    check(machine.link(second) == result::success && found(), "lié, il offre par nom, par numéro et par place");
    check(machine.unlink(second) == result::success && lost(), "délié, il reprend tout");
    check(machine.link(second) == result::success && machine.link(second) == result::success && found(), "lié deux fois");

    // Un troisième offre le même nom : il prend la suite du deuxième.
    ModuleFile other;
    other.name = "autre";
    other.code_words = {0xe12f'ff1e};
    other.exports = {{"seven", File::at(File::code, 0)}};
    check(machine.load(third, other) == result::success && found(), "le premier arrivé garde le nom");
    check(machine.field(second, ModuleImage::next_module) == home(third), "trois à la chaîne");
    check(machine.field(third, ModuleImage::previous_module) == home(second), "et retour");
    check(machine.unload(second) == result::success && slot(Wanting::named) == machine.field(third, ModuleImage::code) && slot(Wanting::atexit) == unresolved,
          "l'autre prend la suite");
    check(machine.field(first, ModuleImage::next_module) == home(third), "chaîne refermée");
}

// Un module lu dans les données du programme y reste.
void in_place_test() {
    Machine machine;
    prepare(machine);
    constexpr auto place = call::lists + 2 * page_size;
    const auto size = machine.place(place, computing_module().bytes());
    check(size == page_size, "une page");
    const auto request = [&](std::uint32_t command, std::initializer_list<std::uint32_t> words) { return machine.client.send(*machine.ro, command, words); };
    const auto loaded = request(0x0009'02c2, {place, place, size, buffers, 0, 0x100, buffers + 0x100, 0x100, 1, 0, 0, 0, machine.process});
    check(loaded == result::success, "chargé sur place");
    auto& memory = machine.client.kernel().memory;
    const auto code = machine.word(place + ModuleImage::code);
    check(memory.fixed_code(code) && machine.run(code) == 1040, "et exécuté");
    check(request(0x0005'00c2, {place, 0, place, 0, machine.process}) == result::success && memory.query(place).access == Access::read_write, "puis rendu");
}

void refusal_test() {
    Machine machine;
    const auto bytes = main_program().bytes();
    const auto size = machine.place(files, bytes);
    const auto start = [&](std::uint32_t source, std::uint32_t length, std::uint32_t address, std::uint32_t process) {
        return machine.client.send(*machine.ro, 0x0001'00c2, {source, length, address, 0, process});
    };
    check(start(files, size, home(files), 0x7777) == 0xe161'2ff7, "poignée qui n'est pas un programme");
    constexpr std::uint32_t myself = 0xffff'8001, my_thread = 0xffff'8000;  // poignées qu'un programme n'a pas à demander
    check(start(files, size, home(files), my_thread) == 0xe161'2ff7, "son fil n'est pas un programme");
    check(start(files, size, home(files) + 4, myself) == 0xd901'2ff1, "le programme se désigne lui-même");
    check(start(files, size, home(files) + 4, machine.process) == 0xd901'2ff1, "adresse hors page");
    check(start(files, size - 4, home(files), machine.process) == 0xd901'2ff1, "taille hors page");
    check(result::failed(start(files + 0x20'0000, size, home(files), machine.process)), "fichier sans mémoire");
    check(result::failed(machine.load(first, computing_module())), "aucun module avant le programme");
    check(result::failed(machine.unload(files)) && result::failed(machine.link(files)), "rien à retirer");
    prepare(machine);
    check(machine.start(main_program(), third) == 0xe0a1'2ff9, "déjà commencé");
    check(result::failed(machine.unload(files)), "le programme ne se retire pas");
    check(machine.client.send(*machine.ro, 0x0002'0082, {third, 0x1000, 0, machine.process}) == result::success, "liste d'empreintes");

    // Après un refus, le jeu retrouve son fichier, et les autres modules leurs voisins.
    const auto refused = [&](const std::vector<std::uint8_t>& file, const char* message) {
        const auto length = machine.place(first, file);
        const auto& memory = machine.client.kernel().memory;
        check(result::failed(machine.load(first, length)) && machine.client.word(2) == 0, message);
        check(memory.query(first).access == Access::read_write && memory.query(home(first)).state == PageState::free, "fichier rendu après un refus");
        check(machine.field(files, ModuleImage::next_module) == 0, "chaîne intacte");
    };
    const auto file = computing_module().bytes();
    const auto changed = [&](std::uint32_t place, std::uint32_t value) {
        auto copy = file;
        std::memcpy(copy.data() + place, &value, 4);
        return copy;
    };
    refused(changed(ModuleImage::magic, 0), "pas un module");
    refused(changed(ModuleImage::named_exports + 4, 0x4000'0000), "table hors du module");
    refused(changed(ModuleImage::internal_relocations, 0xffff'fff0), "table avant le module");
    refused(changed(ModuleImage::segments + 4, 17), "trop de segments");
    refused(changed(ModuleImage::file_size, 0x2000), "fichier coupé");
    auto module = computing_module();
    module.zeroed_size = 0x801;
    refused(module.bytes(), "données plus grandes que leur place");
    module = computing_module();
    module.inside.push_back({File::at(File::code, 0), static_cast<Type>(9), File::code});
    refused(module.bytes(), "correction inconnue");
    module = computing_module();
    module.inside.push_back({File::at(File::data, 0x0fff'ff0), Type::absolute, File::code});
    refused(module.bytes(), "correction hors du programme");
    check(machine.load(first, file) == result::success, "le même fichier, entier");
}

// Une console relue a les mêmes modules, et continue de les lier.
void state_test() {
    Machine machine;
    prepare(machine);
    check(machine.load(first, Wanting::file()) == 0 && machine.load(second, offering_module()) == 0, "deux modules");
    const auto state = machine.client.console().save_state();
    Machine copy;
    copy.client.console().load_state(state);
    check(copy.client.console().save_state() == state, "même état");
    const auto wanted = buffers + (first - files) / 8U;
    for (auto* one : {&machine, &copy}) {
        one->ro = one->client.open("ldr:ro");
        check(one->unload(second) == result::success, "module retiré après la lecture");
        check(one->client.read(wanted) == one->field(first, ModuleImage::code) + 4, "import perdu");
    }
    check(machine.client.console().save_state() == copy.client.console().save_state(), "mêmes suites");
}

// Un fichier abîmé n'atteint que la mémoire du programme, et finit toujours.
void damaged_files_test() {
    Machine machine;
    prepare(machine);
    std::mt19937 random{3};
    const std::array files_of{offering_module().bytes(), Wanting::file().bytes()};
    int loaded = 0;
    for (int attempt = 0; attempt < 300; ++attempt) {
        auto file = files_of[random() % files_of.size()];
        for (auto left = 1 + random() % 6; left != 0; --left) {
            const auto place = random() % (random() % 2 != 0 ? ModuleImage::header_size : 0x600U) / 4U * 4U;
            const auto value = static_cast<std::uint32_t>(random() % 3 == 0 ? random() : random() % 0x1200);
            std::memcpy(file.data() + place, &value, 4);
        }
        const auto source = random() % 2 != 0 ? first : second;
        if (machine.load(source, file, random() % 4 != 0) != result::success) continue;
        ++loaded;
        if (random() % 2 != 0) static_cast<void>(machine.unlink(source));
        static_cast<void>(machine.unload(source));
    }
    check(loaded > 30 && loaded < 270, "des fichiers acceptés et des refus");
}

// Le débogueur apprend ainsi les modules du jeu : ce n'est pas un arrêt.
void notice_test() {
    Client client;
    auto& kernel = client.kernel();
    // mov r0, #3 ; svc Break ; ldr r1, =buffer ; str r0, [r1] ; fin du fil
    constexpr std::array<std::uint32_t, 6> code{0xe3a0'0003, 0xef00'003c, 0xe59f'1004, 0xe581'0000, 0xef00'0009, buffer};
    client.write(buffer, 5);
    kernel.memory.poke(call::code + 0xf00, {reinterpret_cast<const std::uint8_t*>(code.data()), sizeof code});
    kernel.create_thread(call::code + 0xf00, 0, heap_end - 0x800, 0x18, 0);
    client.console().run_frame({});
    check(client.read(buffer) == 0, "le programme continue");
}

} // namespace

int main() {
    relocation_test();
    placed_program_test();
    module_test(false);
    module_test(true);
    link_test();
    in_place_test();
    refusal_test();
    state_test();
    damaged_files_test();
    notice_test();
    return 0;
}
