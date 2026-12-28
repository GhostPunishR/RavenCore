#pragma once

#include "services/service.hpp"
#include "storage/file_tree.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Dossier ouvert par le programme, qui en lit la liste par morceaux. La liste est
// celle de l'ouverture.
namespace ravenemu::n3ds {

class FolderSession final : public Service {
public:
    explicit FolderSession(const FileNode& folder) : entries_(folder.entries.begin(), folder.entries.end()) {}
    void handle(Request& request) override;

private:
    void read(Request& request);

    std::vector<std::pair<std::u16string, std::shared_ptr<FileNode>>> entries_;
    std::size_t next_{};
    std::uint32_t priority_{};
};

} // namespace ravenemu::n3ds
