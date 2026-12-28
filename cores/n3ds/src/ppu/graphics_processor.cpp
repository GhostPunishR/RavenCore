#include "ppu/graphics_processor.hpp"

#include <cstring>
#include <utility>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

// En une image, la console traite au plus treize millions de pixels, dix-huit millions
// d'instructions de ses programmes et un quart de million de sommets.
constexpr std::uint64_t list_work = 1ULL << 26U;
constexpr std::uint32_t word_work = 4;

[[nodiscard]] std::uint32_t word(std::span<const std::uint8_t> list, std::size_t index) noexcept {
    std::uint32_t value = 0;
    std::memcpy(&value, list.data() + index * 4U, 4);
    return value;
}

} // namespace

GraphicsProcessor::GraphicsProcessor(PhysicalMemory& memory, unsigned drawing_helpers)
    : memory_(memory), rasterizer_(memory, registers_, budget_, drawing_helpers) {}

bool GraphicsProcessor::run(std::uint32_t address, std::uint32_t size) {
    budget_.left = list_work;
    rasterizer_.forget_textures();
    const auto list = open_list(address, size & ~7U);
    if (list.empty()) return size == 0;
    const bool complete = execute(list);
    rasterizer_.finish();
    return complete;
}

std::span<const std::uint8_t> GraphicsProcessor::open_list(std::uint32_t address, std::uint32_t size) {
    rasterizer_.read_list({address, std::uint64_t{address} + size});
    return memory_.range(address, size);
}

bool GraphicsProcessor::execute(std::span<const std::uint8_t> list) {
    std::size_t place = 0;
    while (!budget_.spent() && place + 2U <= list.size() / 4U) {
        // Premier paramètre, en-tête, puis les paramètres suivants, complétés à huit octets.
        const auto first = word(list, place);
        const auto header = word(list, place + 1U);
        place += 2;
        const auto extra = header >> 20U & 0xffU;
        if (place + extra > list.size() / 4U) return false;
        const auto mask = header >> 16U & 15U;
        const bool following = header >> 31U != 0;
        auto number = header & 0xffffU;
        if (number == reg::finish) return true;
        jump_ = 0;
        budget_.spend((extra + 1U) * word_work);
        write(number, first, mask);
        for (std::uint32_t index = 0; index < extra && jump_ == 0; ++index) {
            if (following) ++number;
            write(number, word(list, place + index), mask);
        }
        place += (extra + 1U) & ~1U;
        if (jump_ == 0) continue;
        const auto target = jump_ - 1U;
        list = open_list((registers_[reg::list_address + target] & 0x1fff'ffffU) << 3U, (registers_[reg::list_size + target] & 0x1f'ffffU) << 3U);
        place = 0;
        if (list.empty()) return false;
    }
    return true;
}

void GraphicsProcessor::write(std::uint32_t number, std::uint32_t value, std::uint32_t byte_mask) {
    if (number >= reg::count) return;
    std::uint32_t bits = 0;
    for (std::uint32_t byte = 0; byte < 4; ++byte)
        if ((byte_mask >> byte & 1U) != 0) bits |= 0xffU << (8U * byte);
    auto& target = registers_[number];
    target = (target & ~bits) | (value & bits);
    if (number == reg::list_jump || number == reg::list_jump + 1U) jump_ = number - reg::list_jump + 1U;
    rasterizer_.write(number, target);
    // Les tables se remplissent à la suite : le rang avance après chaque valeur.
    const auto advance = [this, number](std::uint32_t data, std::uint32_t index, std::uint32_t entries) {
        if (number - data >= 8U) return;
        auto& place = registers_[index];
        place = (place & ~(entries - 1U)) | ((place + 1U) & (entries - 1U));
    };
    advance(reg::fog_data, reg::fog_index, 128);
    advance(reg::procedural_data, reg::procedural_index, 256);
    advance(reg::lighting_data, reg::lighting_index, 256);
    geometry_.write(number, target);
}

} // namespace ravenemu::n3ds
