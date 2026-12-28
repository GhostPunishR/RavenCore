#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// Le petit programme 3DS des essais de Raven3DS, écrit pour eux, et son fichier .3dsx.
// - Il lit la région et la langue de la console, prépare sa sauvegarde au premier
//   lancement, et ajoute 1 au compte qu'elle garde.
// - Il montre 0x123456 en bas à gauche de l'écran du haut, puis recopie sans fin,
//   en bas à gauche de l'écran du bas, un point pour chacun : le compte, la langue et
//   la région, les boutons, le stick (x, y), le stylet (x, y, posé).
// - Select et Start ensemble lui font commettre une faute ; L et R le terminent.
namespace ravenemu::n3ds::testing {

// Assemblé par arm-none-eabi-as, la source en commentaire.
inline constexpr std::array test_program{
    0xe24dd040U,  // sub sp, sp, #64
    0xee1d4f70U,  // mrc p15, 0, r4, c13, c0, 3
    0xe2844080U,  // add r4, r4, #0x80          ; tampon des messages
    0xe1a0000dU,  // mov r0, sp
    0xe28f1f9dU,  // adr r1, srv
    0xef00002dU,  // svc 0x2d                   ; ConnectToPort
    0xe1a05001U,  // mov r5, r1
    0xe28f0e27U,  // adr r0, cfg
    0xe3a01005U,  // mov r1, #5
    0xeb000082U,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xe3a00802U,  // ldr r0, =0x00020000        ; SecureInfoGetRegion
    0xe5840000U,  // str r0, [r4]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe594b008U,  // ldr r11, [r4, #8]          ; région
    0xe28f0e27U,  // adr r0, get_language
    0xe3a01005U,  // mov r1, #5
    0xeb000073U,  // bl fill
    0xe584d010U,  // str sp, [r4, #16]          ; réponse sur la pile
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe5dd0000U,  // ldrb r0, [sp]
    0xe18bb400U,  // orr r11, r11, r0, lsl #8   ; langue
    0xe28f0f8dU,  // adr r0, fs
    0xe3a01007U,  // mov r1, #7
    0xeb000071U,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xeb00007aU,  // bl open_save
    0xe3500000U,  // cmp r0, #0
    0x0a000005U,  // beq 1f
    0xe28f0e26U,  // adr r0, format             ; sauvegarde neuve
    0xe3a0100cU,  // mov r1, #12
    0xeb000064U,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xeb000072U,  // bl open_save
    0xe5949008U,  // ldr r9, [r4, #8]           ; archive
    0xe594a00cU,  // ldr r10, [r4, #12]
    0xe28f0e27U,  // adr r0, open_file
    0xe3a0100aU,  // mov r1, #10
    0xeb00005cU,  // bl fill
    0xe5849008U,  // str r9, [r4, #8]
    0xe584a00cU,  // str r10, [r4, #12]
    0xe28f0f7fU,  // adr r0, path
    0xe5840024U,  // str r0, [r4, #36]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe594600cU,  // ldr r6, [r4, #12]          ; fichier
    0xe3a07000U,  // mov r7, #0
    0xe58d7000U,  // str r7, [sp]
    0xe28f0f9aU,  // adr r0, read
    0xe3a01006U,  // mov r1, #6
    0xeb000050U,  // bl fill
    0xe584d014U,  // str sp, [r4, #20]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe59d7000U,  // ldr r7, [sp]
    0xe2877001U,  // add r7, r7, #1             ; une partie de plus
    0xe58d7000U,  // str r7, [sp]
    0xe28f0f97U,  // adr r0, write
    0xe3a01007U,  // mov r1, #7
    0xeb000047U,  // bl fill
    0xe584d018U,  // str sp, [r4, #24]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe28f0f65U,  // adr r0, gsp
    0xe3a01008U,  // mov r1, #8
    0xeb000047U,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xe28f0e25U,  // adr r0, top
    0xe3a01008U,  // mov r1, #8
    0xeb00003dU,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe28f0f97U,  // adr r0, bottom
    0xe3a01008U,  // mov r1, #8
    0xeb000038U,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe28f0f59U,  // adr r0, hid
    0xe3a01008U,  // mov r1, #8
    0xeb000039U,  // bl open
    0xe3a0180aU,  // mov r1, #0x000a0000        ; GetIPCHandles
    0xe5841000U,  // str r1, [r4]
    0xef000032U,  // svc 0x32
    0xe594000cU,  // ldr r0, [r4, #12]
    0xe3a01201U,  // mov r1, #0x10000000
    0xe3a02001U,  // mov r2, #1
    0xe3a03201U,  // mov r3, #0x10000000
    0xef00001fU,  // svc 0x1f                   ; MapMemoryBlock
    0xe3a08201U,  // mov r8, #0x10000000
    0xe3a0941fU,  // mov r9, #0x1f000000        ; mémoire vidéo
    0xe289a806U,  // add r10, r9, #0x60000
    0xe59f0100U,  // ldr r0, =0x12345600
    0xe5890000U,  // str r0, [r9]
    // loop:
    0xe1a0200aU,  // mov r2, r10
    0xe1a00007U,  // mov r0, r7
    0xeb000020U,  // bl show                    ; parties
    0xe1a0000bU,  // mov r0, r11
    0xeb00001eU,  // bl show                    ; région et langue
    0xe5980010U,  // ldr r0, [r8, #0x10]
    0xe0881200U,  // add r1, r8, r0, lsl #4
    0xe5915028U,  // ldr r5, [r1, #0x28]        ; boutons
    0xe5916034U,  // ldr r6, [r1, #0x34]        ; stick
    0xe1a00005U,  // mov r0, r5
    0xeb000018U,  // bl show
    0xe6ff0076U,  // uxth r0, r6
    0xeb000016U,  // bl show
    0xe1a00826U,  // lsr r0, r6, #16
    0xeb000014U,  // bl show
    0xe59800b8U,  // ldr r0, [r8, #0xb8]
    0xe0881180U,  // add r1, r8, r0, lsl #3
    0xe59150c8U,  // ldr r5, [r1, #0xc8]        ; stylet
    0xe59160ccU,  // ldr r6, [r1, #0xcc]
    0xe6ff0075U,  // uxth r0, r5
    0xeb00000eU,  // bl show
    0xe1a00825U,  // lsr r0, r5, #16
    0xeb00000cU,  // bl show
    0xe1a00006U,  // mov r0, r6
    0xeb00000aU,  // bl show
    0xe59a0780U,  // ldr r0, [r10, #0x780]      ; boutons montrés
    0xe1a00600U,  // lsl r0, r0, #12
    0xe1a00a20U,  // lsr r0, r0, #20
    0xe350000cU,  // cmp r0, #0xc               ; Select et Start : faute
    0x0f00003cU,  // svceq 0x3c
    0xe3500c03U,  // cmp r0, #0x300             ; L et R : fin
    0x0f000003U,  // svceq 0x03
    0xe59f007cU,  // ldr r0, =1000000
    0xe3a01000U,  // mov r1, #0
    0xef00000aU,  // svc 0x0a                   ; une milliseconde
    0xeaffffdbU,  // b loop
    // show:                                       r0 dans le point suivant de la dernière ligne
    0xe1a00400U,  // lsl r0, r0, #8
    0xe48203c0U,  // str r0, [r2], #960
    0xe12fff1eU,  // bx lr
    // fill:                                       r1 mots de r0 vers le message
    0xe1a0c004U,  // mov r12, r4
    0xe4903004U,  // ldr r3, [r0], #4
    0xe48c3004U,  // str r3, [r12], #4
    0xe2511001U,  // subs r1, r1, #1
    0x1afffffbU,  // bne 2b
    0xe12fff1eU,  // bx lr
    // open:                                       GetServiceHandle(nom, longueur)
    0xe5902000U,  // ldr r2, [r0]
    0xe5903004U,  // ldr r3, [r0, #4]
    0xe59f0044U,  // ldr r0, =0x00050100
    0xe884000dU,  // stm r4, {r0, r2, r3}
    0xe584100cU,  // str r1, [r4, #12]
    0xe3a01000U,  // mov r1, #0
    0xe5841010U,  // str r1, [r4, #16]
    0xe1a00005U,  // mov r0, r5
    0xef000032U,  // svc 0x32
    0xe594000cU,  // ldr r0, [r4, #12]
    0xe12fff1eU,  // bx lr
    // open_save:
    0xe52de004U,  // push {lr}
    0xe28f0060U,  // adr r0, archive
    0xe3a01006U,  // mov r1, #6
    0xebffffeaU,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe5940004U,  // ldr r0, [r4, #4]
    0xe49df004U,  // pop {pc}
    0x12345600U, 0x000f4240U, 0x00050100U,
    // srv:
    0x3a767273U, 0x00000000U,
    // cfg:
    0x3a676663U, 0x00000075U,
    // fs:
    0x553a7366U, 0x00524553U,
    // gsp:
    0x3a707367U, 0x7570473aU,
    // hid:
    0x3a646968U, 0x52455355U,
    // path:
    0x0000702fU,
    // get_language:
    0x00010082U, 0x00000001U, 0x000a0002U, 0x0000001cU, 0x00000000U,
    // archive:
    0x080c00c2U, 0x00000004U, 0x00000001U, 0x00000001U, 0x00004002U, 0x00000000U,
    // format:
    0x084c0242U, 0x00000004U, 0x00000001U, 0x00000001U, 0x00000020U, 0x00000002U,
    0x00000002U, 0x00000003U, 0x00000003U, 0x00000000U, 0x00004002U, 0x00000000U,
    // open_file:
    0x080201c2U, 0x00000000U, 0x00000000U, 0x00000000U, 0x00000003U, 0x00000003U,
    0x00000007U, 0x00000000U, 0x0000c002U, 0x00000000U,
    // read:
    0x080200c2U, 0x00000000U, 0x00000000U, 0x00000004U, 0x0000004cU, 0x00000000U,
    // write:
    0x08030102U, 0x00000000U, 0x00000000U, 0x00000004U, 0x00000001U, 0x0000004aU,
    0x00000000U,
    // top:
    0x00050200U, 0x00000000U, 0x00000000U, 0x1f000000U, 0x1f000000U, 0x000003c0U,
    0x00000020U, 0x00000000U,
    // bottom:
    0x00050200U, 0x00000001U, 0x00000000U, 0x1f060000U, 0x1f060000U, 0x000003c0U,
    0x00000000U, 0x00000000U,
};

inline void put32(std::vector<std::uint8_t>& file, std::size_t offset, std::size_t value) {
    for (unsigned byte = 0; byte < 4; ++byte) file.at(offset + byte) = static_cast<std::uint8_t>(value >> (8U * byte));
}

// `regions` : celles où le programme dit se vendre, un bit par région ; 0 : il n'a pas d'icône.
inline std::vector<std::uint8_t> test_file(std::uint32_t regions = 0) {
    constexpr std::size_t header = 0x2c, tables = 24, icon_size = 0x36c0, icon_regions = 0x2018;
    constexpr std::size_t icon = header + tables + test_program.size() * 4;
    std::vector<std::uint8_t> file(icon + (regions != 0 ? icon_size : 0));
    const auto text = [&](std::size_t offset, std::string_view value) {
        for (std::size_t index = 0; index < value.size(); ++index) file.at(offset + index) = static_cast<std::uint8_t>(value[index]);
    };
    text(0, "3DSX");
    put32(file, 4, 8U << 16U | header);
    put32(file, 16, test_program.size() * 4);
    for (std::size_t index = 0; index < test_program.size(); ++index) put32(file, header + tables + index * 4, test_program[index]);
    if (regions != 0) {
        put32(file, 0x20, icon);
        put32(file, 0x24, icon_size);
        text(icon, "SMDH");
        put32(file, icon + icon_regions, regions);
    }
    return file;
}

} // namespace ravenemu::n3ds::testing
