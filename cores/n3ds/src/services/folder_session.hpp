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
    using Entry = std::pair<std::u16string, std::shared_ptr<FileNode>>;

    FolderSession() = default;  // à relire d'un état
    explicit FolderSession(const FileNode& folder) : entries_(folder.entries.begin(), folder.entries.end()) {}
    void handle(Request& request) override;
    template <class Archive>
    void serialize(Archive& archive) {
        auto count = static_cast<std::uint32_t>(entries_.size());
        auto next = static_cast<std::uint32_t>(next_);
        archive(count, next, priority_);
        archive.require(count <= 0x1'0000 && next <= count);
        if constexpr (Archive::loading) entries_.resize(count);
        next_ = next;
        for (auto& [name, node] : entries_) {
            archive.dynamic(name, FileNode::maximum_name);
            archive.object(node);
        }
    }

private:
    void read(Request& request);

    std::vector<Entry> entries_;
    std::size_t next_{};
    std::uint32_t priority_{};
};

} // namespace ravenemu::n3ds
