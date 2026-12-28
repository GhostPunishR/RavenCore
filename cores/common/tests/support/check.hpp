#pragma once

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace ravenemu::testing {

inline void check(bool condition, std::string_view message) {
    if (condition) return;
    // Windows ne montre pas le motif d'une exception non rattrapée.
    std::cerr << "Échec : " << message << std::endl;
    throw std::runtime_error(std::string{message});
}

template <typename Exception, typename Function>
void expect_failure(Function&& function, std::string_view message) {
    try {
        std::forward<Function>(function)();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error(std::string{message});
}

} // namespace ravenemu::testing
