#include "ppu/geometry/vertex_loader.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

// Fin de la mémoire qui contient cette adresse, à partir d'elle.
std::span<const std::uint8_t> from(PhysicalMemory& memory, std::uint32_t address) noexcept {
    for (const auto& [begin, size] : {std::pair{vram_begin, vram_size}, std::pair{fcram_begin, fcram_size}})
        if (address - begin < size) return memory.range(address, size - (address - begin));
    return {};
}

template <class Value>
void read(const std::uint8_t* bytes, std::uint32_t components, Vector4& output) noexcept {
    for (std::uint32_t component = 0; component < components; ++component) {
        Value value;
        std::memcpy(&value, bytes + component * sizeof(Value), sizeof(Value));
        output[component] = static_cast<float>(value);
    }
}

} // namespace

VertexLoader::VertexLoader(PhysicalMemory& memory, const GpuRegisters& registers, const Attributes& fixed, bool indexed)
    : fixed_(fixed), first_(registers[reg::first_vertex]), indexed_(indexed) {
    const auto high = registers[reg::vertex_format + 1U];
    attribute_count_ = std::min((high >> 28U) + 1U, attribute_limit);
    const auto formats = registers[reg::vertex_format] | std::uint64_t{high} << 32U;
    for (std::uint32_t number = 0; number < attribute_limit; ++number) add_array(memory, registers, number, formats);
    if (indexed) {
        const auto list = registers[reg::index_list];
        index_address_ = (registers[reg::vertex_base] & 0x1fff'fffeU) * 8U + (list & 0x0fff'ffffU);
        indices_ = from(memory, index_address_);
        wide_indices_ = list >> 31U != 0;
    }
}

void VertexLoader::add_array(PhysicalMemory& memory, const GpuRegisters& registers, std::uint32_t number, std::uint64_t formats) {
    const auto* config = &registers[reg::vertex_array + number * 3U];
    const auto components = std::min(config[2] >> 28U, attribute_limit);
    if (components == 0) return;
    auto& array = arrays_[array_count_++];
    array.address = (registers[reg::vertex_base] & 0x1fff'fffeU) * 8U + (config[0] & 0x0fff'ffffU);
    array.bytes = from(memory, array.address);
    array.stride = config[2] >> 16U & 0xffU;
    const auto map = config[1] | std::uint64_t{config[2]} << 32U;
    std::uint32_t offset = 0;
    for (std::uint32_t place = 0; place < components; ++place) {
        const auto attribute = static_cast<std::uint32_t>(map >> (4U * place) & 15U);
        if (attribute >= attribute_limit) {  // de quatre à seize octets sautés
            offset = ((offset + 3U) & ~3U) + (attribute - attribute_limit + 1U) * 4U;
            continue;
        }
        const auto format = static_cast<std::uint32_t>(formats >> (4U * attribute) & 15U);
        const auto type = static_cast<Type>(format & 3U);
        const auto size = type == Type::real ? 4U : type == Type::signed_half ? 2U : 1U;
        const auto count = (format >> 2U) + 1U;
        offset = (offset + size - 1U) & ~(size - 1U);  // aligné sur une composante
        array.elements[array.element_count++] = {static_cast<std::uint8_t>(attribute), type, static_cast<std::uint8_t>(count),
                                                 static_cast<std::uint8_t>(offset)};
        offset += size * count;
        array.extent = offset;
    }
}

void VertexLoader::list_uses(std::uint32_t count, MemoryUses& uses) const {
    if (count == 0) return;
    // Un numéro lu en mémoire peut désigner n'importe quel sommet.
    const auto last = !indexed_ ? std::uint64_t{first_} + count - 1U : wide_indices_ ? 0xffffU : 0xffU;
    const auto add = [&uses](std::uint32_t address, std::size_t available, std::uint64_t size) {
        uses.add({address, address + std::min<std::uint64_t>(available, size)});
    };
    if (indexed_) add(index_address_, indices_.size(), std::uint64_t{count} * (wide_indices_ ? 2U : 1U));
    for (std::uint32_t number = 0; number < array_count_; ++number) {
        const auto& array = arrays_[number];
        add(array.address, array.bytes.size(), last * array.stride + array.extent);
    }
}

std::uint32_t VertexLoader::index(std::uint32_t position) const noexcept {
    if (!indexed_) return first_ + position;
    if (!wide_indices_) return position < indices_.size() ? indices_[position] : 0U;
    const auto place = std::size_t{position} * 2U;
    return place + 1U < indices_.size() ? indices_[place] | std::uint32_t{indices_[place + 1U]} << 8U : 0U;
}

void VertexLoader::load(std::uint32_t index, Attributes& attributes) const noexcept {
    std::copy_n(fixed_.begin(), attribute_count_, attributes.begin());
    for (std::uint32_t number = 0; number < array_count_; ++number) {
        const auto& array = arrays_[number];
        const auto begin = std::uint64_t{index} * array.stride;
        const bool inside = begin + array.extent <= array.bytes.size();
        for (std::uint32_t place = 0; place < array.element_count; ++place) {
            const auto& element = array.elements[place];
            auto& output = attributes[element.attribute];
            output = {0.0F, 0.0F, 0.0F, 1.0F};
            if (!inside) continue;
            const auto* bytes = array.bytes.data() + begin + element.offset;
            switch (element.type) {
            case Type::signed_byte: read<std::int8_t>(bytes, element.components, output); break;
            case Type::unsigned_byte: read<std::uint8_t>(bytes, element.components, output); break;
            case Type::signed_half: read<std::int16_t>(bytes, element.components, output); break;
            case Type::real: read<float>(bytes, element.components, output); break;
            }
        }
    }
}

} // namespace ravenemu::n3ds
