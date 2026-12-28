#include "cartridge/program.hpp"

#include "cartridge/ncch.hpp"
#include "cartridge/ncsd.hpp"
#include "cartridge/threedsx.hpp"

#include "ravenemu/binary_io.hpp"
#include "ravenemu/sha256.hpp"

#include <algorithm>
#include <utility>

namespace ravenemu::n3ds {

namespace {

Program read_known_format(const FileView& file) {
    if (is_3dsx(file)) return read_3dsx(file);
    const auto content = is_ncsd(file) ? ncsd_game(file) : file;
    if (is_ncch(content)) return read_ncch(content);
    throw FileError("Format 3DS inconnu : RavenCore lit les fichiers .3dsx, .3ds, .cci et .cxi.");
}

// Des fichiers, qui pèsent jusqu'à 4 Gio, seulement la taille et le début : le
// commencement de leur table suffit à distinguer deux jeux de même code.
std::array<std::uint8_t, 32> fingerprint(const Program& program) {
    constexpr std::uint64_t enough = 0x1'0000;
    detail::BinaryWriter out;
    out.u64(program.id);
    for (const auto* segment : {&program.code, &program.read_only, &program.data}) {
        out.u32(segment->address);
        out.u32(segment->size);
        out.raw(detail::sha256(segment->bytes));
    }
    out.u32(program.stack_size);
    out.u32(program.application_memory);
    out.boolean(program.old_linear_memory);
    out.u8(program.priority);
    for (const auto* file : {&program.icon, &program.romfs}) {
        out.u64(file->size());
        out.raw(detail::sha256(file->bytes(0, std::min(file->size(), enough))));
    }
    return detail::sha256(std::move(out).take());
}

} // namespace

Program read_program(const FileView& file) {
    auto program = read_known_format(file);
    program.fingerprint = fingerprint(program);
    return program;
}

} // namespace ravenemu::n3ds
