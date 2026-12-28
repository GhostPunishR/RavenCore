#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace ravenemu::n3ds {

std::string Request::name(unsigned index) const {
    std::string text;
    for (unsigned position = 0; position < 8; ++position) {
        const auto character = space().read<std::uint8_t>(message_ + index * 4U + position);
        if (character == 0) break;
        text += static_cast<char>(character);
    }
    return text;
}

void Request::set_handles(unsigned index, std::initializer_list<std::shared_ptr<Object>> objects) {
    constexpr std::uint32_t moved = 0x10;
    set(index, static_cast<std::uint32_t>(objects.size() - 1U) << 26U | moved);
    for (const auto& object : objects) {
        const auto handle = object ? kernel_.handles.add(object) : 0U;
        if (object && handle == 0) set(1, result::out_of_handles);
        set(++index, handle);
    }
}

Request::Buffer Request::reply_buffer(unsigned index) const {
    const auto descriptor = message_ + reply_buffers_offset + index * 8U;
    return {space().read<std::uint32_t>(descriptor + 4U), space().read<std::uint32_t>(descriptor) >> 14U};
}

std::uint32_t Request::write(Buffer buffer, std::span<const std::uint8_t> bytes) {
    const auto size = std::min<std::size_t>(buffer.size, bytes.size());
    space().write_bytes(buffer.address, bytes.first(size));
    return static_cast<std::uint32_t>(size);
}

std::vector<std::uint8_t> Request::read(std::uint32_t address, std::uint32_t size) const {
    // La taille vient du programme : on vérifie la plage avant de réserver.
    if (!space().readable(address, size)) throw MemoryFault(address, Access::read);
    std::vector<std::uint8_t> bytes(size);
    space().read_bytes(address, bytes);
    return bytes;
}

void Request::clear(Buffer buffer) {
    static constexpr std::array<std::uint8_t, 0x100> zeros{};
    for (std::uint32_t done = 0; done < buffer.size;) {
        const auto count = std::min<std::uint32_t>(buffer.size - done, zeros.size());
        space().write_bytes(buffer.address + done, std::span{zeros}.first(count));
        done += count;
    }
}

std::shared_ptr<Event> Request::completion_event() const {
    constexpr std::uint32_t process_id = 0x20, handles_mask = 0x3ff'ffef;  // descripteurs
    const auto simple = header() >> 6U & 0x3fU, translated = header() & 0x3fU;
    for (auto index = simple + 1U; index < simple + translated; index += 2) {
        if (word(index) == process_id) continue;
        return (word(index) & handles_mask) == 0 ? object<Event>(index + 1U) : nullptr;
    }
    return nullptr;
}

void Request::finish_at_once() {
    const auto event = completion_event();
    reply(result::success);
    if (event) kernel_.signal(*event);
}

void Request::unsupported(std::string_view service) {
    std::array<char, 96> text{};
    std::snprintf(text.data(), text.size(), "%.*s : commande 0x%08x non prise en charge", static_cast<int>(service.size()),
                  service.data(), static_cast<unsigned>(header()));
    kernel_.log(text.data());
    constexpr auto unknown_header = result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::os, 0x2f);
    set(0, 1U << 6U);
    set(1, unknown_header);
}

} // namespace ravenemu::n3ds
