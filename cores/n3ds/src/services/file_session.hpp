#pragma once

#include "services/open_file.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>
#include <optional>

// Lien du programme vers un fichier ouvert, entier ou en partie.
namespace ravenemu::n3ds {

class FileSession final : public Service {
public:
    struct Part {
        template <class Archive>
        void serialize(Archive& archive) { archive(begin, size); }
        std::uint64_t begin{};
        std::uint64_t size{};
    };
    explicit FileSession(std::shared_ptr<OpenFile> file, std::optional<Part> part = std::nullopt) noexcept
        : file_(std::move(file)), part_(part) {}
    void handle(Request& request) override;
    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(file_);
        archive.optional(part_);
        archive(priority_);
    }

private:
    [[nodiscard]] std::uint64_t begin() const noexcept { return part_ ? part_->begin : 0; }
    [[nodiscard]] std::uint64_t size() const noexcept;
    void read(Request& request);
    void write(Request& request);
    void open_part(Request& request);

    std::shared_ptr<OpenFile> file_;
    std::optional<Part> part_;  // une partie se lit seulement
    std::uint32_t priority_{};
};

} // namespace ravenemu::n3ds
