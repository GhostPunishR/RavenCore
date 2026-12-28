#pragma once

#include "cartridge/program.hpp"
#include "kernel/result.hpp"
#include "services/archive.hpp"
#include "services/save_commands.hpp"
#include "services/service.hpp"
#include "storage/storage.hpp"

#include <cstdint>
#include <memory>
#include <optional>

// « fs:USER », les fichiers : ceux du programme (RomFS), sa sauvegarde, ses données
// supplémentaires et la carte SD.
namespace ravenemu::n3ds {

class PathArgument;

class FileService final : public Service {
public:
    FileService(const Program& program, std::shared_ptr<Storage> storage)
        : romfs_(program.romfs), program_id_(program.id), homebrew_(program.homebrew), storage_(storage),
          saves_(program, std::move(storage)) {}
    void handle(Request& request) override;
    template <class Archive>
    void serialize(Archive& archive) { archive(archives_, priority_); }

private:
    [[nodiscard]] bool handle_entries(Request& request);
    [[nodiscard]] bool handle_archives(Request& request);

    // Archive demandée ; absente, avec le code de retour dans `error`.
    [[nodiscard]] std::optional<OpenArchive> find_archive(Request& request, std::uint32_t id, const PathArgument& path, Result& error);
    void open_archive(Request& request);
    void open_file(Request& request, const OpenArchive& archive, const PathArgument& path, std::uint32_t flags);
    void open_directly(Request& request);
    void open_folder(Request& request);
    void rename(Request& request, bool folder);

    FileView romfs_;
    std::uint64_t program_id_;
    bool homebrew_;
    std::shared_ptr<Storage> storage_;
    SaveCommands saves_;
    ArchiveTable archives_;
    std::uint32_t priority_{};
};

} // namespace ravenemu::n3ds
