#pragma once

#include "cartridge/program.hpp"
#include "services/request.hpp"
#include "storage/storage.hpp"

#include <cstdint>
#include <memory>
#include <utility>

// Commandes de « fs:USER » qui préparent, décrivent ou effacent la sauvegarde et les
// données supplémentaires.
namespace ravenemu::n3ds {

class SaveCommands {
public:
    SaveCommands(const Program& program, std::shared_ptr<Storage> storage) noexcept
        : storage_(std::move(storage)), title_(static_cast<std::uint32_t>(program.id)), save_size_(program.save_size), on_card_(!program.homebrew) {}
    // Faux si la commande n'est pas de celles-ci.
    [[nodiscard]] bool handle(Request& request);
    // Valeur de contrôle du programme lui-même, dans cet emplacement.
    void set_own_value(Request& request, std::uint32_t slot, std::uint64_t value);
    void get_own_value(Request& request, std::uint32_t slot) const;

private:
    void prepare_save(const SaveArea::Format& format);
    void format_save(Request& request);
    void format_own_save(Request& request);
    void describe(Request& request);
    void create_extra(Request& request);
    void create_extra_without_limit(Request& request);
    Result add_extra(Request& request, const SaveArea::Format& format, std::uint64_t size, Request::Buffer icon);
    void read_icon(Request& request, Request::Buffer buffer);
    void measure_extra(Request& request);
    void list_extra(Request& request);
    void set_secure_value(Request& request);
    void get_secure_value(Request& request);
    [[nodiscard]] const SaveArea* find_extra(const Request& request) const;

    std::shared_ptr<Storage> storage_;
    std::uint32_t title_;      // fin de l'identifiant du programme
    std::uint32_t save_size_;  // annoncée par le programme
    bool on_card_;             // en cartouche
};

} // namespace ravenemu::n3ds
