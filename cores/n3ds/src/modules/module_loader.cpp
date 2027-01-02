#include "modules/module_loader.hpp"

#include <span>

namespace ravenemu::n3ds {
namespace {

using Field = ModuleImage::Field;
using SegmentType = ModuleImage::SegmentType;

constexpr Result error(result::Summary summary, std::uint32_t description) noexcept {
    return result::make(result::Level::permanent, summary, result::Module::ro, description);
}
constexpr Result misaligned = error(result::Summary::wrong_argument, result::misaligned_address_value);
static_assert(misaligned == 0xd901'2ff1);
// Sans source publique pour ceux-ci : construits sur le même modèle.
constexpr Result damaged = error(result::Summary::wrong_argument, result::invalid_combination_value);
constexpr Result buffer_too_small = error(result::Summary::wrong_argument, result::out_of_range_value);
constexpr Result not_loaded = error(result::Summary::wrong_argument, result::not_found_value);
constexpr Result not_started = result::make(result::Level::usage, result::Summary::invalid_state, result::Module::ro, result::not_initialized_value);
constexpr Result too_many = error(result::Summary::out_of_resource, result::out_of_memory_value);

// Suit la liste de corrections d'un import, jusqu'à celle qui se dit la dernière.
// `left` borne tout le travail d'un module : ses listes ne se recouvrent pas.
Result relocate_list(ModuleImage& image, std::uint32_t entry, std::uint32_t symbol, std::uint32_t& left) {
    for (; left != 0; --left, entry += 12U) {
        const auto kind = image.word(entry + 4U);
        const auto type = static_cast<RelocationType>(kind & 0xffU);
        if (const auto done = image.relocate_at(image.word(entry), type, symbol, image.word(entry + 8U)); result::failed(done)) return done;
        if ((kind >> 8U & 0xffU) != 0) break;
    }
    return result::success;
}

// Écrit dans un module l'adresse de ce qu'il importe, partout où il s'en sert.
class ImportWriter {
public:
    explicit ImportWriter(ModuleImage image)
        : image_(image), left_(image.table(Field::import_relocations).count),
          unresolved_(image.resolve(image.field(Field::on_unresolved)).value_or(0)) {}

    // La première correction d'une liste retient si ce qu'elle cherche a été trouvé.
    [[nodiscard]] bool found(std::uint32_t list) const noexcept { return (image_.word(list + 4U) & found_flag) != 0; }

    // Une fonction absente mène à celle que le module prévoit pour cela ; tant pis pour
    // les corrections qui ne peuvent pas la viser.
    Result write(std::uint32_t list, std::optional<std::uint32_t> symbol) {
        const auto done = relocate_list(image_, list, symbol.value_or(unresolved_), left_);
        if (symbol && result::failed(done)) return done;
        const auto mark = image_.word(list + 4U);
        image_.set_word(list + 4U, symbol ? mark | found_flag : mark & ~found_flag);
        return result::success;
    }

private:
    static constexpr std::uint32_t found_flag = 1U << 16U;
    ModuleImage image_;
    std::uint32_t left_;
    std::uint32_t unresolved_;
};

} // namespace

ModuleLoader::ModuleLoader(ProcessMemory& memory, const Program& program)
    : memory_(memory), program_segments_{program.code.address, program.read_only.address, program.data.address,
                                         program.data.address + static_cast<std::uint32_t>(program.data.bytes.size())} {}

std::vector<ModuleLoader::Module>::iterator ModuleLoader::find(std::uint32_t address) noexcept {
    return std::ranges::find(modules_, address, [](const Module& module) { return module.place.address; });
}

// --- Mémoire du module ---

Result ModuleLoader::open(const Place& place) {
    if (place.address % page_size != 0 || place.source % page_size != 0 || place.size % page_size != 0) return misaligned;
    if (place.size == 0) return damaged;
    if (modules_.size() == largest_module_count) return too_many;
    // Un jeu peut le laisser où il l'a lu.
    if (place.address != place.source) {
        if (const auto done = memory_.mirror(place.address, place.source, place.size, Access::read_write); result::failed(done)) return done;
    } else if (memory_.pages(place.address, place.size).empty()) return result::invalid_address_state;
    if (image({place, false}).well_formed()) return result::success;
    close({place, false});
    return damaged;
}

void ModuleLoader::close(const Module& module) {
    const auto& [source, address, size] = module.place;
    if (address != source) static_cast<void>(memory_.unmirror(address, source, size));
    else static_cast<void>(memory_.protect(address, size, Access::read_write));
}

// Les pages de code s'exécutent et ne s'écrivent plus.
void ModuleLoader::set_access(ModuleImage& image) {
    const auto count = image.table(Field::segments).count;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto segment = image.segment(index);
        if (segment.type != SegmentType::code || segment.size == 0) continue;
        const auto begin = segment.begin / page_size * page_size;
        static_cast<void>(memory_.protect(begin, static_cast<std::uint32_t>(page_aligned(segment.begin + segment.size - begin)), Access::read_execute));
    }
}

// Le fichier du programme situe ses parties par leur adresse, ou par leur distance au
// début du code ; zéro : à prendre dans l'en-tête du jeu.
void ModuleLoader::place_program_segments(ModuleImage& image) const {
    const auto count = image.table(Field::segments).count;
    const auto code = program_segments_[0];
    // Une partie vide, elle, ne dit rien : elle commence à zéro.
    for (std::uint32_t index = 0; index < count; ++index)
        if (const auto segment = image.segment(index); segment.type == SegmentType::code && segment.begin >= code) return;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto segment = image.segment(index);
        const auto type = static_cast<std::uint32_t>(segment.type);
        if (segment.begin != 0) image.set_segment_begin(index, code + segment.begin);
        else if (type < program_segments_.size()) image.set_segment_begin(index, program_segments_[type]);
    }
}

Result ModuleLoader::check_segments(const ModuleImage& image, const Buffers& buffers) const {
    const auto room = [this](std::uint32_t begin, std::uint32_t size, std::uint32_t wanted) {
        if (wanted == 0) return true;
        if (wanted > size || wanted >= AddressSpace::end) return false;
        const auto in_page = begin % page_size;
        return !memory_.pages(begin - in_page, static_cast<std::uint32_t>(page_aligned(in_page + wanted))).empty();
    };
    const auto data = image.field(Field::data) - image.address();
    const auto count = image.table(Field::segments).count;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto [begin, size, type] = image.segment(index);
        if (type > SegmentType::zeroed) return damaged;
        if (type != SegmentType::zeroed && !image.contains(type == SegmentType::data ? data : begin, size)) return damaged;
        if (type == SegmentType::data && !room(buffers.data, buffers.data_size, size)) return buffer_too_small;
        if (type == SegmentType::zeroed && !room(buffers.zeroed, buffers.zeroed_size, size)) return buffer_too_small;
    }
    return result::success;
}

// Le code et les constantes restent dans le module ; les données vont où le jeu le veut.
void ModuleLoader::place_segments(ModuleImage& image, const Buffers& buffers) const {
    const auto count = image.table(Field::segments).count;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto [begin, size, type] = image.segment(index);
        if (type == SegmentType::code || type == SegmentType::read_only) {
            image.set_segment_begin(index, image.address() + begin);
            continue;
        }
        const auto target = type == SegmentType::data ? buffers.data : buffers.zeroed;
        image.set_segment_begin(index, target);
        std::array<std::uint8_t, page_size> bytes{};
        for (std::uint32_t offset = 0; offset < size; offset += page_size) {
            const auto part = std::span{bytes}.first(std::min(size - offset, page_size));
            if (type == SegmentType::data) memory_.peek(image.field(Field::data) + offset, part);
            memory_.poke(target + offset, part);
        }
    }
}

// Ce qui se corrige sans les autres modules.
Result ModuleLoader::relocate_inside(ModuleImage& image) {
    const auto relocations = image.table(Field::internal_relocations);
    for (std::uint32_t index = 0; index < relocations.count; ++index) {
        const auto entry = relocations.at(index);
        const auto kind = image.word(entry + 4U);
        const auto symbol = image.resolve(kind >> 8U & 0xffU);
        if (!symbol) return damaged;
        if (const auto done = image.relocate_at(image.word(entry), static_cast<RelocationType>(kind & 0xffU), *symbol, image.word(entry + 8U));
            result::failed(done))
            return done;
    }
    // D'autres se comptent depuis une place à part.
    const auto based = image.table(Field::based_relocations);
    auto left = image.table(Field::based_relocation_list).count;
    for (std::uint32_t index = 0; index < based.count; ++index) {
        const auto symbol = image.resolve(image.word(based.at(index) + 4U));
        if (!symbol) return damaged;
        if (const auto done = relocate_list(image, image.word(based.at(index)), *symbol, left); result::failed(done)) return done;
    }
    return result::success;
}

// --- Liens ---

ModuleLoader::Symbol ModuleLoader::export_of(Module& module, const std::string& name) const {
    const auto source = image(module);
    if (!module.exports) {
        const auto table = source.table(Field::named_exports);
        auto& exports = module.exports.emplace();
        exports.reserve(table.count);
        for (std::uint32_t index = 0; index < table.count; ++index)
            exports.emplace(source.text(source.word(table.at(index))), source.word(table.at(index) + 4U));
    }
    const auto found = module.exports->find(name);
    return found == module.exports->end() ? std::nullopt : source.resolve(found->second);
}

ModuleLoader::Symbol ModuleLoader::named_export(Module& importer, const std::string& name, const Search& search) {
    // Le programme appelle ainsi le système ; un module a sa version de cette fonction.
    if (name == "__aeabi_atexit") {
        constexpr auto local = "nnroAeabiAtexit_";
        if (const auto symbol = export_of(importer, local)) return symbol;
        for (auto& module : modules_)
            if (search.covers(module))
                if (const auto symbol = export_of(module, local)) return symbol;
    }
    for (auto& module : modules_)
        if (search.covers(module))
            if (const auto symbol = export_of(module, name)) return symbol;
    return std::nullopt;
}

const ModuleLoader::Module* ModuleLoader::named_module(const std::string& name, const Search& search) const {
    const auto found = std::ranges::find_if(modules_, [&](const Module& module) {
        const auto source = image(module);
        return search.covers(module) && source.text(source.field(Field::module_name)) == name;
    });
    return found == modules_.end() ? nullptr : &*found;
}

template <class Visit>
Result ModuleLoader::each_import(Module& importer, Visit visit) {
    const auto target = image(importer);
    const auto named = target.table(Field::named_imports);
    for (std::uint32_t index = 0; index < named.count; ++index) {
        const auto entry = named.at(index);
        const auto done = visit(target.word(entry + 4U), [&](const Search& search) {
            return named_export(importer, target.text(target.word(entry)), search);
        });
        if (result::failed(done)) return done;
    }

    // Le reste se cherche dans un module nommé : par son numéro, ou par sa place.
    const auto each = [&](Field table, std::uint32_t entry, const std::string& name, auto symbol_in) -> Result {
        const auto imports = target.table(table);
        const auto first = (target.word(entry) - imports.begin) / imports.entry_size;
        const auto count = std::min(target.word(entry + 4U), first < imports.count ? imports.count - first : 0U);
        for (std::uint32_t index = 0; index < count; ++index) {
            const auto item = imports.at(first + index);
            const auto done = visit(target.word(item + 4U), [&](const Search& search) -> Symbol {
                const auto* module = named_module(name, search);
                return module ? symbol_in(image(*module), target.word(item)) : std::nullopt;
            });
            if (result::failed(done)) return done;
        }
        return result::success;
    };
    const auto by_number = [](const ModuleImage& source, std::uint32_t number) -> Symbol {
        const auto exports = source.table(Field::indexed_exports);
        return number < exports.count ? source.resolve(source.word(exports.at(number))) : std::nullopt;
    };
    const auto by_place = [](const ModuleImage& source, std::uint32_t tag) { return source.resolve(tag); };
    const auto exporters = target.table(Field::import_modules);
    for (std::uint32_t index = 0; index < exporters.count; ++index) {
        const auto entry = exporters.at(index);
        const auto name = target.text(target.word(entry));
        if (const auto done = each(Field::indexed_imports, entry + 4U, name, by_number); result::failed(done)) return done;
        if (const auto done = each(Field::anonymous_imports, entry + 12U, name, by_place); result::failed(done)) return done;
    }
    return result::success;
}

Result ModuleLoader::link_imports(Module& importer) {
    ImportWriter writer{image(importer)};
    return each_import(importer, [&](std::uint32_t list, const auto& find) { return writer.write(list, find(Search{})); });
}

Result ModuleLoader::offer(const Module& added) {
    for (auto& importer : modules_) {
        if (&importer == &added) continue;
        ImportWriter writer{image(importer)};
        const auto done = each_import(importer, [&](std::uint32_t list, const auto& find) -> Result {
            if (writer.found(list)) return result::success;
            const auto symbol = find(Search{&added, nullptr});
            return symbol ? writer.write(list, symbol) : result::success;
        });
        if (result::failed(done)) return done;
    }
    return result::success;
}

void ModuleLoader::withdraw(const Module& removed) {
    for (auto& importer : modules_) {
        if (&importer == &removed) continue;
        ImportWriter writer{image(importer)};
        static_cast<void>(each_import(importer, [&](std::uint32_t list, const auto& find) -> Result {
            // Seul change ce qui venait de ce module.
            if (writer.found(list) && find(Search{&removed, nullptr})) static_cast<void>(writer.write(list, find(Search{nullptr, &removed})));
            return result::success;
        }));
    }
}

// Chaque en-tête cite le module d'avant et celui d'après.
void ModuleLoader::chain() noexcept {
    for (std::size_t index = 0; index < modules_.size(); ++index) {
        auto module = image(modules_[index]);
        module.set_field(Field::previous_module, index != 0 ? modules_[index - 1U].place.address : 0);
        module.set_field(Field::next_module, index + 1U < modules_.size() ? modules_[index + 1U].place.address : 0);
    }
}

// --- Opérations ---

Result ModuleLoader::start(const Place& place) {
    if (const auto done = open(place); result::failed(done)) return done;
    modules_.push_back({place, true});
    auto program = image(modules_.back());
    program.place_tables();
    place_program_segments(program);
    program.set_field(Field::fixed_size, place.size);
    chain();
    return result::success;
}

void ModuleLoader::stop() {
    while (modules_.size() > 1U) unload(modules_.back().place.address);
    if (modules_.empty()) return;
    image(modules_.front()).restore_tables();
    close(modules_.front());
    modules_.clear();
}

Result ModuleLoader::load(const Place& place, const Buffers& buffers, bool linked, bool fixed) {
    if (!started()) return not_started;
    if (const auto done = open(place); result::failed(done)) return done;
    auto added = image({place, linked});
    added.place_tables();
    if (const auto done = check_segments(added, buffers); result::failed(done)) {
        added.restore_tables();
        close({place, linked});
        return done;
    }
    place_segments(added, buffers);
    modules_.push_back({place, linked});
    chain();
    auto done = relocate_inside(added);
    if (!result::failed(done)) done = link_imports(modules_.back());
    if (!result::failed(done) && linked) done = offer(modules_.back());
    if (result::failed(done)) {
        static_cast<void>(unload(place.address));
        return done;
    }
    added.set_field(Field::fixed_size, place.size);
    if (fixed) added.set_field(Field::magic, ModuleImage::fixed_magic);
    set_access(added);
    return result::success;
}

// Le fichier redevient tel que le jeu l'a lu : il peut le charger de nouveau.
Result ModuleLoader::unload(std::uint32_t address) {
    const auto found = find(address);
    if (found == modules_.end() || found == modules_.begin()) return not_loaded;
    if (found->linked) withdraw(*found);
    const auto removed = std::move(*found);
    modules_.erase(found);
    auto module = image(removed);
    const auto count = module.table(Field::segments).count;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto [begin, size, type] = module.segment(index);
        if (type == SegmentType::zeroed) module.set_segment_begin(index, 0);
        else module.set_segment_begin(index, (type == SegmentType::data ? module.field(Field::data) : begin) - address);
    }
    module.restore_tables();
    module.set_field(Field::magic, ModuleImage::file_magic);
    for (const auto field : {Field::next_module, Field::previous_module, Field::fixed_size}) module.set_field(field, 0);
    chain();
    close(removed);
    return result::success;
}

Result ModuleLoader::link(std::uint32_t address) {
    const auto found = find(address);
    if (found == modules_.end()) return not_loaded;
    if (found->linked) return result::success;
    found->linked = true;
    return offer(*found);
}

Result ModuleLoader::unlink(std::uint32_t address) {
    const auto found = find(address);
    if (found == modules_.end() || found == modules_.begin()) return not_loaded;
    if (found->linked) withdraw(*found);
    found->linked = false;
    return result::success;
}

} // namespace ravenemu::n3ds
