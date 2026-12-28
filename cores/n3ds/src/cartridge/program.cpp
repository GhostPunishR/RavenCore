#include "cartridge/program.hpp"

#include "cartridge/ncch.hpp"
#include "cartridge/ncsd.hpp"
#include "cartridge/threedsx.hpp"

namespace ravenemu::n3ds {

Program read_program(const FileView& file) {
    if (is_3dsx(file)) return read_3dsx(file);
    const auto content = is_ncsd(file) ? ncsd_game(file) : file;
    if (is_ncch(content)) return read_ncch(content);
    throw FileError("Format 3DS inconnu : RavenCore lit les fichiers .3dsx, .3ds, .cci et .cxi.");
}

} // namespace ravenemu::n3ds
