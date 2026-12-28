#include "storage/file_tree.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint64_t blocks(std::uint64_t size) noexcept {
    return (size / FileTree::block_size + (size % FileTree::block_size != 0)) * FileTree::block_size;
}

unsigned depth(const FileNode& node) {
    unsigned deepest = 0;
    for (const auto& [name, entry] : node.entries) deepest = std::max(deepest, depth(*entry));
    return deepest + 1U;
}

void save_entries(const FileNode& folder, detail::BinaryWriter& writer) {
    writer.u32(static_cast<std::uint32_t>(folder.entries.size()));
    for (const auto& [name, entry] : folder.entries) {
        writer.boolean(entry->folder);
        writer.u16(static_cast<std::uint16_t>(name.size()));
        for (const auto character : name) writer.u16(static_cast<std::uint16_t>(character));
        if (entry->folder) {
            save_entries(*entry, writer);
        } else {
            writer.u32(static_cast<std::uint32_t>(entry->bytes.size()));
            writer.raw(entry->bytes);
        }
    }
}

void load_entries(FileTree& tree, FilePath& path, detail::BinaryReader& reader) {
    const auto damaged = [](bool wrong) {
        if (wrong) throw SaveStateError("Fichiers 3DS gardés : contenu abîmé");
    };
    for (auto left = reader.u32(); left != 0; --left) {
        const auto folder = reader.boolean();
        std::u16string name(reader.u16(), u'\0');
        for (auto& character : name) character = static_cast<char16_t>(reader.u16());
        path.push_back(std::move(name));
        if (folder) {
            damaged(tree.create_folder(path) != FileTree::Status::done);
            load_entries(tree, path, reader);
        } else {
            const auto bytes = reader.view(reader.u32());
            damaged(tree.create_file(path, bytes.size()) != FileTree::Status::done);
            std::ranges::copy(bytes, tree.find(path)->bytes.begin());
        }
        path.pop_back();
    }
}

} // namespace

bool FileTree::valid_name(std::u16string_view name) noexcept {
    constexpr std::u16string_view reserved = u"\"*/:<>?\\|";
    if (name.empty() || name.size() > maximum_name || name == u"." || name == u"..") return false;
    return std::ranges::none_of(name, [&](char16_t character) { return character < u' ' || reserved.find(character) != std::u16string_view::npos; });
}

FileTree::Place FileTree::place(const FilePath& path) const {
    if (path.empty()) return {};
    auto* folder = root_.get();
    for (std::size_t index = 0; index + 1U < path.size(); ++index) {
        const auto next = folder->entries.find(path[index]);
        if (next == folder->entries.end() || !next->second->folder) return {};
        folder = next->second.get();
    }
    const auto found = folder->entries.find(path.back());
    return {folder, found == folder->entries.end() ? nullptr : found->second};
}

std::shared_ptr<FileNode> FileTree::find(const FilePath& path) const { return path.empty() ? root_ : place(path).node; }

FileTree::Status FileTree::insert(const FilePath& path, bool folder, std::uint64_t size) {
    const auto target = place(path);
    if (path.empty() || target.node) return Status::already_exists;
    if (!target.folder) return Status::not_found;
    if (!valid_name(path.back())) return Status::bad_name;
    if (path.size() > maximum_depth || used_entries_ == limits_.entries) return Status::full;
    auto node = std::make_shared<FileNode>(folder);
    if (const auto status = folder ? Status::done : resize(*node, size); status != Status::done) return status;
    target.folder->entries.emplace(path.back(), std::move(node));
    ++used_entries_;
    ++revision_;
    return Status::done;
}

FileTree::Status FileTree::create_file(const FilePath& path, std::uint64_t size) { return insert(path, false, size); }
FileTree::Status FileTree::create_folder(const FilePath& path) { return insert(path, true, 0); }

// Rend la place d'un fichier ou d'un dossier entier.
void FileTree::release(FileNode& node) {
    for (const auto& [name, entry] : node.entries) release(*entry);
    node.entries.clear();
    used_bytes_ -= blocks(node.bytes.size());
    --used_entries_;
    node.removed = true;
}

FileTree::Status FileTree::remove(const FilePath& path, bool folder, bool with_content) {
    const auto target = place(path);
    if (!target.node) return Status::not_found;
    if (target.node->folder != folder) return Status::wrong_kind;
    if (!with_content && !target.node->entries.empty()) return Status::not_empty;
    release(*target.node);
    target.folder->entries.erase(path.back());
    ++revision_;
    return Status::done;
}

FileTree::Status FileTree::move(const FilePath& from, const FilePath& to, bool folder) {
    const auto source = place(from);
    if (!source.node) return Status::not_found;
    if (source.node->folder != folder) return Status::wrong_kind;
    // Un dossier ne se range pas dans lui-même.
    if (to.size() > from.size() && std::equal(from.begin(), from.end(), to.begin())) return Status::wrong_kind;
    const auto target = place(to);
    if (to.empty() || target.node) return Status::already_exists;
    if (!target.folder) return Status::not_found;
    if (!valid_name(to.back())) return Status::bad_name;
    if (to.size() - 1U + depth(*source.node) > maximum_depth) return Status::full;
    target.folder->entries.emplace(to.back(), source.node);
    source.folder->entries.erase(from.back());
    ++revision_;
    return Status::done;
}

FileTree::Status FileTree::resize(FileNode& file, std::uint64_t size) {
    if (file.removed) return Status::not_found;
    const auto held = blocks(file.bytes.size());
    if (size > limits_.bytes || blocks(size) > free_bytes() + held) return Status::full;
    file.bytes.resize(static_cast<std::size_t>(size));
    used_bytes_ = used_bytes_ - held + blocks(size);
    ++revision_;
    return Status::done;
}

std::optional<std::span<std::uint8_t>> FileTree::writable(FileNode& file, std::uint64_t offset, std::uint32_t size) {
    if (offset > limits_.bytes || file.removed) return std::nullopt;
    if (offset + size > file.bytes.size() && resize(file, offset + size) != Status::done) return std::nullopt;
    ++revision_;
    return std::span{file.bytes}.subspan(static_cast<std::size_t>(offset), size);
}

bool FileTree::restore() {
    used_bytes_ = 0;
    used_entries_ = 0;
    return limits_.bytes <= std::numeric_limits<std::uint32_t>::max() && root_->folder && adopt(*root_, 0) &&
           used_bytes_ <= limits_.bytes && used_entries_ <= limits_.entries;
}

// Un nœud déjà pris est à deux endroits, ou dans lui-même.
bool FileTree::adopt(FileNode& node, unsigned level) {
    if (!node.removed || level > maximum_depth || (node.folder ? !node.bytes.empty() : !node.entries.empty())) return false;
    node.removed = false;
    used_bytes_ += blocks(node.bytes.size());
    for (const auto& [name, entry] : node.entries) {
        ++used_entries_;
        if (!valid_name(name) || !adopt(*entry, level + 1U)) return false;
    }
    return true;
}

void FileTree::save(detail::BinaryWriter& writer) const {
    writer.u64(limits_.bytes);
    writer.u32(limits_.entries);
    save_entries(*root_, writer);
}

// Les limites gardées ne dépassent jamais celles que l'arborescence avait.
void FileTree::load(detail::BinaryReader& reader) {
    const Limits kept{reader.u64(), reader.u32()};
    if (kept.bytes > limits_.bytes || kept.entries > limits_.entries) throw SaveStateError("Fichiers 3DS gardés : trop grands");
    FileTree tree{kept};
    FilePath path;
    load_entries(tree, path, reader);
    tree.revision_ = revision_ + 1U;
    *this = std::move(tree);
}

} // namespace ravenemu::n3ds
