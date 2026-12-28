#pragma once

#include "storage/storage.hpp"

#include <cstdint>
#include <memory>

// Commandes de « fs:USER » qui préparent, décrivent ou effacent la sauvegarde et les
// données supplémentaires.
namespace ravenemu::n3ds {

class Request;

class SaveCommands {
public:
    explicit SaveCommands(std::shared_ptr<Storage> storage) noexcept : storage_(std::move(storage)) {}
    // Faux si la commande n'est pas de celles-ci.
    [[nodiscard]] bool handle(Request& request);

private:
    void format_save(Request& request);
    void describe(Request& request);
    void create_extra(Request& request);
    void read_icon(Request& request);
    void measure_extra(Request& request);
    void list_extra(Request& request);
    void set_secure_value(Request& request);
    void get_secure_value(Request& request);
    [[nodiscard]] const SaveArea* find_extra(const Request& request) const;

    std::shared_ptr<Storage> storage_;
};

} // namespace ravenemu::n3ds
