#include <libretro.h>

#include "check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * RavenNDS par sa seule interface Libretro, comme un frontend le voit, sur
 * une ROM écrite pour ce test (programmes assemblés par llvm-mc, source en
 * commentaire) :
 * - l'ARM9 donne la banque A au LCDC, la remplit de rouge et l'affiche sur
 *   l'écran du bas ;
 * - il ajoute 1 au compte rangé à 0020h d'une EEPROM à adresse de 2 octets,
 *   la commande et l'adresse écrites par une fonction, les données par une
 *   autre, comme le SDK : la puce reconnaît ainsi son type ;
 * - puis il recopie sans fin, dans les premiers points de l'écran du bas,
 *   KEYINPUT, l'IPCSYNC que l'ARM7 remplit (X, Y, crayon, charnière
 *   d'EXTKEYIN), et la position du crayon (Y, puis X) que l'ARM7 lit sur
 *   l'écran tactile.
 */
namespace {

using ravenemu::testing::check;

constexpr unsigned width = 256, height = 384, screen_pixels = 256 * 192;
constexpr std::size_t save_capacity = std::size_t{1} << 20U;
constexpr unsigned max_cheats = 1024;  // codes du menu, au plus

const std::initializer_list<std::uint32_t> arm9_program{
    0xe3a00301U,  // mov r0, #0x04000000
    0xe3a01080U,  // mov r1, #0x80
    0xe5c01240U,  // strb r1, [r0, #0x240]     ; VRAMCNT_A : LCDC
    0xe3a01802U,  // mov r1, #0x00020000
    0xe5801000U,  // str r1, [r0]              ; DISPCNT : affichage de la VRAM A
    0xe3a0251aU,  // mov r2, #0x06800000
    0xe3a0301fU,  // mov r3, #0x1f
    0xe1833803U,  // orr r3, r3, r3, lsl #16
    0xe3a04906U,  // mov r4, #0x18000
    // .Lfill:
    0xe4823004U,  // str r3, [r2], #4          ; écran du bas rouge
    0xe2544004U,  // subs r4, r4, #4
    0x1afffffcU,  // bne .Lfill
    0xe3a01000U,  // mov r1, #0
    0xe3a00003U,  // mov r0, #0x03
    0xeb000021U,  // bl .Lcommand              ; RD
    0xe3a00000U,  // mov r0, #0x00
    0xeb00001fU,  // bl .Lcommand
    0xe3a00020U,  // mov r0, #0x20
    0xeb00001dU,  // bl .Lcommand              ; adresse 0020h
    0xe3a01001U,  // mov r1, #1
    0xe3a00000U,  // mov r0, #0
    0xeb000027U,  // bl .Ldata                 ; compte lu, puce relâchée
    0xe2805001U,  // add r5, r0, #1
    0xe3a01001U,  // mov r1, #1
    0xe3a00006U,  // mov r0, #0x06
    0xeb000016U,  // bl .Lcommand              ; WREN
    0xe3a01000U,  // mov r1, #0
    0xe3a00002U,  // mov r0, #0x02
    0xeb000013U,  // bl .Lcommand              ; WR
    0xe3a00000U,  // mov r0, #0x00
    0xeb000011U,  // bl .Lcommand
    0xe3a00020U,  // mov r0, #0x20
    0xeb00000fU,  // bl .Lcommand
    0xe3a01001U,  // mov r1, #1
    0xe20500ffU,  // and r0, r5, #0xff
    0xeb000019U,  // bl .Ldata                 ; compte + 1
    0xe3a00301U,  // mov r0, #0x04000000
    0xe2800c01U,  // add r0, r0, #0x100
    0xe3a0251aU,  // mov r2, #0x06800000
    0xe3a06622U,  // mov r6, #0x02200000
    // .Lloop:
    0xe1d033b0U,  // ldrh r3, [r0, #0x30]      ; KEYINPUT
    0xe1c230b0U,  // strh r3, [r2]
    0xe1d038b0U,  // ldrh r3, [r0, #0x80]      ; IPCSYNC : X, Y, crayon, charnière de l'ARM7
    0xe1c230b2U,  // strh r3, [r2, #2]
    0xe5963000U,  // ldr r3, [r6]              ; position du crayon, de l'ARM7
    0xe1c230b4U,  // strh r3, [r2, #4]         ; Y
    0xe1a03823U,  // mov r3, r3, lsr #16
    0xe1c230b6U,  // strh r3, [r2, #6]         ; X
    0xeafffff6U,  // b .Lloop
    // .Lcommand: un octet sur le SPI de la cartouche (r0), r1 = 1 relâche la puce
    0xe3a02301U,  // mov r2, #0x04000000
    0xe2822e1aU,  // add r2, r2, #0x1a0        ; AUXSPICNT
    0xe3a03a0aU,  // mov r3, #0xa000           ; slot activé, mode SPI
    0xe3510000U,  // cmp r1, #0
    0x03833040U,  // orreq r3, r3, #0x40       ; puce gardée
    0xe1c230b0U,  // strh r3, [r2]
    0xe1c200b2U,  // strh r0, [r2, #2]         ; AUXSPIDATA
    0xe1d230b0U,  // 1: ldrh r3, [r2]
    0xe3130080U,  // tst r3, #0x80             ; occupé ?
    0x1afffffcU,  // bne 1b
    0xe1d200b2U,  // ldrh r0, [r2, #2]
    0xe20000ffU,  // and r0, r0, #0xff
    0xe12fff1eU,  // bx lr
    // .Ldata: la même chose, depuis une autre instruction
    0xe3a02301U,  // mov r2, #0x04000000
    0xe2822e1aU,  // add r2, r2, #0x1a0
    0xe3a03a0aU,  // mov r3, #0xa000
    0xe3510000U,  // cmp r1, #0
    0x03833040U,  // orreq r3, r3, #0x40
    0xe1c230b0U,  // strh r3, [r2]
    0xe1c200b2U,  // strh r0, [r2, #2]
    0xe1d230b0U,  // 1: ldrh r3, [r2]
    0xe3130080U,  // tst r3, #0x80
    0x1afffffcU,  // bne 1b
    0xe1d200b2U,  // ldrh r0, [r2, #2]
    0xe20000ffU,  // and r0, r0, #0xff
    0xe12fff1eU,  // bx lr
};

// ROM de la langue : l'ARM9 affiche la banque A sur l'écran du bas et y
// recopie sans fin, dans le premier point, le mot de la langue des réglages
// utilisateur (0x027FFCE4, bits 0-2).
const std::initializer_list<std::uint32_t> language_arm9_program{
    0xe3a00301U,  // mov r0, #0x04000000
    0xe3a01080U,  // mov r1, #0x80
    0xe5c01240U,  // strb r1, [r0, #0x240]     ; VRAMCNT_A : LCDC
    0xe3a01802U,  // mov r1, #0x00020000
    0xe5801000U,  // str r1, [r0]              ; DISPCNT : affichage de la VRAM A
    0xe59f100cU,  // ldr r1, =0x027ffce4
    0xe3a0251aU,  // mov r2, #0x06800000
    0xe1d130b0U,  // 1: ldrh r3, [r1]          ; langue
    0xe1c230b0U,  // strh r3, [r2]
    0xeafffffcU,  // b 1b
    0x027ffce4U,  // .word 0x027ffce4
};

const std::initializer_list<std::uint32_t> arm7_program{
    0xe3a04301U,  // mov r4, #0x04000000
    0xe2844c01U,  // add r4, r4, #0x100
    0xe3a05622U,  // mov r5, #0x02200000
    // .Lloop:
    0xe1d403b6U,  // ldrh r0, [r4, #0x36]      ; EXTKEYIN
    0xe2001003U,  // and r1, r0, #3            ; X, Y
    0xe20020c0U,  // and r2, r0, #0xc0         ; crayon, charnière
    0xe1811222U,  // orr r1, r1, r2, lsr #4
    0xe1a01401U,  // mov r1, r1, lsl #8
    0xe1c418b0U,  // strh r1, [r4, #0x80]      ; IPCSYNC, vers l'ARM9
    0xe3100040U,  // tst r0, #0x40
    0x1afffff7U,  // bne .Lloop                ; crayon levé
    0xe3a000d0U,  // mov r0, #0xd0
    0xeb000005U,  // bl .Ltouch                ; X
    0xe1a06000U,  // mov r6, r0
    0xe3a00090U,  // mov r0, #0x90
    0xeb000002U,  // bl .Ltouch                ; Y
    0xe1800806U,  // orr r0, r0, r6, lsl #16
    0xe5850000U,  // str r0, [r5]
    0xeaffffefU,  // b .Lloop
    // .Ltouch: conversion de 12 bits de l'écran tactile, commande r0
    0xe3a02301U,  // mov r2, #0x04000000
    0xe2822d07U,  // add r2, r2, #0x1c0        ; SPICNT
    0xe59f3058U,  // ldr r3, =0x8a01           ; écran tactile, 2 MHz, puce gardée
    0xe1c230b0U,  // strh r3, [r2]
    0xe1c200b2U,  // strh r0, [r2, #2]         ; commande
    0xe1d210b0U,  // 1: ldrh r1, [r2]
    0xe3110080U,  // tst r1, #0x80
    0x1afffffcU,  // bne 1b
    0xe3a00000U,  // mov r0, #0
    0xe1c200b2U,  // strh r0, [r2, #2]
    0xe1d210b0U,  // 2: ldrh r1, [r2]
    0xe3110080U,  // tst r1, #0x80
    0x1afffffcU,  // bne 2b
    0xe1d2c0b2U,  // ldrh r12, [r2, #2]        ; poids fort
    0xe59f302cU,  // ldr r3, =0x8201           ; dernier octet : puce relâchée
    0xe1c230b0U,  // strh r3, [r2]
    0xe1c200b2U,  // strh r0, [r2, #2]
    0xe1d210b0U,  // 3: ldrh r1, [r2]
    0xe3110080U,  // tst r1, #0x80
    0x1afffffcU,  // bne 3b
    0xe1d200b2U,  // ldrh r0, [r2, #2]
    0xe20cc0ffU,  // and r12, r12, #0xff
    0xe20000ffU,  // and r0, r0, #0xff
    0xe180040cU,  // orr r0, r0, r12, lsl #8
    0xe1a001a0U,  // mov r0, r0, lsr #3        ; 12 bits
    0xe12fff1eU,  // bx lr
    0x00008a01U,  // .word 0x8a01
    0x00008201U,  // .word 0x8201
};

// Seconde ROM, pour la Flash provisoire : l'ARM9 lit le compte à 000020h
// avec une adresse de 3 octets (la puce se prend pour une Flash de 1 Mio en
// attendant une écriture), puis attend A ou B pour écrire le compte + 1 avec
// WR (02h), à 000030h ou 000040h : la puce devient une EEPROM de 128 Kio.
const std::initializer_list<std::uint32_t> flash_arm9_program{
    0xe3a01000U,  // mov r1, #0
    0xe3a00003U,  // mov r0, #0x03
    0xeb000023U,  // bl .Lcommand              ; RD
    0xe3a00000U,  // mov r0, #0x00
    0xeb000021U,  // bl .Lcommand
    0xe3a00000U,  // mov r0, #0x00
    0xeb00001fU,  // bl .Lcommand
    0xe3a00020U,  // mov r0, #0x20
    0xeb00001dU,  // bl .Lcommand              ; adresse 000020h sur 3 octets
    0xe3a01001U,  // mov r1, #1
    0xe3a00000U,  // mov r0, #0
    0xeb000027U,  // bl .Ldata                 ; compte, puce relâchée
    0xe2805001U,  // add r5, r0, #1
    0xe3a06301U,  // mov r6, #0x04000000
    0xe2866c01U,  // add r6, r6, #0x100
    // .Lwait:
    0xe1d633b0U,  // ldrh r3, [r6, #0x30]      ; KEYINPUT
    0xe3130001U,  // tst r3, #1
    0x03a07030U,  // moveq r7, #0x30           ; A : à 000030h
    0x0a000003U,  // beq .Lwrite
    0xe3130002U,  // tst r3, #2
    0x03a07040U,  // moveq r7, #0x40           ; B : à 000040h
    0x0a000000U,  // beq .Lwrite
    0xeafffff7U,  // b .Lwait
    // .Lwrite:
    0xe3a01001U,  // mov r1, #1
    0xe3a00006U,  // mov r0, #0x06
    0xeb00000cU,  // bl .Lcommand              ; WREN
    0xe3a01000U,  // mov r1, #0
    0xe3a00002U,  // mov r0, #0x02
    0xeb000009U,  // bl .Lcommand              ; WR : EEPROM de 128 Kio
    0xe3a00000U,  // mov r0, #0x00
    0xeb000007U,  // bl .Lcommand
    0xe3a00000U,  // mov r0, #0x00
    0xeb000005U,  // bl .Lcommand
    0xe1a00007U,  // mov r0, r7
    0xeb000003U,  // bl .Lcommand
    0xe3a01001U,  // mov r1, #1
    0xe20500ffU,  // and r0, r5, #0xff
    0xeb00000dU,  // bl .Ldata                 ; compte + 1
    0xeafffffeU,  // .Ldone: b .Ldone
    // .Lcommand et .Ldata : comme dans arm9_program
    0xe3a02301U,  // mov r2, #0x04000000
    0xe2822e1aU,  // add r2, r2, #0x1a0        ; AUXSPICNT
    0xe3a03a0aU,  // mov r3, #0xa000           ; slot activé, mode SPI
    0xe3510000U,  // cmp r1, #0
    0x03833040U,  // orreq r3, r3, #0x40       ; puce gardée
    0xe1c230b0U,  // strh r3, [r2]
    0xe1c200b2U,  // strh r0, [r2, #2]         ; AUXSPIDATA
    0xe1d230b0U,  // 1: ldrh r3, [r2]
    0xe3130080U,  // tst r3, #0x80
    0x1afffffcU,  // bne 1b
    0xe1d200b2U,  // ldrh r0, [r2, #2]
    0xe20000ffU,  // and r0, r0, #0xff
    0xe12fff1eU,  // bx lr
    0xe3a02301U,  // .Ldata: mov r2, #0x04000000
    0xe2822e1aU,  // add r2, r2, #0x1a0
    0xe3a03a0aU,  // mov r3, #0xa000
    0xe3510000U,  // cmp r1, #0
    0x03833040U,  // orreq r3, r3, #0x40
    0xe1c230b0U,  // strh r3, [r2]
    0xe1c200b2U,  // strh r0, [r2, #2]
    0xe1d230b0U,  // 1: ldrh r3, [r2]
    0xe3130080U,  // tst r3, #0x80
    0x1afffffcU,  // bne 1b
    0xe1d200b2U,  // ldrh r0, [r2, #2]
    0xe20000ffU,  // and r0, r0, #0xff
    0xe12fff1eU,  // bx lr
};

// ARM7 qui dort (SWI Sleep), réveillé par le couvercle.
const std::initializer_list<std::uint32_t> sleeping_arm7_program{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03501U,  // mov r3, #0x400000
    0xe5823210U,  // str r3, [r2, #0x210]      ; IE : couvercle (IRQ 22)
    0xef070000U,  // swi #0x070000             ; Sleep
    0xeafffffeU,  // b .
};

void put32(std::vector<std::uint8_t>& rom, std::size_t at, std::uint32_t value) {
    for (unsigned byte = 0; byte < 4; ++byte) rom[at + byte] = static_cast<std::uint8_t>(value >> (8U * byte));
}
// CRC-16 de l'en-tête (GBATEK, « DS Cartridge Header »).
std::uint16_t crc16(std::span<const std::uint8_t> bytes) {
    std::uint32_t crc = 0xffffU;
    for (const auto byte : bytes) {
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc & 1U) != 0 ? (crc >> 1U) ^ 0xa001U : crc >> 1U;
    }
    return static_cast<std::uint16_t>(crc);
}
std::vector<std::uint8_t> test_rom(std::initializer_list<std::uint32_t> arm9 = arm9_program,
                                   std::initializer_list<std::uint32_t> arm7 = arm7_program) {
    std::vector<std::uint8_t> rom(0x800);
    const std::string_view title{"RAVENTEST###"};
    std::copy(title.begin(), title.end(), rom.begin());
    const auto place = [&](std::size_t header, std::size_t offset, std::uint32_t address,
                           std::initializer_list<std::uint32_t> code) {
        put32(rom, header, static_cast<std::uint32_t>(offset));
        put32(rom, header + 4, address);
        put32(rom, header + 8, address);
        put32(rom, header + 12, static_cast<std::uint32_t>(code.size() * 4));
        for (const auto word : code) {
            put32(rom, offset, word);
            offset += 4;
        }
    };
    place(0x20, 0x200, 0x0200'0000U, arm9);
    place(0x30, 0x400, 0x037f'8000U, arm7);
    const auto crc = crc16(std::span<const std::uint8_t>{rom}.first(0x15e));
    rom[0x15e] = static_cast<std::uint8_t>(crc);
    rom[0x15f] = static_cast<std::uint8_t>(crc >> 8U);
    return rom;
}

// Le frontend simulé.
bool pixel_format_requested = false;
std::vector<retro_input_descriptor> descriptors;
std::string last_message;
int av_flags = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
std::vector<std::uint32_t> frame;
unsigned frame_width = 0, frame_height = 0;
std::size_t frame_pitch = 0;
std::size_t audio_frames = 0;
std::uint64_t audio_sum = 0;
std::array<bool, 16> held{};
struct Pointer { bool pressed; int x, y; };
Pointer pointer{};
// Options : celles déclarées, les valeurs choisies, le signal de changement.
std::vector<std::string> declared_options;
std::map<std::string, std::string> option_values;
bool options_changed = false;
std::optional<unsigned> frontend_language;
std::optional<retro_game_geometry> new_geometry;
// RetroAchievements : le cœur s'y dit prêt, et la carte mémoire déclarée.
bool achievements_supported = false;
std::vector<retro_memory_descriptor> memory_map;
unsigned memory_maps_declared = 0;

void log_printf(retro_log_level, const char*, ...) {}
bool environment(unsigned command, void* value) {
    switch (command) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        static_cast<retro_log_callback*>(value)->log = log_printf;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        pixel_format_requested = true;
        return *static_cast<retro_pixel_format*>(value) == RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        descriptors.clear();
        for (auto* d = static_cast<const retro_input_descriptor*>(value); d->description; ++d) descriptors.push_back(*d);
        return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE:
        last_message = static_cast<const retro_message*>(value)->msg;
        return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
        *static_cast<int*>(value) = av_flags;
        return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *static_cast<unsigned*>(value) = 2;
        return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        for (const auto* option = static_cast<const retro_core_options_v2*>(value)->definitions; option->key; ++option)
            declared_options.emplace_back(option->key);
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* variable = static_cast<retro_variable*>(value);
        const auto found = option_values.find(variable->key);
        if (found == option_values.end()) return false;
        variable->value = found->second.c_str();
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *static_cast<bool*>(value) = std::exchange(options_changed, false);
        return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE:
        if (!frontend_language) return false;
        *static_cast<unsigned*>(value) = *frontend_language;
        return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
        new_geometry = *static_cast<const retro_game_geometry*>(value);
        return true;
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
        achievements_supported = *static_cast<const bool*>(value);
        return true;
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: {
        const auto* map = static_cast<const retro_memory_map*>(value);
        memory_map.assign(map->descriptors, map->descriptors + map->num_descriptors);
        ++memory_maps_declared;
        return true;
    }
    default:
        return false;
    }
}
void video(const void* data, unsigned shown_width, unsigned shown_height, std::size_t pitch) {
    frame_width = shown_width;
    frame_height = shown_height;
    frame_pitch = pitch;
    if (!data) return;
    const auto* pixels = static_cast<const std::uint32_t*>(data);
    frame.assign(pixels, pixels + std::size_t{shown_width} * shown_height);
}
std::size_t audio(const std::int16_t* samples, std::size_t frames) {
    audio_frames += frames;
    for (std::size_t index = 0; index < 2 * frames; ++index)
        audio_sum = audio_sum * 31U + static_cast<std::uint16_t>(samples[index]);
    return frames;
}
void input_poll() {}
std::int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port != 0 || index != 0) return 0;
    if (device == RETRO_DEVICE_JOYPAD) return id < held.size() && held[id] ? 1 : 0;
    if (device != RETRO_DEVICE_POINTER) return 0;
    if (id == RETRO_DEVICE_ID_POINTER_PRESSED) return pointer.pressed ? 1 : 0;
    if (id == RETRO_DEVICE_ID_POINTER_X) return static_cast<std::int16_t>(pointer.x);
    if (id == RETRO_DEVICE_ID_POINTER_Y) return static_cast<std::int16_t>(pointer.y);
    return 0;
}

// Le milieu du point `pixel` d'une image de `size` points, en coordonnées du pointeur.
int pointer_at(unsigned pixel, unsigned size) {
    return static_cast<int>(((2 * pixel + 1) * 0x10000U) / (2 * size)) - 0x8000;
}
// Couleur de 15 bits d'un point de l'écran du bas, telle que l'ARM9 l'a écrite.
unsigned bottom_value(unsigned index) {
    const auto pixel = frame.at(screen_pixels + index);
    return ((pixel >> 19U) & 31U) | (((pixel >> 11U) & 31U) << 5U) | (((pixel >> 3U) & 31U) << 10U);
}
void run(unsigned frames) {
    for (unsigned index = 0; index < frames; ++index) retro_run();
}
std::uint8_t* save_ram() { return static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM)); }
bool load(std::vector<std::uint8_t>& rom) {
    retro_game_info game{};
    game.data = rom.data();
    game.size = rom.size();
    return retro_load_game(&game);
}

void metadata_test() {
    retro_system_info system{};
    retro_get_system_info(&system);
    check(retro_api_version() == RETRO_API_VERSION && std::string(system.library_name) == "RavenNDS" &&
              std::string(system.library_version) == RAVENEMU_VERSION && std::string(system.valid_extensions) == "nds" &&
              !system.need_fullpath,
          "nom, version et extension de RavenNDS");
    retro_system_av_info av{};
    retro_get_system_av_info(&av);
    check(av.geometry.base_width == width && av.geometry.base_height == height && av.geometry.max_width == 2 * width &&
              av.geometry.max_height == height && std::abs(av.geometry.aspect_ratio - 2.0f / 3.0f) < 1e-6f,
          "les deux écrans l'un sous l'autre : 256 × 384, jusqu'à 512 de large côte à côte");
    const auto declared = [](const char* key) { return std::find(declared_options.begin(), declared_options.end(), key) != declared_options.end(); };
    check(declared("ravenemu_nds_screen_layout") && declared("ravenemu_nds_language") && declared("ravenemu_nds_render_thread"),
          "options déclarées : écrans, langue et rendu 3D sur un fil");
    check(std::abs(av.timing.fps - 33'513'982.0 / (355.0 * 6.0 * 263.0)) < 1e-9 &&
              std::abs(av.timing.sample_rate - 33'513'982.0 / 1024.0) < 1e-9,
          "59,83 images par seconde, son à 32 728,5 Hz");
    check(retro_serialize_size() == 0 && retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0 && !save_ram() &&
              retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 0 && !retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM),
          "sans jeu : ni état, ni sauvegarde, ni RAM");
    check(achievements_supported, "RetroAchievements pris en charge");
}

void refused_rom_test() {
    check(!retro_load_game(nullptr), "aucun jeu : refusé");
    std::vector<std::uint8_t> garbage(100, 0x42);
    check(!load(garbage) && last_message.find("jeu refusé") != std::string::npos, "ROM trop courte : refusée, et dit");
    auto rom = test_rom();
    rom[0x15e] ^= 1U;
    check(!load(rom) && retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0, "CRC de l'en-tête faux : refusé");
}

// Le frontend recopie une sauvegarde brute de 64 Kio dans SAVE_RAM après le
// chargement ; le jeu lit son compte, 41, et écrit 42.
std::vector<std::uint8_t> load_with_save(std::vector<std::uint8_t>& rom) {
    check(load(rom) && pixel_format_requested, "ROM de test chargée, en XRGB8888");
    check(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == save_capacity &&
              std::all_of(save_ram(), save_ram() + save_capacity, [](std::uint8_t byte) { return byte == 0xff; }),
          "SAVE_RAM : 1 Mio, vierge");
    check(retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 4U << 20U && !retro_get_memory_data(RETRO_MEMORY_RTC) &&
              retro_get_memory_size(RETRO_MEMORY_VIDEO_RAM) == 0,
          "SAVE_RAM et SYSTEM_RAM exposées, rien d'autre");
    std::vector<std::uint8_t> file(64 * 1024);
    for (std::size_t index = 0; index < file.size(); ++index) file[index] = static_cast<std::uint8_t>(index * 13U + 7U);
    file[0x20] = 41;
    std::copy(file.begin(), file.end(), save_ram());
    return file;
}

void video_and_audio_test() {
    run(1);  // la machine démarre à la ligne 0 : sa première image s'arrête au V-Blank
    audio_frames = 0;
    run(3);
    check(frame_width == width && frame_height == height && frame_pitch == width * 4 && frame.size() == width * height,
          "une image de 256 × 384 par appel");
    check((frame[screen_pixels + 100] & 0xffffffU) == 0xff0000U && (frame.back() & 0xffffffU) == 0xff0000U,
          "écran du bas : la VRAM rouge");
    check((frame[0] & 0xffffffU) == 0xffffffU, "écran du haut : moteur B éteint, blanc");
    check(audio_frames >= 3 * 546 && audio_frames <= 3 * 548, "environ 547 paires d'échantillons par image");
    av_flags = RETRO_AV_ENABLE_VIDEO;
    audio_frames = 0;
    run(1);
    check(audio_frames == 0, "son non voulu : rien de livré");
    av_flags = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
    run(1);
    check(audio_frames >= 546 && audio_frames <= 548, "son d'une image non voulue retiré, pas accumulé");
}

void save_test(const std::vector<std::uint8_t>& file) {
    const auto* save = save_ram();
    check(save[0x20] == 42, "compte lu dans la sauvegarde du frontend, puis écrit + 1");
    check(std::equal(file.begin() + 0x21, file.end(), save + 0x21) && std::equal(file.begin(), file.begin() + 0x20, save),
          "EEPROM de 64 Kio détectée : le reste du fichier inchangé");
    check(std::all_of(save + file.size(), save + save_capacity, [](std::uint8_t byte) { return byte == 0xff; }),
          "au-delà de la puce : 0xFF");
}

void buttons_test() {
    run(1);
    check(bottom_value(0) == 0x3ff && bottom_value(1) == 0x7, "rien d'appuyé : KEYINPUT 3FFh ; X, Y, crayon levés");
    held[RETRO_DEVICE_ID_JOYPAD_A] = held[RETRO_DEVICE_ID_JOYPAD_START] = true;
    held[RETRO_DEVICE_ID_JOYPAD_UP] = held[RETRO_DEVICE_ID_JOYPAD_L] = true;
    held[RETRO_DEVICE_ID_JOYPAD_X] = true;
    run(1);
    check(bottom_value(0) == (0x3ffU & ~0x249U) && bottom_value(1) == 0x6, "A, Start, haut, L dans KEYINPUT ; X dans EXTKEYIN");
    held = {};
    held[RETRO_DEVICE_ID_JOYPAD_LEFT] = held[RETRO_DEVICE_ID_JOYPAD_RIGHT] = true;
    held[RETRO_DEVICE_ID_JOYPAD_B] = held[RETRO_DEVICE_ID_JOYPAD_R] = held[RETRO_DEVICE_ID_JOYPAD_SELECT] = true;
    held[RETRO_DEVICE_ID_JOYPAD_Y] = true;
    run(1);
    check(bottom_value(0) == (0x3ffU & ~0x106U) && bottom_value(1) == 0x5,
          "gauche et droite ensemble : aucune ; B, Select, R ; Y");
    held = {};
    held[RETRO_DEVICE_ID_JOYPAD_UP] = held[RETRO_DEVICE_ID_JOYPAD_DOWN] = held[RETRO_DEVICE_ID_JOYPAD_LEFT] = true;
    run(1);
    check(bottom_value(0) == (0x3ffU & ~0x20U), "haut et bas ensemble : aucun ; gauche seule");
    held = {};
    held[RETRO_DEVICE_ID_JOYPAD_DOWN] = held[RETRO_DEVICE_ID_JOYPAD_RIGHT] = true;
    run(1);
    check(bottom_value(0) == (0x3ffU & ~0x90U), "bas et droite");
    held = {};
}

void touch_test() {
    pointer = {true, pointer_at(100, width), pointer_at(192 + 50, height)};
    run(2);
    check(bottom_value(1) == 0x3 && bottom_value(3) == 101U * 16U && bottom_value(2) == 51U * 16U,
          "pointeur sur l'écran du bas : crayon posé en (100, 50)");
    pointer = {true, pointer_at(255, width), pointer_at(383, height)};
    run(2);
    check(bottom_value(3) == 0xfffU && bottom_value(2) == 192U * 16U, "coin en bas à droite : (255, 191), X au plus FFFh");
    pointer = {true, pointer_at(100, width), pointer_at(191, height)};
    run(1);
    check(bottom_value(1) == 0x7, "pointeur sur l'écran du haut : crayon levé");
    pointer = {false, pointer_at(100, width), pointer_at(300, height)};
    run(1);
    check(bottom_value(1) == 0x7, "pointeur relâché : crayon levé");
}

void set_option(const char* key, const char* value) {
    option_values[key] = value;
    options_changed = true;
}

// Côte à côte, en jeu : nouvelle géométrie, le haut à gauche, le bas à droite,
// et le crayon sur la moitié droite.
void layout_test() {
    set_option("ravenemu_nds_screen_layout", "left_right");
    new_geometry.reset();
    pointer = {true, pointer_at(256 + 40, 2 * width), pointer_at(30, height / 2)};
    run(2);
    check(new_geometry && new_geometry->base_width == 2 * width && new_geometry->base_height == height / 2 &&
              new_geometry->max_width == 2 * width && std::abs(new_geometry->aspect_ratio - 8.0f / 3.0f) < 1e-6f,
          "côte à côte : géométrie de 512 × 192 donnée au frontend");
    check(frame_width == 2 * width && frame_height == height / 2 && frame_pitch == 2 * width * 4, "côte à côte : image de 512 × 192");
    const auto bottom_at = [](unsigned index) {  // point `index` de l'écran du bas, à droite de chaque ligne
        const auto pixel = frame.at((index / 256U) * 512U + 256U + index % 256U);
        return ((pixel >> 19U) & 31U) | (((pixel >> 11U) & 31U) << 5U) | (((pixel >> 3U) & 31U) << 10U);
    };
    check((frame[0] & 0xffffffU) == 0xffffffU && (frame[256 + 100] & 0xffffffU) == 0xff0000U, "le haut à gauche, le bas à droite");
    check(bottom_at(1) == 0x3 && bottom_at(3) == 41U * 16U && bottom_at(2) == 31U * 16U, "crayon posé en (40, 30) de l'écran du bas");
    pointer = {true, pointer_at(100, 2 * width), pointer_at(30, height / 2)};
    run(1);
    check(bottom_at(1) == 0x7, "pointeur sur l'écran du haut, à gauche : crayon levé");
    pointer = {};
    set_option("ravenemu_nds_screen_layout", "top_bottom");
    run(1);
    check(frame_width == width && frame_height == height && new_geometry->base_height == height, "retour aux écrans l'un sous l'autre");
}

// Langue de la console : choisie, ou celle du frontend, appliquée à chaque
// machine neuve (chargement, redémarrage).
void language_test() {
    retro_unload_game();
    auto rom = test_rom(language_arm9_program, {0xeafffffeU});
    const auto language = [&] {
        run(2);
        return bottom_value(0) & 7U;
    };
    option_values.clear();
    frontend_language.reset();
    check(load(rom) && language() == 2, "sans option ni langue du frontend : français, comme avant");
    retro_unload_game();
    frontend_language = RETRO_LANGUAGE_GERMAN;
    check(load(rom) && language() == 3, "automatique : la langue du frontend, l'allemand");
    retro_unload_game();
    frontend_language = RETRO_LANGUAGE_KOREAN;
    check(load(rom) && language() == 1, "langue du frontend inconnue du DS : l'anglais");
    set_option("ravenemu_nds_language", "ja");
    check(language() == 1, "changement en jeu : appliqué au redémarrage seulement");
    retro_reset();
    check(language() == 0, "redémarrage : japonais");
    retro_unload_game();
    set_option("ravenemu_nds_language", "it");
    check(load(rom) && language() == 4, "langue choisie : l'italien, quelle que soit celle du frontend");
    option_values.clear();
    frontend_language.reset();
}

std::vector<std::uint8_t> serialize() {
    std::vector<std::uint8_t> state(retro_serialize_size());
    check(!state.empty() && retro_serialize(state.data(), state.size()), "état instantané écrit");
    return state;
}
// Deux images avec A, puis l'image et une empreinte du son.
std::pair<std::vector<std::uint32_t>, std::uint64_t> play() {
    held[RETRO_DEVICE_ID_JOYPAD_A] = true;
    audio_sum = 0;
    run(2);
    held = {};
    return {frame, audio_sum};
}

void state_test() {
    const auto state = serialize();
    check(retro_serialize_size() == state.size() && std::memcmp(state.data(), "RVL1", 4) == 0, "taille fixe, en-tête RVL1");
    std::vector<std::uint8_t> small(state.size() - 1);
    check(!retro_serialize(small.data(), small.size()) && !retro_serialize(nullptr, state.size()), "tampon trop petit ou absent : refusé");
    const auto first = play();
    check(retro_unserialize(state.data(), state.size()), "état relu");
    check(play() == first, "même image et même son après l'état relu");
    auto damaged = state;
    damaged[0] = 'X';
    check(!retro_unserialize(damaged.data(), damaged.size()), "en-tête faux : refusé");
    damaged = state;
    damaged[4] = 0xff, damaged[5] = 0xff, damaged[6] = 0xff, damaged[7] = 0x7f;
    check(!retro_unserialize(damaged.data(), damaged.size()), "longueur au-delà des données : refusée");
    damaged = state;
    damaged[8] ^= 0xffU;  // l'en-tête de l'état de la machine
    check(!retro_unserialize(damaged.data(), damaged.size()), "état de la machine faux : refusé");
    check(!retro_unserialize(state.data(), 4), "état tronqué : refusé");
    pointer = {true, pointer_at(10, width), pointer_at(192 + 20, height)};
    run(2);
    pointer = {};
    check(bottom_value(3) == 11U * 16U && bottom_value(2) == 21U * 16U, "après les refus, le jeu continue");
}

// Rendu 3D sans fil, puis de nouveau sur un fil, changé en jeu : mêmes images,
// même son, même état.
void render_thread_test() {
    const auto state = serialize();
    const auto threaded = play();
    const auto threaded_state = serialize();
    set_option("ravenemu_nds_render_thread", "disabled");
    check(retro_unserialize(state.data(), state.size()) && play() == threaded, "sans le fil du rendu 3D : même image et même son");
    check(serialize() == threaded_state, "sans le fil du rendu 3D : même état");
    set_option("ravenemu_nds_render_thread", "enabled");
    check(retro_unserialize(state.data(), state.size()) && play() == threaded && serialize() == threaded_state,
          "le fil rendu : même image, même son, même état");
}

// Redémarrage : le compte passe à 43 ; un état d'avant le ramène à 42, la puce
// de l'état devenant la sauvegarde.
void reset_test() {
    const auto state = serialize();
    retro_reset();
    run(2);
    check(save_ram()[0x20] == 43, "redémarrage : le jeu relit 42 et écrit 43");
    save_ram()[0x30000] = 0x55;  // au-delà de la puce : un reste d'une autre sauvegarde
    check(retro_unserialize(state.data(), state.size()) && save_ram()[0x20] == 42, "état relu : la sauvegarde suit sa puce");
    check(save_ram()[0x30000] == 0xff && retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == save_capacity,
          "état relu : au-delà de sa puce, 0xFF ; SAVE_RAM garde sa taille");
    run(2);
    check(save_ram()[0x20] == 42, "après l'état, le jeu tourne dans sa boucle, sans écrire");
}

// Un état pris avant toute lecture de la puce : relu, la puce reprend la
// sauvegarde du moment.
void state_before_detection_test(std::vector<std::uint8_t>& rom) {
    retro_unload_game();
    check(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0 && retro_serialize_size() == 0, "jeu retiré");
    load_with_save(rom);
    const auto state = serialize();
    run(2);
    check(save_ram()[0x20] == 42, "41 + 1");
    check(retro_unserialize(state.data(), state.size()) && save_ram()[0x20] == 42, "état sans puce : sauvegarde gardée");
    run(2);
    check(save_ram()[0x20] == 43, "le jeu repart du début et lit la sauvegarde du moment");
}

// Un état pris pendant la Flash provisoire : relu après une première
// écriture (A, à 000030h), puis une autre (B, à 000040h). L'EEPROM qui se
// décide alors prend le contenu de l'état, pas la sauvegarde écrite après lui.
void provisional_flash_test() {
    retro_unload_game();
    auto rom = test_rom(flash_arm9_program, {0xeafffffeU});
    check(load(rom), "ROM de la Flash provisoire chargée");
    std::vector<std::uint8_t> file(128 * 1024, 0x5a);
    file[0x20] = 41;
    file[0x30] = 0x33;
    file[0x40] = 0x44;
    std::copy(file.begin(), file.end(), save_ram());
    run(2);
    const auto state = serialize();
    held[RETRO_DEVICE_ID_JOYPAD_A] = true;
    run(2);
    held = {};
    check(save_ram()[0x30] == 42 && save_ram()[0x40] == 0x44 && save_ram()[0x21] == 0x5a,
          "A : EEPROM de 128 Kio décidée, le compte + 1 à 000030h");
    check(retro_unserialize(state.data(), state.size()) && save_ram()[0x30] == 0x33 && save_ram()[0x20] == 41 &&
              save_ram()[0x30000] == 0xff,
          "état de la Flash provisoire relu : sa puce devient la sauvegarde");
    held[RETRO_DEVICE_ID_JOYPAD_B] = true;
    run(2);
    held = {};
    check(save_ram()[0x40] == 42 && save_ram()[0x30] == 0x33 && save_ram()[0x21] == 0x5a,
          "B : l'EEPROM reprend le contenu de l'état, sans l'écriture d'après lui");
}

// La mémoire de RetroAchievements : la RAM principale et la DTCM, aux adresses
// de rcheevos, et qui gardent leur adresse au redémarrage et à l'état relu.
// L'ARM9 de la ROM recopie sans fin le mot de 02200000h (Y, puis X) dans les
// points 2 et 3 de l'écran du bas : un mot que l'hôte y écrit se voit à l'image.
void achievements_test() {
    retro_unload_game();
    auto rom = test_rom();
    const auto declared = memory_maps_declared;
    check(load(rom) && memory_maps_declared == declared + 1 && memory_map.size() == 2, "carte mémoire déclarée au chargement");
    auto* ram = static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    const auto& main = memory_map[0];
    const auto& dtcm = memory_map[1];
    check(main.ptr == ram && main.offset == 0 && main.start == 0x0200'0000U && main.len == 4U << 20U && main.select == 0 &&
              main.flags == RETRO_MEMDESC_SYSTEM_RAM,
          "RAM principale : 4 Mio à 02000000h, SYSTEM_RAM");
    check(dtcm.ptr && dtcm.offset == 0 && dtcm.start == 0x0e00'0000U && dtcm.len == 16U * 1024U && dtcm.select == 0 &&
              dtcm.flags == RETRO_MEMDESC_SYSTEM_RAM,
          "DTCM : 16 Kio à 0E000000h, comme le veut rcheevos");
    check(std::equal(rom.begin() + 0x200, rom.begin() + 0x220, ram), "la RAM principale contient le programme de l'ARM9");
    auto* tcm = static_cast<std::uint8_t*>(dtcm.ptr);
    const auto shows = [&](std::uint16_t y, std::uint16_t x) {
        const std::array<std::uint8_t, 4> word{static_cast<std::uint8_t>(y), static_cast<std::uint8_t>(y >> 8U),
                                               static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(x >> 8U)};
        std::copy(word.begin(), word.end(), ram + 0x20'0000);
        run(2);
        return bottom_value(2) == y && bottom_value(3) == x;
    };
    check(shows(0x1234, 0x0567), "un mot écrit par l'hôte en RAM principale : le jeu le lit");
    tcm[0x100] = 0xa5;
    const auto state = serialize();
    tcm[0x100] = 0x5a;
    retro_reset();
    check(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM) == ram && memory_maps_declared == declared + 1,
          "redémarrage : la RAM garde son adresse, la carte reste valable");
    check(std::equal(rom.begin() + 0x200, rom.begin() + 0x220, ram) && ram[0x20'0000] == 0 && tcm[0x100] == 0,
          "redémarrage : aux mêmes adresses, la mémoire de la machine neuve");
    check(shows(0x0222, 0x0111), "redémarrage : l'hôte écrit toujours dans la mémoire du jeu");
    check(retro_unserialize(state.data(), state.size()) && retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM) == ram &&
              memory_maps_declared == declared + 1,
          "état relu : la RAM garde son adresse, la carte reste valable");
    check(ram[0x20'0000] == 0x34 && ram[0x20'0003] == 0x05 && tcm[0x100] == 0xa5, "état relu : aux mêmes adresses, la mémoire de l'état");
    check(shows(0x0444, 0x0333), "état relu : l'hôte écrit toujours dans la mémoire du jeu");
    retro_unload_game();
    check(!retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM) && retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 0, "jeu retiré : plus de RAM");
}

// Le couvercle : L2 le ferme ou l'ouvre, à chaque appui. Fermé, les écrans
// sont noirs et le crayon ignoré : l'ARM7 de la ROM, qui range la position du
// crayon à 02200000h tant qu'il est posé, n'y écrit rien. Un état relu le
// remet comme il y était ; un redémarrage l'ouvre. Un jeu qui dort a aussi
// les écrans noirs, et se tait.
bool dark() {
    return frame.size() == std::size_t{width} * height &&
           std::all_of(frame.begin(), frame.end(), [](std::uint32_t pixel) { return (pixel & 0xff'ffffU) == 0; });
}
void press_lid_button() {
    held[RETRO_DEVICE_ID_JOYPAD_L2] = true;
    run(1);
    held[RETRO_DEVICE_ID_JOYPAD_L2] = false;
    run(1);
}
void lid_test() {
    auto rom = test_rom();
    check(load(rom), "jeu chargé");
    auto* ram = static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    run(2);
    check(!dark() && bottom_value(1) == 0x7, "couvercle ouvert : les écrans, la charnière ouverte");
    last_message.clear();
    held[RETRO_DEVICE_ID_JOYPAD_L2] = true;
    run(1);
    check(dark() && last_message == "Couvercle fermé (L2 pour l'ouvrir)", "L2 : couvercle fermé, écrans noirs, message");
    last_message.clear();
    run(2);
    check(dark() && last_message.empty(), "L2 tenu : le couvercle reste fermé");
    held[RETRO_DEVICE_ID_JOYPAD_L2] = false;
    std::fill_n(ram + 0x20'0000, 4, std::uint8_t{0});
    pointer = {true, pointer_at(30, width), pointer_at(192 + 40, height)};
    run(2);
    check(dark() && std::all_of(ram + 0x20'0000, ram + 0x20'0004, [](std::uint8_t byte) { return byte == 0; }),
          "couvercle fermé : le crayon est ignoré");
    const auto closed = serialize();
    press_lid_button();
    check(last_message == "Couvercle ouvert" && !dark() && bottom_value(1) == 0x3 && bottom_value(3) == 31U * 16U &&
              bottom_value(2) == 41U * 16U,
          "L2 de nouveau : couvercle ouvert, message, les écrans et le crayon posé");
    pointer = {};
    check(retro_unserialize(closed.data(), closed.size()), "état pris couvercle fermé : relu");
    run(1);
    check(dark(), "état relu : le couvercle est fermé comme dans l'état");
    press_lid_button();
    check(!dark() && bottom_value(1) == 0x7, "L2 : ouvert, crayon levé");
    press_lid_button();
    check(dark(), "L2 : fermé");
    retro_reset();
    run(2);
    check(!dark(), "redémarrage : la console neuve a le couvercle ouvert");
    retro_unload_game();

    auto sleeping = test_rom(arm9_program, sleeping_arm7_program);
    check(load(sleeping), "jeu qui dort chargé");
    run(1);
    audio_frames = 0;
    audio_sum = 0;
    run(1);
    check(dark() && audio_frames == 547 && audio_sum == 0, "jeu en veille, couvercle ouvert : écrans noirs, une image de silence");
    press_lid_button();
    check(dark(), "couvercle fermé : toujours en veille");
    press_lid_button();
    check(!dark() && bottom_value(0) == 0x3ff, "couvercle rouvert : IRQ 22, le jeu se réveille");
    retro_unload_game();
}

// Codes Action Replay DS du menu : appliqués à chaque image, gardés après un
// redémarrage ; un code refusé le dit à l'écran et laisse sa place vide.
void cheats_test() {
    auto rom = test_rom();
    check(load(rom), "jeu des codes chargé");
    auto* ram = static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        std::memcpy(&value, ram + at, sizeof value);
        return value;
    };
    retro_cheat_set(0, true, "02300000 12345678+12300004 0000ABCD");
    run(1);
    check(word(0x30'0000) == 0x1234'5678U && word(0x30'0004) == 0xabcdU, "code appliqué à l'image");
    std::fill_n(ram + 0x30'0000, 8, std::uint8_t{0});
    run(1);
    check(word(0x30'0000) == 0x1234'5678U, "et à chaque image");
    std::fill_n(ram + 0x30'0000, 8, std::uint8_t{0});
    retro_reset();
    run(1);
    check(word(0x30'0000) == 0x1234'5678U, "redémarrage : le code reste");

    last_message.clear();
    retro_cheat_set(1, true, "C4000000 00000000");
    check(last_message.rfind("RavenNDS : code de triche 2 refusé (", 0) == 0, "code refusé : message à l'écran");
    last_message.clear();
    retro_cheat_set(max_cheats, true, "02300000 00000001");
    check(!last_message.empty(), "trop de codes : message à l'écran");

    retro_cheat_set(0, false, "02300000 12345678");
    retro_cheat_set(2, true, "02300008 00000009");
    std::fill_n(ram + 0x30'0000, 12, std::uint8_t{0});
    run(1);
    check(word(0x30'0000) == 0 && word(0x30'0008) == 9, "code désactivé ; le suivant s'applique");
    retro_cheat_reset();
    std::fill_n(ram + 0x30'0000, 12, std::uint8_t{0});
    run(1);
    check(word(0x30'0008) == 0, "codes retirés");
    retro_unload_game();
    retro_cheat_set(0, true, "02300000 00000001");
    retro_cheat_reset();
}

} // namespace

int main() {
    try {
        retro_set_environment(environment);
        retro_set_video_refresh(video);
        retro_set_audio_sample_batch(audio);
        retro_set_input_poll(input_poll);
        retro_set_input_state(input_state);
        retro_init();
        metadata_test();
        refused_rom_test();
        auto rom = test_rom();
        const auto file = load_with_save(rom);
        const auto described = [](unsigned device, unsigned id) {
            return std::any_of(descriptors.begin(), descriptors.end(),
                               [&](const retro_input_descriptor& d) { return d.device == device && d.id == id; });
        };
        check(descriptors.size() == 16 && described(RETRO_DEVICE_JOYPAD, RETRO_DEVICE_ID_JOYPAD_X) &&
                  described(RETRO_DEVICE_JOYPAD, RETRO_DEVICE_ID_JOYPAD_Y) &&
                  described(RETRO_DEVICE_JOYPAD, RETRO_DEVICE_ID_JOYPAD_L2) &&
                  described(RETRO_DEVICE_POINTER, RETRO_DEVICE_ID_POINTER_PRESSED),
              "douze boutons, le couvercle et le pointeur décrits");
        video_and_audio_test();
        save_test(file);
        buttons_test();
        touch_test();
        layout_test();
        state_test();
        render_thread_test();
        reset_test();
        state_before_detection_test(rom);
        provisional_flash_test();
        language_test();
        achievements_test();
        lid_test();
        cheats_test();
        retro_deinit();
    } catch (const std::exception& error) {
        std::cerr << "RavenNDS : " << error.what() << '\n';
        return 1;
    }
    std::cout << "RavenNDS Libretro smoke test passed\n";
    return 0;
}
