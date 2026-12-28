#pragma once

#include "kernel/result.hpp"
#include "storage/file_tree.hpp"

// Codes de retour des fichiers. libctru en donne plusieurs avec leur sens ; les
// autres sont déduits (docs/3ds_plan.md).
namespace ravenemu::n3ds::file_result {

inline constexpr Result not_found = result::make(result::Level::status, result::Summary::not_found, result::Module::fs, 120);
inline constexpr Result already_exists = result::make(result::Level::status, result::Summary::nothing_happened, result::Module::fs, 190);
// Au renommage, libctru attend une autre description qu'à la création.
inline constexpr Result target_exists = result::make(result::Level::status, result::Summary::nothing_happened, result::Module::fs, 1020);
inline constexpr Result no_space = result::make(result::Level::info, result::Summary::out_of_resource, result::Module::fs, 210);
inline constexpr Result not_empty = result::make(result::Level::status, result::Summary::canceled, result::Module::fs, 240);
inline constexpr Result not_formatted = result::make(result::Level::status, result::Summary::invalid_state, result::Module::fs, 340);
inline constexpr Result out_of_file = result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::fs, 705);
inline constexpr Result bad_path = result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::fs, 702);
inline constexpr Result path_too_long = result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::fs, 703);
inline constexpr Result not_permitted = result::make(result::Level::usage, result::Summary::not_supported, result::Module::fs, 710);
inline constexpr Result wrong_kind = result::make(result::Level::usage, result::Summary::not_supported, result::Module::fs, 770);

static_assert(not_found == 0xc880'4478 && already_exists == 0xc820'44be && no_space == 0x0860'44d2);
static_assert(bad_path == 0xe0e0'46be && path_too_long == 0xe0e0'46bf);

[[nodiscard]] constexpr Result of(FileTree::Status status) noexcept {
    switch (status) {
    case FileTree::Status::done: return result::success;
    case FileTree::Status::not_found: return not_found;
    case FileTree::Status::already_exists: return already_exists;
    case FileTree::Status::wrong_kind: return wrong_kind;
    case FileTree::Status::not_empty: return not_empty;
    case FileTree::Status::full: return no_space;
    case FileTree::Status::bad_name: return bad_path;
    }
    return bad_path;
}

} // namespace ravenemu::n3ds::file_result
