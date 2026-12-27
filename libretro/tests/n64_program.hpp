#pragma once

#include "test_rom.hpp"

#include <cstdint>
#include <vector>

// De quoi écrire, pour les essais de RavenN64, un petit jeu qui parle aux
// manettes et montre ses résultats en points d'image.
namespace ravenemu::n64::testing {

constexpr std::uint32_t screen = 0x00100000;

struct N64Program {
    enum Register : unsigned { zero, video, pixels, serial, cartridge, audio, ram, t0, t1, reply, address };
    static constexpr unsigned and_ = 0x24, or_ = 0x25;

    std::vector<std::uint32_t> code;

    void add(std::uint32_t word) { code.push_back(word); }
    void load(unsigned target, std::uint32_t value) {
        add(mips::lui(target, value >> 16U));
        add(mips::ori(target, target, value & 0xFFFFU));
    }
    void store(unsigned base, int offset, std::uint32_t value) {
        load(t0, value);
        add(mips::sw(t0, base, offset));
    }
    // Attend que le bit 0 d'un registre d'état retombe.
    void wait(unsigned base, int offset) {
        add(mips::lw(t0, base, offset));
        add(mips::nop);
        add(mips::immediate(0x0C, t0, t0, 1)); // ANDI
        add(mips::immediate(0x05, 0, t0, -4)); // BNE
        add(mips::nop);
    }
    // Envoie 64 octets à la PIF, puis lit ses 64 octets de réponse.
    void exchange(std::uint32_t from, std::uint32_t to) {
        store(serial, 0x00, from);
        store(serial, 0x10, 0x1FC007C0);
        wait(serial, 0x18);
        store(serial, 0x00, to);
        store(serial, 0x04, 0x1FC007C0);
        wait(serial, 0x18);
    }
    // Une image de 320 points de 32 bits, à l'adresse `screen`, et les
    // registres dont le reste se sert.
    void show_picture() {
        load(video, 0xA4400000);
        load(pixels, 0xA0000000 + screen);
        load(serial, 0xA4800000);
        load(ram, 0xA0000000);
        store(video, 0x04, screen);
        store(video, 0x08, 320);
        store(video, 0x18, 525);
        store(video, 0x1C, 3093);
        store(video, 0x24, 0x006C02EC);
        store(video, 0x28, 0x002501FF);
        store(video, 0x30, 0x200);
        store(video, 0x34, 0x400);
        store(video, 0x00, 0x303);
    }
};

} // namespace ravenemu::n64::testing
