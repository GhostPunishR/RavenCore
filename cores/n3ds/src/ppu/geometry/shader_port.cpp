#include "ppu/geometry/shader_port.hpp"

#include "ppu/small_float.hpp"

#include <bit>

namespace ravenemu::n3ds {

Vector4 unpack_float24(const std::array<std::uint32_t, 4>& words) noexcept {
    return {float24(words[2] & 0xff'ffffU), float24((words[1] & 0xffffU) << 8U | words[2] >> 24U),
            float24((words[0] & 0xffU) << 16U | words[1] >> 16U), float24(words[0] >> 8U)};
}

void ShaderPort::write(std::uint32_t offset, std::uint32_t value) noexcept {
    if (offset == 0x00) unit.booleans = value & 0xffffU;
    else if (offset >= 0x01 && offset < 0x05)
        unit.integers[offset - 0x01U] = {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8U),
                                         static_cast<std::uint8_t>(value >> 16U)};
    else if (offset == 0x10) {
        constant_index_ = value & 0xffU;
        constant_float32_ = value >> 31U != 0;
        word_count_ = 0;
    } else if (offset >= 0x11 && offset < 0x19) write_constant(value);
    else if (offset == 0x1b) code_index_ = value & 0xfffU;
    else if (offset >= 0x1c && offset < 0x24) unit.write_code(code_index_++, value);
    else if (offset == 0x25) descriptor_index_ = value & 0xfffU;
    else if (offset >= 0x26 && offset < 0x2e) unit.write_descriptor(descriptor_index_++, value);
}

void ShaderPort::write_constant(std::uint32_t value) noexcept {
    words_[word_count_++] = value;
    if (word_count_ < (constant_float32_ ? 4U : 3U)) return;
    word_count_ = 0;
    const auto index = constant_index_++;
    if (index >= ShaderUnit::constant_count) return;
    unit.constant(index) = constant_float32_
                               ? Vector4{std::bit_cast<float>(words_[3]), std::bit_cast<float>(words_[2]),
                                         std::bit_cast<float>(words_[1]), std::bit_cast<float>(words_[0])}
                               : unpack_float24(words_);
}

} // namespace ravenemu::n3ds
