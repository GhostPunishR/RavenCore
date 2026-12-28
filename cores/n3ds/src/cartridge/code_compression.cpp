#include "cartridge/code_compression.hpp"

#include "cartridge/file_view.hpp"

namespace ravenemu::n3ds {

// Les octets se lisent et s'écrivent de la fin vers le début, dans le même
// tampon : le pied de fichier donne la taille gagnée et celle à décompresser.
std::vector<std::uint8_t> decompress_code(std::vector<std::uint8_t> code, std::size_t size_limit) {
    const auto damaged = [] { return FileError("Code du jeu abîmé : décompression impossible."); };
    if (code.size() < 8) throw damaged();
    const auto packed_size = code.size();
    const auto growth = little_endian<std::uint32_t>(code, packed_size - 4);
    const auto footer = little_endian<std::uint32_t>(code, packed_size - 8);
    const std::size_t compressed = footer & 0x00ff'ffffU;
    const std::size_t footer_size = footer >> 24U;
    if (compressed > packed_size || footer_size < 8 || footer_size > compressed || packed_size > size_limit ||
        growth > size_limit - packed_size)
        throw damaged();

    // Positions juste après le prochain octet à lire, et à écrire.
    const auto end = packed_size - compressed;
    auto source = packed_size - footer_size;
    code.resize(packed_size + growth);
    auto target = code.size();
    const auto next = [&] {
        if (source <= end) throw damaged();
        return code[--source];
    };
    const auto store = [&](std::uint8_t value) {
        // Écrire sur ce qui reste à lire trahit un fichier abîmé.
        if (target <= end || target <= source) throw damaged();
        code[--target] = value;
    };

    while (source > end) {
        const unsigned flags = next();
        for (unsigned bit = 0x80; bit != 0 && source > end; bit >>= 1U) {
            if ((flags & bit) == 0) {
                store(next());
                continue;
            }
            const unsigned high = next();
            const unsigned pair = high << 8U | next();
            const std::size_t distance = (pair & 0xfffU) + 3U;
            if (distance > code.size() - target) throw damaged();
            for (unsigned count = (pair >> 12U) + 3U; count != 0; --count) store(code[target + distance - 1]);
        }
    }
    if (target != end) throw damaged();
    return code;
}

} // namespace ravenemu::n3ds
