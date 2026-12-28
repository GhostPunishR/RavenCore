#pragma once

#include "cartridge/file_view.hpp"
#include "kernel/object.hpp"
#include "kernel/process_memory.hpp"
#include "kernel/synchronization.hpp"
#include "kernel/thread.hpp"
#include "services/file_session.hpp"
#include "services/folder_session.hpp"
#include "services/open_file.hpp"
#include "services/service.hpp"
#include "storage/file_tree.hpp"

#include "ravenemu/state_archive.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

// Archives des états instantanés de la 3DS. Les objets du programme se tiennent les uns
// les autres : chacun reçoit un numéro à sa première rencontre, où son contenu suit ;
// ensuite, son numéro suffit.
// - `object(pointeur)`, `optional_object(pointeur)` et `objects(liste, maximum)` : des
//   objets partagés ;
// - `link(pointeur)` : simple lien vers un objet déjà numéroté ;
// - `known(service)` : un objet qu'une console neuve a déjà, numéroté des deux côtés ;
// - `contents()` : ce que contiennent les fils et les fichiers, à appeler une fois. Eux
//   seuls forment des chaînes, longues ou même fermées, et ne se lisent donc pas l'un
//   dans l'autre.
namespace ravenemu::n3ds {

// Dans un état, chaque sorte porte son rang dans cette liste.
using AnyObject = std::variant<std::shared_ptr<Event>, std::shared_ptr<Timer>, std::shared_ptr<Mutex>, std::shared_ptr<Semaphore>,
                               std::shared_ptr<AddressArbiter>, std::shared_ptr<Thread>, std::shared_ptr<MemoryBlock>, std::shared_ptr<Session>,
                               std::shared_ptr<Process>, std::shared_ptr<ResourceLimit>, std::shared_ptr<FileSession>,
                               std::shared_ptr<FolderSession>, std::shared_ptr<GameFile>, std::shared_ptr<StoredFile>, std::shared_ptr<FileTree>,
                               std::shared_ptr<FileNode>, std::shared_ptr<Service>>;

namespace object_archive {

template <class T, class... Types>
inline constexpr bool is_one_of = (std::is_same_v<T, Types> || ...);
template <class T>
inline constexpr bool read_later = is_one_of<T, Thread, FileNode>;
template <class T>
inline constexpr bool stateless = is_one_of<T, AddressArbiter, Process, ResourceLimit, GameFile>;

} // namespace object_archive

template <class Self, class Base>
class ObjectArchive : public Base {
public:
    using Base::Base;

    template <class T>
    void object(std::shared_ptr<T>& pointer) {
        self().optional_object(pointer);
        self().require(pointer != nullptr);
    }
    template <class T>
    void objects(std::vector<std::shared_ptr<T>>& list, std::size_t maximum) {
        auto count = static_cast<std::uint32_t>(list.size());
        self().field(count);
        self().require(count <= maximum);
        if constexpr (Self::loading) list.assign(count, nullptr);
        for (auto& pointer : list) object(pointer);
    }
    void contents() {
        // La lecture d'un contenu peut ajouter des objets à la liste.
        for (std::size_t index = 0; index < objects_.size(); ++index)
            std::visit(
                [this]<class T>(const std::shared_ptr<T>& object) {
                    if constexpr (object_archive::read_later<T>) self().field(*object);
                },
                AnyObject{objects_[index]});
    }

protected:
    void content(const AnyObject& any) {
        std::visit(
            [this]<class T>(const std::shared_ptr<T>& object) {
                if constexpr (std::is_same_v<T, Service>) throw std::logic_error("Service inconnu dans un état instantané");
                else if constexpr (!object_archive::read_later<T> && !object_archive::stateless<T>) self().field(*object);
            },
            any);
    }

    std::vector<AnyObject> objects_;  // le n° 1 d'abord ; 0 est l'absence d'objet

private:
    [[nodiscard]] Self& self() noexcept { return static_cast<Self&>(*this); }
};

class StateWriter final : public ObjectArchive<StateWriter, state::BasicWriter<StateWriter>> {
public:
    explicit StateWriter(detail::BinaryWriter& out) : ObjectArchive(out, 4U) {}

    void known(const std::shared_ptr<Service>& service) {
        objects_.emplace_back(service);
        numbers_.emplace(address(service.get()), static_cast<std::uint32_t>(objects_.size()));
    }
    template <class T>
    void optional_object(std::shared_ptr<T>& pointer) {
        const auto next = static_cast<std::uint32_t>(objects_.size() + 1U);
        const auto [found, is_new] = pointer ? numbers_.try_emplace(address(pointer.get()), next) : std::pair{numbers_.end(), false};
        auto number = pointer ? found->second : 0U;
        field(number);
        if (!is_new) return;
        const auto any = identify(pointer, std::make_index_sequence<std::variant_size_v<AnyObject>>{});
        objects_.push_back(any);
        auto kind = static_cast<std::uint8_t>(any.index());
        field(kind);
        content(any);
    }
    template <class T>
    void link(T*& pointer) {
        auto number = numbers_.at(address(pointer));
        field(number);
    }

private:
    // Un même objet se rencontre sous plusieurs de ses types.
    template <class T>
    [[nodiscard]] static const void* address(const T* object) noexcept {
        if constexpr (std::is_polymorphic_v<T>) return dynamic_cast<const void*>(object);
        else return object;
    }
    template <class T, std::size_t... Kind>
    [[nodiscard]] static AnyObject identify(const std::shared_ptr<T>& pointer, std::index_sequence<Kind...>) {
        AnyObject any{std::shared_ptr<Service>{}};
        (try_kind<typename std::variant_alternative_t<Kind, AnyObject>::element_type>(pointer, any), ...);
        return any;
    }
    template <class Exact, class T>
    static void try_kind(const std::shared_ptr<T>& pointer, AnyObject& any) {
        if constexpr (std::is_same_v<Exact, T> && !std::is_polymorphic_v<T>) {
            any = pointer;
        } else if constexpr (std::is_base_of_v<T, Exact> && std::is_polymorphic_v<T>) {
            const auto& object = *pointer;
            if (typeid(object) == typeid(Exact)) any = std::static_pointer_cast<Exact>(pointer);
        }
    }

    std::unordered_map<const void*, std::uint32_t> numbers_;
};

class StateReader final : public ObjectArchive<StateReader, state::BasicReader<StateReader>> {
public:
    // Un fichier du programme se relit dans `romfs`.
    StateReader(detail::BinaryReader& in, FileView romfs) : ObjectArchive(in, 4U), romfs_(std::move(romfs)) {}
    ~StateReader() {
        if (!finished_) unlink();
    }
    StateReader(const StateReader&) = delete;
    StateReader& operator=(const StateReader&) = delete;

    void known(const std::shared_ptr<Service>& service) { objects_.emplace_back(service); }
    template <class T>
    void optional_object(std::shared_ptr<T>& pointer) {
        const auto number = read_number();
        if (number == 0) return pointer.reset();
        if (number > objects_.size()) create();
        pointer = std::visit(
            [this]<class Exact>(const std::shared_ptr<Exact>& object) -> std::shared_ptr<T> {
                constexpr auto fits = std::is_convertible_v<Exact*, T*>;
                require(fits);
                if constexpr (fits) return object;
                else return nullptr;
            },
            objects_[number - 1U]);
    }
    template <class T>
    void link(T*& pointer) {
        const auto number = read_number();
        require(number != 0 && number <= objects_.size());
        const auto* object = std::get_if<std::shared_ptr<T>>(&objects_[number - 1U]);
        require(object != nullptr);
        pointer = object->get();
    }

    // Applique `action` à chaque objet lu de cette sorte.
    template <class T, class Action>
    void each(Action action) {
        for (const auto& any : objects_)
            if (const auto* object = std::get_if<std::shared_ptr<T>>(&any)) action(**object);
    }
    // L'état est accepté : la console garde les liens lus.
    void finish() noexcept { finished_ = true; }

private:
    static constexpr std::size_t largest_count = std::size_t{1} << 20U;

    [[nodiscard]] std::uint32_t read_number() {
        std::uint32_t number = 0;
        field(number);
        require(number <= objects_.size() + 1U && number <= largest_count);
        return number;
    }
    void create() {
        std::uint8_t kind = 0;
        field(kind);
        const auto any = make(kind, std::make_index_sequence<std::variant_size_v<AnyObject>>{});
        objects_.push_back(any);
        content(any);
    }
    template <std::size_t... Kind>
    [[nodiscard]] AnyObject make(std::uint8_t wanted, std::index_sequence<Kind...>) {
        AnyObject any{std::shared_ptr<Service>{}};
        ((Kind == wanted ? static_cast<void>(any = blank<typename std::variant_alternative_t<Kind, AnyObject>::element_type>()) : void()), ...);
        require(wanted != any.index() ? false : !std::holds_alternative<std::shared_ptr<Service>>(any));
        return any;
    }
    // Objet dont le contenu reste à lire.
    template <class T>
    [[nodiscard]] std::shared_ptr<T> blank() const {
        if constexpr (std::is_same_v<T, Event> || std::is_same_v<T, Timer>) return std::make_shared<T>(Reset::one_shot);
        else if constexpr (std::is_same_v<T, Semaphore>) return std::make_shared<T>(0, 0);
        else if constexpr (std::is_same_v<T, Thread>) return std::make_shared<T>(0U, 0U, 0U);
        else if constexpr (std::is_same_v<T, Session> || std::is_same_v<T, FileSession>) return std::make_shared<T>(nullptr);
        else if constexpr (std::is_same_v<T, GameFile>) return std::make_shared<T>(romfs_);
        else if constexpr (std::is_same_v<T, StoredFile>) return std::make_shared<T>(nullptr, nullptr, StoredFile::Access{});
        else if constexpr (std::is_same_v<T, FileTree>) return std::make_shared<T>(FileTree::Limits{});
        else if constexpr (std::is_same_v<T, Service>) return nullptr;
        else if constexpr (std::is_same_v<T, FileNode>) {
            auto node = std::make_shared<T>(true);
            node->removed = true;
            return node;
        } else return std::make_shared<T>();
    }
    // Un état abîmé peut fermer des chaînes, qui se garderaient elles-mêmes en vie.
    void unlink() noexcept {
        each<Thread>([](Thread& thread) { thread.waits_for.clear(); });
        each<FileNode>([](FileNode& node) { node.entries.clear(); });
    }

    FileView romfs_;
    bool finished_{};
};

} // namespace ravenemu::n3ds
