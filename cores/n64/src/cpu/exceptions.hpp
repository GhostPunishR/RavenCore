#pragma once

#include <cstdint>

namespace ravenemu::n64 {

// Codes du champ ExcCode de Cause.
enum class Exception : std::uint8_t {
    interrupt = 0,
    tlb_modification = 1,
    tlb_load = 2,
    tlb_store = 3,
    address_load = 4,
    address_store = 5,
    system_call = 8,
    breakpoint = 9,
    reserved_instruction = 10,
    coprocessor_unusable = 11,
    overflow = 12,
    trap = 13,
    floating_point = 15,
};

} // namespace ravenemu::n64
