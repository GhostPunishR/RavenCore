#include "services/path_argument.hpp"

#include "cartridge/file_view.hpp"
#include "services/file_result.hpp"

namespace ravenemu::n3ds {

PathArgument::PathArgument(const Request& request, unsigned kind, unsigned address)
    : kind_(static_cast<Kind>(request.word(kind))) {
    const auto size = request.word(kind + 1U);
    too_long_ = size > maximum_size;
    if (!too_long_ && kind_ != Kind::empty && size != 0) bytes_ = request.read(request.word(address), size);
}

std::optional<FilePath> PathArgument::path() const {
    const std::size_t step = kind_ == Kind::utf16 ? 2 : 1;
    if (too_long_ || (kind_ != Kind::ascii && kind_ != Kind::utf16)) return std::nullopt;
    FilePath path;
    std::u16string name;
    bool begun = false;
    const auto end_name = [&] {
        if (!name.empty()) path.push_back(std::move(name));
        name.clear();
        return path.empty() || FileTree::valid_name(path.back());
    };
    for (std::size_t place = 0; place + step <= bytes_.size(); place += step) {
        const auto character = step == 2 ? static_cast<char16_t>(little_endian<std::uint16_t>(bytes_, place)) : char16_t{bytes_[place]};
        if (character == u'\0') break;
        if (!begun && character != u'/') return std::nullopt;  // toujours depuis la racine
        begun = true;
        if (character != u'/') name += character;
        else if (!end_name()) return std::nullopt;
    }
    if (!begun || !end_name()) return std::nullopt;
    return path;
}

Result PathArgument::error() const noexcept { return too_long_ ? file_result::path_too_long : file_result::bad_path; }

std::optional<std::uint32_t> PathArgument::word(unsigned index) const {
    if (kind_ != Kind::binary || bytes_.size() != 12) return std::nullopt;
    return little_endian<std::uint32_t>(bytes_, index * 4U);
}

} // namespace ravenemu::n3ds
