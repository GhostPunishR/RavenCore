#include "ppu/geometry/geometry_pipeline.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

constexpr std::uint32_t immediate_index = 15;
constexpr std::uint32_t program_limit = 1U << 20U;
constexpr std::uint32_t vertex_work = 16;  // lecture et assemblage d'un sommet, en instructions

[[nodiscard]] std::uint32_t input_register(const GpuRegisters& registers, std::uint32_t program, std::uint32_t input) noexcept {
    return registers[program + ShaderPort::input_order + input / 8U] >> (4U * (input % 8U)) & 15U;
}

} // namespace

// --- Registres ---

void GeometryPipeline::write(std::uint32_t number, std::uint32_t value) {
    if (number >= reg::vertex_program && number < reg::vertex_program + reg::program_size) {
        vertex_port_.write(number - reg::vertex_program, value);
        // Sans programme de primitives, son processeur sert de quatrième processeur de
        // sommets et reçoit les mêmes réglages.
        if ((registers_[reg::separate_geometry] & 1U) == 0) geometry_port_.write(number - reg::vertex_program, value);
        return;
    }
    if (number >= reg::geometry_program && number < reg::geometry_program + reg::program_size)
        return geometry_port_.write(number - reg::geometry_program, value);
    switch (number) {
    case reg::draw_arrays: return draw(false);
    case reg::draw_elements: return draw(true);
    case reg::primitive_restart: return restart();
    case reg::fixed_attribute_index:
        fixed_word_count_ = 0;
        immediate_count_ = 0;
        if ((value & 15U) == immediate_index) prepare_outputs();
        return;
    case reg::fixed_attribute_data:
    case reg::fixed_attribute_data + 1U:
    case reg::fixed_attribute_data + 2U: return write_fixed_attribute(value);
    default: return;
    }
}

void GeometryPipeline::restart() {
    assembler_.restart();
    geometry_input_count_ = 0;
    geometry_vertex_count_ = 0;
}

// Trois mots donnent un attribut : une valeur fixe, ou un attribut du sommet que le
// programme dessine en écrivant lui-même ses données dans la liste.
void GeometryPipeline::write_fixed_attribute(std::uint32_t value) {
    fixed_words_[fixed_word_count_++] = value;
    if (fixed_word_count_ < 3) return;
    fixed_word_count_ = 0;
    const auto attribute = unpack_float24(fixed_words_);
    const auto index = registers_[reg::fixed_attribute_index] & 15U;
    if (index < fixed_.size()) {
        fixed_[index] = attribute;
        return;
    }
    if (index != immediate_index) return;
    immediate_[immediate_count_++] = attribute;
    const auto count = std::min((registers_[reg::attribute_count] & 15U) + 1U, VertexLoader::attribute_limit);
    if (immediate_count_ < count) return;
    immediate_count_ = 0;
    shade(immediate_, count);
    submit();
}

// --- Tracés ---

void GeometryPipeline::prepare_outputs() {
    mapping_count_ = 0;
    const auto outputs = std::min(registers_[reg::output_count] & 7U, 7U);
    for (std::uint32_t output = 0; output < outputs; ++output)
        for (std::uint32_t component = 0; component < 4; ++component) {
            const auto semantic = registers_[reg::output_map + output] >> (8U * component) & 31U;
            if (semantic < semantic::count)
                mappings_[mapping_count_++] = {static_cast<std::uint8_t>(output), static_cast<std::uint8_t>(component),
                                               static_cast<std::uint8_t>(semantic)};
        }
    for (auto& cached : cache_) cached.valid = false;
}

void GeometryPipeline::draw(bool indexed) {
    prepare_outputs();
    const VertexLoader loader{memory_, registers_, fixed_, indexed};
    const auto count = registers_[reg::vertex_count];
    reads_.clear();
    loader.list_uses(count, reads_);
    target_.begin(reads_);
    const bool geometry = has_geometry_program();
    if (geometry && (registers_[reg::geometry_mode] & 3U) == 1) return draw_variable_primitives(loader, count);

    // Sous trois sommets, aucun triangle : préparer le tracé serait inutile.
    if (!geometry && count >= 3 && target_.keeps_vertices()) return draw_ahead(loader, count);
    draw_each(loader, 0, count);
}

void GeometryPipeline::draw_each(const VertexLoader& loader, std::uint32_t position, std::uint32_t count) {
    const bool geometry = has_geometry_program();
    const auto kind = primitive();
    VertexLoader::Attributes attributes{};
    for (; position < count && !budget_.spent(); ++position) {
        budget_.spend(vertex_work);
        const auto index = loader.index(position);
        if (geometry) {
            loader.load(index, attributes);
            shade(attributes, loader.attribute_count());
            submit();
            continue;
        }
        // Les triangles voisins partagent leurs sommets : ceux qui viennent de servir
        // ne repassent pas dans le programme.
        auto& cached = cache_[index % cache_.size()];
        if (!cached.valid || cached.index != index) {
            loader.load(index, attributes);
            shade(attributes, loader.attribute_count());
            cached = {index, true, to_vertex(shaded_)};
        }
        assembler_.push(cached.vertex, kind);
    }
}

// Chaque lot réunit les sommets qui manquent aux positions suivantes. Une fois calculés,
// ces positions se reprennent dans l'ordre, comme si chacun venait de l'être.
void GeometryPipeline::draw_ahead(const VertexLoader& loader, std::uint32_t count) {
    constexpr std::uint8_t known = ShaderBatch::lanes;  // le sommet vient de servir
    struct Position {
        std::uint32_t index{};
        std::uint8_t lane{};
    };
    std::array<Position, 64> window;
    std::array<std::uint32_t, std::tuple_size_v<decltype(cache_)>> expected;  // sommets qu'aura la réserve
    std::array<bool, std::tuple_size_v<decltype(cache_)>> filled{};

    std::array<Vertex, ShaderBatch::lanes> vertices;

    const auto kind = primitive();
    const auto entry = registers_[reg::vertex_program + ShaderPort::entry] & 0xfffU;
    const auto attribute_count = loader.attribute_count();
    std::array<std::uint32_t, VertexLoader::attribute_limit> inputs{};
    for (std::uint32_t input = 0; input < attribute_count; ++input) inputs[input] = input_register(registers_, reg::vertex_program, input);
    VertexLoader::Attributes attributes{};
    batch_.begin();
    for (std::uint32_t position = 0; position < count && !budget_.spent();) {
        std::uint32_t size = 0;
        std::uint8_t lanes = 0;
        for (; size < window.size() && position + size < count; ++size) {
            const auto index = loader.index(position + size);
            const auto place = index % expected.size();
            if (filled[place] && expected[place] == index) {
                window[size] = {index, known};
                continue;
            }
            if (lanes == ShaderBatch::lanes) break;
            expected[place] = index;
            filled[place] = true;
            loader.load(index, attributes);
            for (std::uint32_t input = 0; input < attribute_count; ++input) batch_.load(inputs[input], lanes, attributes[input]);
            window[size] = {index, lanes++};
        }
        if (lanes != 0) {
            if (!batch_.run(entry, lanes)) return draw_each(loader, position, count);
            collect({vertices.data(), lanes});
        }
        for (std::uint32_t done = 0; done < size && !budget_.spent(); ++done) {
            const auto [index, lane] = window[done];
            auto& cached = cache_[index % cache_.size()];
            std::uint32_t work = vertex_work;
            if (lane != known) {
                work += batch_.instructions(lane);
                // Ce programme épuise le travail permis avant de finir.
                if (budget_.left <= work) return draw_each(loader, position + done, count);
                cached = {index, true, vertices[lane]};
            }
            budget_.spend(work);
            assembler_.push(cached.vertex, kind);
        }
        position += size;
    }
}

void GeometryPipeline::collect(std::span<Vertex> vertices) noexcept {
    std::array<std::uint8_t, std::tuple_size_v<Outputs>> numbers{};  // sortie que `pack` met à cette place
    std::uint32_t count = 0;
    for (std::uint8_t output = 0; output < numbers.size(); ++output)
        if ((registers_[reg::vertex_program + ShaderPort::output_mask] >> output & 1U) != 0) numbers[count++] = output;
    for (auto& vertex : vertices) vertex = to_vertex({});
    for (std::uint32_t index = 0; index < mapping_count_; ++index) {
        const auto& mapping = mappings_[index];
        if (mapping.output >= count) continue;
        const auto& values = batch_.output(numbers[mapping.output], mapping.component);
        for (std::size_t lane = 0; lane < vertices.size(); ++lane) vertices[lane][mapping.semantic] = values[lane];
    }
}

// Chaque primitive commence dans la liste par son nombre de sommets. Les premiers
// donnent tous leurs attributs, les suivants leur seule position.
void GeometryPipeline::draw_variable_primitives(const VertexLoader& loader, std::uint32_t count) {
    const auto complete = (registers_[reg::geometry_variable] & 31U) + 1U;
    VertexLoader::Attributes attributes{};
    for (std::uint32_t position = 0; position < count && !budget_.spent();) {
        const auto vertices = loader.index(position++);
        const auto size = static_cast<float>(vertices);
        geometry_port_.unit.constant(0) = {size, size, size, size};
        std::uint32_t constant = 1;
        for (std::uint32_t vertex = 0; vertex < vertices && position < count && !budget_.spent(); ++vertex) {
            budget_.spend(vertex_work);
            loader.load(loader.index(position++), attributes);
            shade(attributes, loader.attribute_count());
            const auto kept = vertex < complete ? shaded_count_ : 1U;
            for (std::uint32_t output = 0; output < kept && constant < ShaderUnit::constant_count; ++output)
                geometry_port_.unit.constant(constant++) = shaded_[output];
        }
        run_geometry_program();
    }
}

// --- Programmes ---

void GeometryPipeline::run(ShaderPort& port, std::uint32_t registers, EmissionTarget* target) {
    const auto limit = static_cast<std::uint32_t>(std::min<std::uint64_t>(budget_.left, program_limit));
    const auto used = port.unit.run(registers_[registers + ShaderPort::entry] & 0xfffU, limit, target);
    // Un programme qui ne finit pas emporte tout : le reste de la liste ne vaut pas mieux.
    budget_.spend(used == limit ? budget_.left : used);
}

std::uint32_t GeometryPipeline::pack(const ShaderOutputs& outputs, std::uint32_t mask, Outputs& packed) noexcept {
    std::uint32_t count = 0;
    for (std::uint32_t output = 0; output < outputs.size(); ++output)
        if ((mask >> output & 1U) != 0) packed[count++] = outputs[output];
    return count;
}

void GeometryPipeline::shade(const VertexLoader::Attributes& attributes, std::uint32_t count) {
    // La console répartit les sommets entre quatre processeurs : aucun programme ne peut
    // compter sur ce que le précédent a laissé. Ici, il part toujours de zéro.
    vertex_port_.unit.clear_registers();
    shaded_ = {};
    for (std::uint32_t input = 0; input < count; ++input)
        vertex_port_.unit.input(input_register(registers_, reg::vertex_program, input)) = attributes[input];
    run(vertex_port_, reg::vertex_program, nullptr);
    shaded_count_ = pack(vertex_port_.unit.outputs(), registers_[reg::vertex_program + ShaderPort::output_mask], shaded_);
}

// Envoie le sommet calculé à l'assemblage ou au programme de primitives.
void GeometryPipeline::submit() {
    if (!has_geometry_program())
        return assembler_.push(to_vertex(shaded_), primitive());
    const auto mode = registers_[reg::geometry_mode];
    if ((mode & 3U) == 2) {
        // Nombre fixe de sommets, posés dans les constantes du programme.
        const auto vertices = (mode >> 8U & 15U) + 1U;
        const auto stride = (mode >> 12U & 15U) + 1U;
        const auto first = (mode >> 16U & 0x7fU) + geometry_vertex_count_ * stride;
        for (std::uint32_t output = 0; output < std::min(stride, shaded_count_); ++output)
            if (first + output < ShaderUnit::constant_count) geometry_port_.unit.constant(first + output) = shaded_[output];
        if (++geometry_vertex_count_ < vertices) return;
        geometry_vertex_count_ = 0;
        return run_geometry_program();
    }
    // Les sorties se suivent dans les entrées du programme jusqu'à les remplir.
    const auto inputs = (registers_[reg::geometry_program + ShaderPort::inputs] & 15U) + 1U;
    for (std::uint32_t output = 0; output < shaded_count_; ++output) {
        geometry_port_.unit.input(input_register(registers_, reg::geometry_program, geometry_input_count_)) = shaded_[output];
        if (++geometry_input_count_ < inputs) continue;
        geometry_input_count_ = 0;
        run_geometry_program();
    }
}

void GeometryPipeline::run_geometry_program() { run(geometry_port_, reg::geometry_program, this); }

void GeometryPipeline::emit(const ShaderOutputs& outputs, Emission emission) {
    Outputs packed{};
    pack(outputs, registers_[reg::geometry_program + ShaderPort::output_mask], packed);
    emitted_[emission.vertex] = to_vertex(packed);
    if (!emission.primitive) return;
    if (emission.reversed) target_.triangle(emitted_[1], emitted_[0], emitted_[2]);
    else target_.triangle(emitted_[0], emitted_[1], emitted_[2]);
}

Vertex GeometryPipeline::to_vertex(const Outputs& outputs) const noexcept {
    Vertex vertex{};
    vertex[semantic::position + 3U] = 1.0F;
    for (std::uint32_t index = 0; index < mapping_count_; ++index) {
        const auto& mapping = mappings_[index];
        vertex[mapping.semantic] = outputs[mapping.output][mapping.component];
    }
    return vertex;
}

} // namespace ravenemu::n3ds
