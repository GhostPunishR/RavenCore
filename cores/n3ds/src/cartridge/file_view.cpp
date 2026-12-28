#include "cartridge/file_view.hpp"

#include <algorithm>
#include <utility>

namespace ravenemu::n3ds {

namespace {

class MemorySource final : public ByteSource {
public:
    explicit MemorySource(std::vector<std::uint8_t> bytes) noexcept : bytes_(std::move(bytes)) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return bytes_.size(); }
    void read(std::uint64_t offset, std::span<std::uint8_t> output) const override {
        std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), output.size(), output.begin());
    }

private:
    std::vector<std::uint8_t> bytes_;
};

} // namespace

EncryptedFileError::EncryptedFileError()
    : FileError("Jeu 3DS chiffré : RavenCore ne lit que les fichiers déjà déchiffrés avec votre propre console.") {}

FileView::FileView(std::shared_ptr<const ByteSource> source) : source_(std::move(source)), size_(source_->size()) {}

FileView::FileView(std::vector<std::uint8_t> bytes)
    : FileView(std::make_shared<const MemorySource>(std::move(bytes))) {}

void FileView::require(std::uint64_t offset, std::uint64_t size) const {
    if (offset > size_ || size > size_ - offset) throw FileError("Fichier 3DS tronqué ou abîmé.");
}

void FileView::read(std::uint64_t offset, std::span<std::uint8_t> output) const {
    require(offset, output.size());
    if (!output.empty()) source_->read(begin_ + offset, output);
}

std::vector<std::uint8_t> FileView::bytes(std::uint64_t offset, std::uint64_t size) const {
    require(offset, size);
    std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
    read(offset, result);
    return result;
}

FileView FileView::part(std::uint64_t offset, std::uint64_t size) const {
    require(offset, size);
    FileView result = *this;
    result.begin_ += offset;
    result.size_ = size;
    return result;
}

} // namespace ravenemu::n3ds
