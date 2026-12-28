#include "storage/street_pass_boxes.hpp"

#include "ravenemu/sha256.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace ravenemu::n3ds {

namespace {

using Bytes = std::vector<std::uint8_t>;
using Status = StreetPassBoxes::Status;

// Premiers octets de chaque fichier.
constexpr std::uint32_t message_magic = 0x6060, box_magic = 0x6262, index_magic = 0x6767, list_magic = 0x6868;

std::uint32_t word(std::span<const std::uint8_t> bytes, std::size_t place) {
    return bytes[place] | static_cast<std::uint32_t>(bytes[place + 1]) << 8U | static_cast<std::uint32_t>(bytes[place + 2]) << 16U |
           static_cast<std::uint32_t>(bytes[place + 3]) << 24U;
}
void set_word(std::span<std::uint8_t> bytes, std::size_t place, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) bytes[place + index] = static_cast<std::uint8_t>(value >> 8U * index);
}
// Le nombre magique tient sur deux octets, suivis de deux octets libres.
bool starts_with(std::span<const std::uint8_t> bytes, std::uint32_t magic) { return (word(bytes, 0) & 0xffffU) == magic; }

struct MessageHeader {
    static constexpr std::size_t size = 0x70;
    static constexpr std::size_t message_size = 0x4, headers_size = 0x8, body_size = 0xc, id = 0x20;
};

// Description d'une boîte, suivie des en-têtes de ses messages.
struct BoxInfo {
    static constexpr std::size_t size = 0x20;
    static constexpr std::size_t file_size = 0x4, maximum_box_size = 0x8, box_size = 0xc, maximum_messages = 0x10, messages = 0x14,
                                 maximum_message_size = 0x1c;
};

struct BoxIndex {
    static constexpr std::size_t size = 0x8;
    static constexpr std::size_t messages = 0x4;
};

struct BoxList {
    static constexpr std::size_t size = 0x18c;
    static constexpr std::size_t version = 0x4, boxes = 0x8, names = 0xc;
    static constexpr std::size_t name_size = 0x10, maximum_boxes = 0x18;
};

struct Layout {
    std::span<const std::uint8_t> message, body;
};

// Découpe un message, s'il tient dans ces octets.
std::optional<Layout> layout(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < MessageHeader::size || !starts_with(bytes, message_magic)) return std::nullopt;
    const std::uint64_t size = word(bytes, MessageHeader::message_size), headers = word(bytes, MessageHeader::headers_size),
                        body = word(bytes, MessageHeader::body_size);
    if (size > bytes.size() || headers < MessageHeader::size || headers + body > size) return std::nullopt;
    return Layout{bytes.first(static_cast<std::size_t>(size)),
                  bytes.subspan(static_cast<std::size_t>(headers), static_cast<std::size_t>(body))};
}

std::u16string hexadecimal(std::span<const std::uint8_t> bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::u16string text;
    for (const auto byte : bytes) {
        text += static_cast<char16_t>(digits[byte >> 4U]);
        text += static_cast<char16_t>(digits[byte & 0xfU]);
    }
    return text;
}

// Le numéro du jeu, en huit chiffres : le nom de son dossier et celui de la liste.
std::array<std::uint8_t, 4> big_endian(std::uint32_t value) {
    return {static_cast<std::uint8_t>(value >> 24U), static_cast<std::uint8_t>(value >> 16U), static_cast<std::uint8_t>(value >> 8U),
            static_cast<std::uint8_t>(value)};
}
std::u16string title_name(std::uint32_t title) { return hexadecimal(big_endian(title)); }

Bytes empty_list() {
    Bytes list(BoxList::size);
    set_word(list, 0, list_magic);
    set_word(list, BoxList::version, 1);
    return list;
}

} // namespace

FilePath StreetPassBoxes::path(std::uint32_t title, Item item) {
    FilePath path{u"CEC"};
    if (item == Item::list) path.push_back(u"MBoxList____");
    if (item == Item::list || item == Item::root_folder) return path;
    path.push_back(title_name(title));
    switch (item) {
    case Item::box: path.push_back(u"MBoxInfo____"); break;
    case Item::received_folder:
    case Item::received_message:
    case Item::received_box: path.push_back(u"InBox___"); break;
    case Item::sent_folder:
    case Item::sent_message:
    case Item::sent_index:
    case Item::sent_box: path.push_back(u"OutBox__"); break;
    default: break;
    }
    if (item == Item::received_box || item == Item::sent_box) path.push_back(u"BoxInfo_____");
    if (item == Item::sent_index) path.push_back(u"OBIndex_____");
    if (item >= Item::first_attachment) {
        std::u16string name = u"MBoxData.000";
        const auto number = static_cast<std::uint32_t>(item) - 100U;
        name[10] = static_cast<char16_t>(u'0' + number / 10U);
        name[11] = static_cast<char16_t>(u'0' + number % 10U);
        path.push_back(std::move(name));
    }
    return path;
}

// Les programmes ne voient pas ce nom : l'identifiant peut avoir n'importe quels octets.
FilePath StreetPassBoxes::message_path(std::uint32_t title, bool sent, const MessageId& id) {
    auto place = path(title, sent ? Item::sent_folder : Item::received_folder);
    place.push_back(u"_" + hexadecimal(id));
    return place;
}

std::shared_ptr<const FileNode> StreetPassBoxes::find(std::uint32_t title, Item item) {
    const auto place = path(title, item);
    // La console a toujours la liste des boîtes, vide au départ.
    if (item == Item::list && !files_.find(place) && write(place, empty_list()) != Status::done) return nullptr;
    return files_.find(place);
}

Status StreetPassBoxes::create_folders(const FilePath& path) {
    FilePath part;
    for (const auto& name : path) {
        part.push_back(name);
        const auto status = files_.create_folder(part);
        if (status != FileTree::Status::done && status != FileTree::Status::already_exists) return Status::full;
    }
    return Status::done;
}

Status StreetPassBoxes::create_folder(std::uint32_t title, Item item) { return create_folders(path(title, item)); }

Status StreetPassBoxes::write(const FilePath& path, std::span<const std::uint8_t> bytes) {
    if (const auto status = create_folders({path.begin(), path.end() - 1}); status != Status::done) return status;
    auto file = files_.find(path);
    const auto status = file ? files_.resize(*file, bytes.size()) : files_.create_file(path, bytes.size());
    if (status != FileTree::Status::done) return Status::full;
    if (!file) file = files_.find(path);
    std::ranges::copy(bytes, file->bytes.begin());
    return Status::done;
}

Status StreetPassBoxes::write(std::uint32_t title, Item item, std::span<const std::uint8_t> bytes) {
    const auto status = write(path(title, item), bytes);
    return status == Status::done && item == Item::box ? list_box(title) : status;
}

Status StreetPassBoxes::remove(std::uint32_t title, Item item) {
    if (files_.remove(path(title, item), is_folder(item), true) != FileTree::Status::done) return Status::not_found;
    return item == Item::box || item == Item::box_folder ? list_box(title) : Status::done;
}

Status StreetPassBoxes::list_box(std::uint32_t title) {
    const auto place = path(title, Item::list);
    const auto kept = files_.find(place);
    auto list = kept && kept->bytes.size() == BoxList::size ? kept->bytes : empty_list();
    const auto name = title_name(title);
    const auto names = std::span{list}.subspan(BoxList::names);
    std::uint32_t count = 0;
    // Resserre les noms gardés, sans celui-ci.
    for (std::size_t index = 0; index < std::min<std::size_t>(word(list, BoxList::boxes), BoxList::maximum_boxes); ++index) {
        const auto entry = names.subspan(index * BoxList::name_size, BoxList::name_size);
        if (std::equal(name.begin(), name.end(), entry.begin())) continue;
        std::ranges::copy(entry, names.begin() + static_cast<std::ptrdiff_t>(count++ * BoxList::name_size));
    }
    std::ranges::fill(names.subspan(count * BoxList::name_size), std::uint8_t{0});
    if (files_.find(path(title, Item::box))) {
        if (count == BoxList::maximum_boxes) return Status::full;
        std::ranges::transform(name, names.begin() + static_cast<std::ptrdiff_t>(count++ * BoxList::name_size),
                               [](char16_t character) { return static_cast<std::uint8_t>(character); });
    }
    set_word(list, BoxList::boxes, count);
    return write(place, list);
}

std::shared_ptr<const FileNode> StreetPassBoxes::message(std::uint32_t title, bool sent, const MessageId& id) const {
    return files_.find(message_path(title, sent, id));
}

StreetPassBoxes::MessageId StreetPassBoxes::free_id(std::uint32_t title, bool sent) const {
    for (std::uint32_t number = 1;; ++number) {
        const auto text = title_name(number);
        MessageId id{};
        std::ranges::transform(text, id.begin(), [](char16_t character) { return static_cast<std::uint8_t>(character); });
        if (!message(title, sent, id)) return id;
    }
}

Status StreetPassBoxes::add_message(std::uint32_t title, bool sent, MessageId& id, std::span<const std::uint8_t> bytes) {
    const auto parts = layout(bytes);
    if (!parts) return Status::invalid;
    const auto info = files_.find(path(title, sent ? Item::sent_box : Item::received_box));
    if (!info || info->bytes.size() < BoxInfo::size || !starts_with(info->bytes, box_magic)) return Status::not_found;
    if (id == MessageId{}) id = free_id(title, sent);

    // Une limite nulle n'en est pas une.
    const auto beyond = [&](std::size_t limit, std::uint64_t value) {
        const auto maximum = word(info->bytes, limit);
        return maximum != 0 && value > maximum;
    };
    const auto replaced = message(title, sent, id);
    if (beyond(BoxInfo::maximum_message_size, parts->message.size()) ||
        beyond(BoxInfo::maximum_messages, std::uint64_t{word(info->bytes, BoxInfo::messages)} + (replaced ? 0U : 1U)) ||
        beyond(BoxInfo::maximum_box_size, std::uint64_t{word(info->bytes, BoxInfo::box_size)} + parts->message.size() -
                                              std::min<std::uint64_t>(replaced ? replaced->bytes.size() : 0, word(info->bytes, BoxInfo::box_size))))
        return Status::full;

    Bytes message{parts->message.begin(), parts->message.end()};
    std::ranges::copy(id, message.begin() + MessageHeader::id);
    if (const auto status = write(message_path(title, sent, id), message); status != Status::done) return status;
    const auto status = describe(title, sent, id, std::span{message}.first(MessageHeader::size));
    if (status != Status::done) static_cast<void>(remove_message(title, sent, id));
    return status;
}

Status StreetPassBoxes::remove_message(std::uint32_t title, bool sent, const MessageId& id) {
    if (files_.remove(message_path(title, sent, id), false) != FileTree::Status::done) return Status::not_found;
    return describe(title, sent, id, {});
}

Status StreetPassBoxes::describe(std::uint32_t title, bool sent, const MessageId& id, std::span<const std::uint8_t> header) {
    const auto place = path(title, sent ? Item::sent_box : Item::received_box);
    const auto kept = files_.find(place);
    if (!kept || kept->bytes.size() < BoxInfo::size) return Status::done;
    Bytes info{kept->bytes.begin(), kept->bytes.begin() + BoxInfo::size};
    Bytes index(BoxIndex::size);
    std::uint32_t count = 0, box_size = 0;
    const auto append = [&](std::span<const std::uint8_t> entry) {
        info.insert(info.end(), entry.begin(), entry.end());
        const auto entry_id = entry.subspan(MessageHeader::id, id.size());
        index.insert(index.end(), entry_id.begin(), entry_id.end());
        box_size += word(entry, MessageHeader::message_size);
        ++count;
    };
    const auto headers = std::span{kept->bytes}.subspan(BoxInfo::size);
    const auto known = std::min<std::size_t>(word(kept->bytes, BoxInfo::messages), headers.size() / MessageHeader::size);
    for (std::size_t number = 0; number < known; ++number) {
        const auto entry = headers.subspan(number * MessageHeader::size, MessageHeader::size);
        if (!std::ranges::equal(entry.subspan(MessageHeader::id, id.size()), id)) append(entry);
    }
    if (!header.empty()) append(header);
    set_word(info, BoxInfo::file_size, static_cast<std::uint32_t>(info.size()));
    set_word(info, BoxInfo::box_size, box_size);
    set_word(info, BoxInfo::messages, count);
    if (const auto status = write(place, info); status != Status::done || !sent) return status;
    set_word(index, 0, index_magic);
    set_word(index, BoxIndex::messages, count);
    return write(path(title, Item::sent_index), index);
}

bool StreetPassBoxes::seal(std::span<std::uint8_t> message, std::span<const std::uint8_t> key) {
    const auto parts = layout(message);
    if (!parts) return false;
    const auto seal = detail::hmac_sha256(key, parts->body);
    const auto place = static_cast<std::size_t>(parts->body.data() - message.data()) + parts->body.size();
    if (place + seal.size() > parts->message.size()) return false;
    std::ranges::copy(seal, message.begin() + static_cast<std::ptrdiff_t>(place));
    return true;
}

bool StreetPassBoxes::sealed_with(std::span<const std::uint8_t> message, std::span<const std::uint8_t> key) {
    Bytes copy{message.begin(), message.end()};
    return seal(copy, key) && std::ranges::equal(copy, message);
}

} // namespace ravenemu::n3ds
