#pragma once

#include "cartridge/file_view.hpp"
#include "services/service.hpp"

#include <cstdint>

// « fs:USER », les fichiers. Seuls ceux du programme (RomFS) existent pour
// l'instant : ni sauvegarde, ni carte SD.
namespace ravenemu::n3ds {

class FileService final : public Service {
public:
    explicit FileService(FileView romfs) noexcept : romfs_(std::move(romfs)) {}
    void handle(Request& request) override;

private:
    void open_program_file(Request& request);

    FileView romfs_;
    std::uint32_t priority_{};
};

} // namespace ravenemu::n3ds
