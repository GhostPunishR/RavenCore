#include "check.hpp"
#include "signal_program.hpp"

#include <exception>
#include <iostream>
#include <string>

// Lectures et écritures vectorielles du RSP.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

enum Kind : unsigned { byte = 0, half, word, double_word, quad, rest, packed, unsigned_packed, half_packed, quarter_packed, wrapped, transposed };
constexpr unsigned load = 0x32;
constexpr unsigned store = 0x3A;

constexpr Lanes numbered{0x1011, 0x1213, 0x1415, 0x1617, 0x1819, 0x1A1B, 0x1C1D, 0x1E1F}; // l'octet i vaut 0x10 + i

struct MemoryBench : SignalBench {
    MemoryBench() { number_data(); }
    [[nodiscard]] std::uint8_t at(std::uint32_t address) {
        return static_cast<std::uint8_t>(data(address & 0xFFCU) >> (24U - 8U * (address & 3U)));
    }
    void access(unsigned code, unsigned kind, unsigned vt, unsigned element, std::uint32_t address) {
        unit.set_reg(1, address);
        run({mips::vector_access(code, kind, vt, element, 1)});
    }
};

void plain_accesses_move_bytes() {
    for (unsigned kind = byte; kind <= double_word; ++kind) {
        const unsigned size = 1U << kind;
        for (unsigned element = 0; element < 16; ++element) {
            for (const std::uint32_t address : {0x100U, 0x103U, 0xFFEU}) {
                MemoryBench bench;
                bench.vectors.set_vector(2, numbered);
                bench.access(load, kind, 2, element, address);
                bool right = true;
                for (unsigned i = 0; i < 16; ++i) {
                    const bool loaded = i >= element && i < element + size;
                    right &= bench.vectors.vector(2).byte(i) == static_cast<std::uint8_t>(loaded ? address + i - element : 0x10 + i);
                }
                check(right, "lecture de " + std::to_string(size) + " octets : ce qui dépasse du registre est perdu");

                bench.vectors.set_vector(2, numbered);
                bench.number_data();
                bench.access(store, kind, 2, element, address);
                for (unsigned i = 0; i < size; ++i) right &= bench.at(address + i) == 0x10 + ((element + i) & 15U);
                right &= bench.at(address + size) == static_cast<std::uint8_t>(address + size);
                check(right, "écriture de " + std::to_string(size) + " octets : le registre se lit en boucle");
            }
        }
    }
    MemoryBench bench;
    bench.unit.set_reg(1, 0x200);
    bench.run({mips::vector_access(load, quad, 2, 0, 1, -1), mips::vector_access(load, half, 3, 0, 1, 63)});
    check(bench.vectors.vector(2).byte(0) == 0xF0 && bench.vectors.vector(3).byte(0) == 0x7E, "décalage signé, en unités de l'accès");
}

// Sur une adresse alignée, l'élément garde son effet.
void aligned_rows_follow_the_element() {
    for (unsigned element = 0; element < 16; ++element) {
        MemoryBench bench;
        bench.vectors.set_vector(2, numbered);
        bench.access(load, quad, 2, element, 0x120);
        bool right = true;
        for (unsigned i = 0; i < 16; ++i) right &= bench.vectors.vector(2).byte(i) == (i < element ? 0x10 + i : 0x20 + i - element);
        check(right, "LQV remplit la fin du registre");
        bench.vectors.set_vector(2, numbered);
        bench.access(store, quad, 2, element, 0x120);
        for (unsigned i = 0; i < 16; ++i) right &= bench.at(0x120 + i) == 0x10 + ((element + i) & 15U);
        check(right, "SQV écrit toute la rangée, en boucle");
    }
}

// LQV puis LRV lisent 16 octets à une adresse quelconque ; SQV puis SRV les écrivent.
void two_halves_cover_any_address() {
    for (std::uint32_t offset = 0; offset < 16; ++offset) {
        MemoryBench bench;
        bench.unit.set_reg(1, 0x100 + offset);
        bench.run({mips::vector_access(load, quad, 2, 0, 1), mips::vector_access(load, rest, 2, 0, 1, 1)});
        bool right = true;
        for (unsigned i = 0; i < 16; ++i) right &= bench.vectors.vector(2).byte(i) == static_cast<std::uint8_t>(offset + i);
        check(right, "LQV et LRV");
        bench.vectors.set_vector(2, numbered);
        bench.run({mips::vector_access(store, quad, 2, 0, 1), mips::vector_access(store, rest, 2, 0, 1, 1)});
        for (unsigned i = 0; i < 16; ++i) right &= bench.at(0x100 + offset + i) == 0x10 + i;
        right &= bench.at(0x100 + offset + 16) == static_cast<std::uint8_t>(offset + 16);
        check(right, "SQV et SRV");
    }
    MemoryBench bench;
    bench.vectors.set_vector(2, numbered);
    bench.access(load, quad, 2, 10, 0x102);
    check(bench.vectors.vector(2).byte(9) == 0x19 && bench.vectors.vector(2).byte(10) == 2 && bench.vectors.vector(2).byte(15) == 7,
          "LQV à partir d'un octet du registre");
}

void packed_accesses_hold_a_byte_per_lane() {
    MemoryBench bench;
    bench.access(load, packed, 2, 0, 0x103);
    check(bench.vectors.vector(2).lanes == Lanes{0x0300, 0x0400, 0x0500, 0x0600, 0x0700, 0x0800, 0x0900, 0x0A00}, "LPV : octet haut");
    bench.access(load, unsigned_packed, 2, 0, 0x103);
    check(bench.vectors.vector(2).lanes[0] == 0x0180 && bench.vectors.vector(2).lanes[7] == 0x0500, "LUV : un bit plus bas");
    bench.access(load, packed, 2, 3, 0x100);
    check(bench.vectors.vector(2).lanes[0] == 0x0D00 && bench.vectors.vector(2).lanes[3] == 0, "l'élément recule dans les 16 octets");
    bench.access(load, half_packed, 2, 0, 0x101);
    check(bench.vectors.vector(2).lanes[0] == 0x0080 && bench.vectors.vector(2).lanes[7] == 0x0780, "LHV : un octet sur deux");
    bench.vectors.set_vector(2, numbered);
    bench.access(load, quarter_packed, 2, 0, 0x100);
    check(bench.vectors.vector(2).lanes == Lanes{0, 0x0200, 0x0400, 0x0600, 0x1819, 0x1A1B, 0x1C1D, 0x1E1F}, "LFV : un sur quatre, dans une moitié");
    bench.vectors.set_vector(2, numbered);
    bench.access(load, quarter_packed, 2, 8, 0x100);
    check(bench.vectors.vector(2).lanes == Lanes{0x1011, 0x1213, 0x1415, 0x1617, 0, 0x0200, 0x0400, 0x0600}, "LFV : ou dans l'autre");

    const Lanes lanes{0x1234, 0x5678, 0x9ABC, 0xDEF0, 0x0080, 0x7F80, 0x4000, 0xFFFF};
    const auto stored = [&](unsigned kind, unsigned element, std::uint32_t address) {
        bench.number_data();
        bench.vectors.set_vector(3, lanes);
        bench.access(store, kind, 3, element, address);
    };
    stored(packed, 0, 0x101);
    check(bench.at(0x101) == 0x12 && bench.at(0x104) == 0xDE && bench.at(0x108) == 0xFF && bench.at(0x109) == 9, "SPV : octet haut");
    stored(unsigned_packed, 6, 0x100);
    check(bench.at(0x100) == 0x80 && bench.at(0x101) == 0xFF && bench.at(0x102) == 0x12, "SUV : un bit plus bas, puis comme SPV après la voie 7");
    stored(half_packed, 0, 0x101);
    check(bench.at(0x101) == 0x24 && bench.at(0x103) == 0xAC && bench.at(0x10F) == 0xFF && bench.at(0x102) == 2, "SHV : un octet sur deux");
    stored(quarter_packed, 5, 0x100);
    check(bench.at(0x100) == 0xFF && bench.at(0x104) == 0x01 && bench.at(0x108) == 0xFF && bench.at(0x10C) == 0x80, "SFV : quatre voies de la moitié haute");
    stored(quarter_packed, 2, 0x100);
    check(bench.at(0x100) == 0 && bench.at(0x10C) == 0, "SFV : les autres éléments écrivent zéro");
    stored(wrapped, 2, 0x103);
    check(bench.at(0x103) == 0x56 && bench.at(0x10F) == 0xFF && bench.at(0x100) == 0xFF && bench.at(0x101) == 0x12, "SWV : 16 octets en boucle");

}

// Transposer un carré de huit vecteurs : seize accès, comme dans une DCT.
void transposed_accesses_flip_a_square() {
    MemoryBench bench;
    for (unsigned row = 0; row < 8; ++row) {
        Lanes lanes;
        for (unsigned column = 0; column < 8; ++column) lanes[column] = static_cast<std::uint16_t>(row * 16U + column);
        bench.vectors.set_vector(8 + row, lanes);
    }
    for (unsigned i = 0; i < 8; ++i) bench.access(store, transposed, 8, i * 2U, 0x200 + i * 16U);
    for (unsigned i = 0; i < 8; ++i) bench.access(load, transposed, 16, (16U - i * 2U) & 15U, 0x200 + i * 16U);
    bool right = true;
    for (unsigned row = 0; row < 8; ++row) {
        for (unsigned column = 0; column < 8; ++column) right &= bench.vectors.vector(16 + row).lanes[column] == column * 16U + row;
    }
    check(right, "STV puis LTV transposent");

    // Au milieu d'une rangée de 16 octets, la diagonale reste sur ses voies.
    bench.number_data();
    bench.access(store, transposed, 8, 0, 0x208);
    check(bench.at(0x209) == 0x00 && bench.at(0x211) == 0x44 && bench.at(0x217) == 0x77, "STV : voie 0 du premier, voie 4 du cinquième");
    bench.access(store, transposed, 8, 0, 0x203);
    check(bench.at(0x204) == 0x00 && bench.at(0x206) == 0x11 && bench.at(0x200) == 0x66, "STV mal aligné : la rangée tourne");
    bench.number_data();
    bench.access(load, transposed, 16, 0, 0x208);
    check(bench.vectors.vector(16).lanes[0] == 0x1011 && bench.vectors.vector(20).lanes[4] == 0x0809, "LTV : la seconde moitié vient d'abord");

    bench.number_data();
    const auto before = bench.vectors.vector(8).lanes;
    bench.access(load, wrapped, 8, 0, 0x100);
    check(bench.vectors.vector(8).lanes == before, "LWV n'existe pas");
}

} // namespace

int main() {
    try {
        plain_accesses_move_bytes();
        aligned_rows_follow_the_element();
        two_halves_cover_any_address();
        packed_accesses_hold_a_byte_per_lane();
        transposed_accesses_flip_a_square();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RSP, accès vectoriels : OK\n";
    return 0;
}
