#include "n3ds/game_file.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>

namespace ravenemu::libretro {

namespace {

using ravenemu::n3ds::ByteSource;
using ravenemu::n3ds::FileError;

class DiskSource final : public ByteSource {
public:
    explicit DiskSource(const std::string& path)
        : file_(std::filesystem::path{std::u8string{path.begin(), path.end()}}, std::ios::binary) {
        file_.seekg(0, std::ios::end);
        const auto end = file_ ? static_cast<std::int64_t>(file_.tellg()) : -1;
        if (end < 0) throw FileError("Fichier du jeu illisible.");
        size_ = static_cast<std::uint64_t>(end);
    }
    [[nodiscard]] std::uint64_t size() const noexcept override { return size_; }
    void read(std::uint64_t offset, std::span<std::uint8_t> output) const override {
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(offset));
        if (!file_.read(reinterpret_cast<char*>(output.data()), static_cast<std::streamsize>(output.size())))
            throw FileError("Le fichier du jeu ne se lit plus.");
    }

private:
    mutable std::ifstream file_;  // seul le fil d'émulation le lit
    std::uint64_t size_{};
};

} // namespace

ravenemu::n3ds::FileView open_game_file(const std::string& path) {
    return ravenemu::n3ds::FileView{std::make_shared<const DiskSource>(path)};
}

} // namespace ravenemu::libretro
