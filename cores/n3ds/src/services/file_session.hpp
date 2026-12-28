#pragma once

#include "cartridge/file_view.hpp"
#include "services/service.hpp"

#include <cstdint>

// Fichier ouvert en lecture par le programme.
namespace ravenemu::n3ds {

class FileSession final : public Service {
public:
    explicit FileSession(FileView file) noexcept : file_(std::move(file)) {}
    void handle(Request& request) override;

private:
    void read(Request& request);

    FileView file_;
    std::uint32_t priority_{};
};

} // namespace ravenemu::n3ds
