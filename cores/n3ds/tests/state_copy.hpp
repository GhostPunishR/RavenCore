#pragma once

#include "check.hpp"

#include "ravenemu/state_archive.hpp"

#include <utility>

// Fait passer un composant dans un autre par son état instantané.
namespace ravenemu::n3ds::testing {

template <class Component>
void copy_state(Component& from, Component& to) {
    ravenemu::detail::BinaryWriter out;
    ravenemu::state::Writer writer{out};
    writer(from);
    const auto bytes = std::move(out).take();
    ravenemu::detail::BinaryReader in{bytes};
    ravenemu::state::Reader reader{in};
    reader(to);
    ravenemu::testing::check(in.exhausted(), "état relu en entier");
}

} // namespace ravenemu::n3ds::testing
