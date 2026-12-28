#pragma once

#include "cartridge/file_view.hpp"
#include "storage/file_tree.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>

// Fichier ouvert par le programme : du jeu, en lecture seule, ou d'une arborescence.
namespace ravenemu::n3ds {

class OpenFile {
public:
    OpenFile() = default;
    OpenFile(const OpenFile&) = delete;
    OpenFile& operator=(const OpenFile&) = delete;
    virtual ~OpenFile() = default;

    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;
    // Appelée dans les bornes du fichier.
    virtual void read(std::uint64_t offset, std::span<std::uint8_t> output) const = 0;
    [[nodiscard]] virtual bool can_write() const noexcept { return false; }
    // Place à remplir ; absente si le fichier ne peut pas grandir jusque-là.
    [[nodiscard]] virtual std::optional<std::span<std::uint8_t>> writable(std::uint64_t offset, std::uint32_t size) {
        static_cast<void>(offset);
        static_cast<void>(size);
        return std::nullopt;
    }
    [[nodiscard]] virtual FileTree::Status resize(std::uint64_t size) {
        static_cast<void>(size);
        return FileTree::Status::wrong_kind;
    }
};

class GameFile final : public OpenFile {
public:
    explicit GameFile(FileView file) noexcept : file_(std::move(file)) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return file_.size(); }
    void read(std::uint64_t offset, std::span<std::uint8_t> output) const override { file_.read(offset, output); }

private:
    FileView file_;
};

class StoredFile final : public OpenFile {
public:
    struct Access {
        bool write{};
        bool grow{};  // non dans les données supplémentaires, où la taille est fixée à la création
    };
    StoredFile(std::shared_ptr<FileTree> tree, std::shared_ptr<FileNode> file, Access access) noexcept
        : tree_(std::move(tree)), file_(std::move(file)), access_(access) {}

    [[nodiscard]] bool valid() const noexcept { return !file_->folder; }
    [[nodiscard]] std::uint64_t size() const noexcept override { return file_->bytes.size(); }
    void read(std::uint64_t offset, std::span<std::uint8_t> output) const override {
        std::ranges::copy(std::span{file_->bytes}.subspan(static_cast<std::size_t>(offset), output.size()), output.begin());
    }
    [[nodiscard]] bool can_write() const noexcept override { return access_.write; }
    [[nodiscard]] std::optional<std::span<std::uint8_t>> writable(std::uint64_t offset, std::uint32_t length) override {
        if (!access_.grow && (offset > size() || length > size() - offset)) return std::nullopt;
        return tree_->writable(*file_, offset, length);
    }
    [[nodiscard]] FileTree::Status resize(std::uint64_t length) override {
        return access_.grow ? tree_->resize(*file_, length) : FileTree::Status::wrong_kind;
    }

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(tree_);
        archive.object(file_);
        archive(access_.write, access_.grow);
    }

private:
    std::shared_ptr<FileTree> tree_;
    std::shared_ptr<FileNode> file_;
    Access access_;
};

} // namespace ravenemu::n3ds
