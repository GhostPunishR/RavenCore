#pragma once

#include <cstdint>
#include <memory>

// Objets du noyau, tenus par les poignées du programme.
namespace ravenemu::n3ds {

class Thread;

class Object {
public:
    Object() = default;
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
    virtual ~Object() = default;
};

// Objet sur lequel un fil peut attendre.
class WaitObject : public Object {
public:
    // Vrai si ce fil n'a pas à attendre.
    [[nodiscard]] virtual bool ready(const Thread& thread) const noexcept = 0;
    // Le fil cesse d'attendre et prend l'objet. Appelée quand `ready`.
    virtual void acquire(Thread& thread) { static_cast<void>(thread); }
};

// Le programme lui-même et ses limites, que rien ici ne distingue : ce ne sont que
// des poignées à présenter.
class Process final : public WaitObject {
public:
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override {
        static_cast<void>(thread);
        return false;
    }
};
class ResourceLimit final : public Object {};

} // namespace ravenemu::n3ds
