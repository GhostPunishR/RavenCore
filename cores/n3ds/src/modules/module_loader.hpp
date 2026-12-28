#pragma once

#include "cartridge/program.hpp"
#include "kernel/process_memory.hpp"
#include "modules/module_image.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Les modules de code que le jeu a chargés, et leurs liens : chacun cite par leur nom,
// leur numéro ou leur place des fonctions et des données des autres (3dbrew, « RO
// Services » et « CRO0 »). Le premier de la liste décrit le programme lui-même.
namespace ravenemu::n3ds {

class ModuleLoader {
public:
    // Où le jeu a lu le fichier, et où il veut voir le module.
    struct Place {
        std::uint32_t source{};
        std::uint32_t address{};
        std::uint32_t size{};
    };
    // Mémoire du jeu pour les données du module, initiales et nulles.
    struct Buffers {
        std::uint32_t data{};
        std::uint32_t data_size{};
        std::uint32_t zeroed{};
        std::uint32_t zeroed_size{};
    };

    ModuleLoader(ProcessMemory& memory, const Program& program);

    [[nodiscard]] bool started() const noexcept { return !modules_.empty(); }
    Result start(const Place& place);
    void stop();
    // `linked` : les autres modules voient aussitôt ce qu'il exporte.
    Result load(const Place& place, const Buffers& buffers, bool linked, bool fixed);
    Result unload(std::uint32_t address);
    Result link(std::uint32_t address);
    Result unlink(std::uint32_t address);

    // Les modules eux-mêmes sont dans la mémoire du jeu.
    template <class Archive>
    void serialize(Archive& archive) {
        archive.dynamic(modules_, largest_module_count);
        for (auto& module : modules_) {
            const auto inside = [&module](std::uint32_t begin) {
                return begin % page_size == 0 && begin < AddressSpace::end && module.place.size <= AddressSpace::end - begin;
            };
            archive.require(module.place.size % page_size == 0 && inside(module.place.address) && inside(module.place.source));
        }
    }

private:
    static constexpr std::size_t largest_module_count = 1024;

    struct Module {
        Place place;
        bool linked{};
        // Ce qu'il exporte par nom, relevé à la première recherche.
        std::optional<std::unordered_map<std::string, std::uint32_t>> exports{};

        template <class Archive>
        void serialize(Archive& archive) {
            archive(place.source, place.address, place.size, linked);
            if constexpr (Archive::loading) exports.reset();
        }
    };
    // Où chercher ce que nomme un module : chez tous ceux qui sont liés, sauf `without`,
    // ou chez `only`.
    struct Search {
        const Module* only{};
        const Module* without{};
        [[nodiscard]] bool covers(const Module& module) const noexcept {
            return module.linked && &module != without && (only == nullptr || &module == only);
        }
    };
    using Symbol = std::optional<std::uint32_t>;

    [[nodiscard]] ModuleImage image(const Module& module) const noexcept { return {memory_, module.place.address, module.place.size}; }
    [[nodiscard]] std::vector<Module>::iterator find(std::uint32_t address) noexcept;
    [[nodiscard]] Symbol export_of(Module& module, const std::string& name) const;
    [[nodiscard]] Symbol named_export(Module& importer, const std::string& name, const Search& search);
    [[nodiscard]] const Module* named_module(const std::string& name, const Search& search) const;

    Result open(const Place& place);
    void close(const Module& module);
    void set_access(ModuleImage& image);
    void place_program_segments(ModuleImage& image) const;
    [[nodiscard]] Result check_segments(const ModuleImage& image, const Buffers& buffers) const;
    void place_segments(ModuleImage& image, const Buffers& buffers) const;
    [[nodiscard]] static Result relocate_inside(ModuleImage& image);

    // Appelle `visit(liste de corrections, chercheur)` pour chaque chose qu'un module
    // importe ; `chercheur(où)` rend son adresse. S'arrête au premier échec.
    template <class Visit>
    Result each_import(Module& importer, Visit visit);
    // Un module neuf cherche tout ce qu'il importe.
    Result link_imports(Module& importer);
    // Les autres prennent chez un module ce qui leur manquait ; ou le perdent.
    Result offer(const Module& added);
    void withdraw(const Module& removed);
    void chain() noexcept;

    ProcessMemory& memory_;
    std::array<std::uint32_t, 4> program_segments_;  // dans l'ordre de ModuleImage::SegmentType
    std::vector<Module> modules_;
};

} // namespace ravenemu::n3ds
