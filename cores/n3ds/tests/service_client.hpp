#pragma once

#include "call_program.hpp"
#include "check.hpp"
#include "machine/console.hpp"
#include "services/request.hpp"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Parle aux services du système comme le ferait un programme.
namespace ravenemu::n3ds::testing {

using ravenemu::testing::check;

inline constexpr std::uint32_t buffer = heap_begin;               // mémoire du programme pour les échanges
inline constexpr std::uint32_t linear = new_linear_begin;         // et pour les images
inline constexpr std::uint32_t linear_size = 0x10'0000;

inline Program idle_program() {
    auto program = make_call_program({{call::sleep(0xffff'ffff), call::sleep(0xffff'ffff)}, {call::sleep(0xffff'ffff)}});
    std::vector<std::uint8_t> files(0x5000);
    for (std::size_t index = 0; index < files.size(); ++index) files[index] = static_cast<std::uint8_t>(index * 7U >> 3U);
    program.romfs = FileView{files};
    return program;
}

// Une console et un fil du programme, au nom duquel le test parle aux services.
class Client {
public:
    explicit Client(Settings settings = {}, const Program& program = idle_program()) : console_(program, with_log(std::move(settings))) {
        auto& kernel = console_.kernel();
        thread_ = kernel.create_thread(call::entry, call::list(1), heap_end, 0x3f, 0);
        check(kernel.memory.allocate(buffer, 0x1'0000, Access::read_write) == result::success, "mémoire du test");
        auto address = linear;
        check(kernel.memory.allocate_linear(address, linear_size, Access::read_write) == result::success, "mémoire linéaire du test");
        services_ = kernel.ports("srv:");
    }

    // Envoie un message ; rend le code de retour. `command` peut être l'en-tête
    // entier, avec les nombres de paramètres.
    Result send(Service& service, std::uint32_t command, std::initializer_list<std::uint32_t> words = {}) {
        Request request{kernel(), *thread_};
        request.set(0, command > 0xffffU ? command : command << 16U);
        unsigned index = 0;
        for (const auto value : words) request.set(++index, value);
        service.handle(request);
        return word(1);
    }
    [[nodiscard]] std::uint32_t word(unsigned index) { return Request{kernel(), *thread_}.word(index); }
    template <class T>
    [[nodiscard]] std::shared_ptr<T> object(unsigned index) { return Request{kernel(), *thread_}.object<T>(index); }

    // Lien vers un service, par le gestionnaire.
    std::shared_ptr<Service> open(std::string_view name) {
        std::uint32_t text[2]{};
        std::memcpy(text, name.data(), name.size());
        if (send(*services_, 0x5, {text[0], text[1], static_cast<std::uint32_t>(name.size()), 0}) != result::success) return nullptr;
        return object<Session>(3)->service;
    }
    // Tampon où le fil attend une réponse.
    void expect_reply(std::uint32_t address, std::uint32_t size, std::uint32_t index = 0) {
        const auto place = thread_->local_storage + Request::message_offset + 0x100 + index * 8U;
        kernel().memory.space().write(place, size << 14U | 2U);
        kernel().memory.space().write(place + 4U, address);
    }
    // Poignée donnée au programme sur un événement neuf.
    std::pair<std::shared_ptr<Event>, std::uint32_t> new_event() {
        auto event = std::make_shared<Event>(Reset::one_shot);
        const auto handle = kernel().handles.add(event);
        return {std::move(event), handle};
    }
    void write(std::uint32_t address, std::uint32_t value) { kernel().memory.space().write(address, value); }
    [[nodiscard]] std::uint32_t read(std::uint32_t address) { return kernel().memory.space().read<std::uint32_t>(address); }

    [[nodiscard]] Kernel& kernel() { return console_.kernel(); }
    [[nodiscard]] Console& console() { return console_; }
    [[nodiscard]] Service& manager() { return *services_; }
    std::string log;

private:
    Settings with_log(Settings settings) {
        settings.log = [this](std::string_view message) { (log += message) += '\n'; };
        return settings;
    }

    Console console_;
    std::shared_ptr<Thread> thread_;
    std::shared_ptr<Service> services_;
};

} // namespace ravenemu::n3ds::testing
