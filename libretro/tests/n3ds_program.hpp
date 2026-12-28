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
//   la région, les boutons, le stick (x, y), le stylet (x, y, posé), le stick (x et y,
//   douze bits chacun) et les boutons du Circle Pad Pro, zéro s'il est absent.
// - Il joue sans fin un son constant : 0x1000 à gauche, 0x800 à droite.
// - Select et Start ensemble lui font commettre une faute ; L et R le terminent ; X et Y
//   le font se relancer lui-même.
namespace ravenemu::n3ds::testing {

// Assemblé par arm-none-eabi-as, la source en commentaire.
// `to_array` : au-delà de 256 mots, Clang ne déduit plus la taille d'un std::array.
inline constexpr auto test_program = std::to_array<std::uint32_t>({
    0xe24dd040U,  // sub sp, sp, #64
    0xee1d4f70U,  // mrc p15, 0, r4, c13, c0, 3
    0xe2844080U,  // add r4, r4, #0x80          ; tampon des messages
    0xe1a0000dU,  // mov r0, sp
    0xe28f1e4dU,  // adrl r1, srv
    0xe1a00000U,
    0xef00002dU,  // svc 0x2d                   ; ConnectToPort
    0xe1a05001U,  // mov r5, r1
    0xe28f00c8U,  // adrl r0, cfg
    0xe2800c04U,
    0xe3a01005U,  // mov r1, #5
    0xeb0000fdU,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xe3a00802U,  // ldr r0, =0x00020000        ; SecureInfoGetRegion
    0xe5840000U,  // str r0, [r4]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe594b008U,  // ldr r11, [r4, #8]          ; région
    0xe28f0c05U,  // adrl r0, get_language
    0xe1a00000U,
    0xe3a01005U,  // mov r1, #5
    0xeb0000edU,  // bl fill
    0xe584d010U,  // str sp, [r4, #16]          ; réponse sur la pile
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe5dd0000U,  // ldrb r0, [sp]
    0xe18bb400U,  // orr r11, r11, r0, lsl #8   ; langue
    0xe28f0084U,  // adrl r0, fs
    0xe2800c04U,
    0xe3a01007U,  // mov r1, #7
    0xeb0000eaU,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xeb0000f3U,  // bl open_save
    0xe3500000U,  // cmp r0, #0
    0x0a000006U,  // beq 1f
    0xe28f00e8U,  // adrl r0, format            ; sauvegarde neuve
    0xe2800c04U,
    0xe3a0100cU,  // mov r1, #12
    0xeb0000dcU,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xeb0000eaU,  // bl open_save
    // 1:
    0xe5949008U,  // ldr r9, [r4, #8]           ; archive
    0xe594a00cU,  // ldr r10, [r4, #12]
    0xe28f00f4U,  // adrl r0, open_file
    0xe2800c04U,
    0xe3a0100aU,  // mov r1, #10
    0xeb0000d3U,  // bl fill
    0xe5849008U,  // str r9, [r4, #8]
    0xe584a00cU,  // str r10, [r4, #12]
    0xe28f0058U,  // adrl r0, path
    0xe2800c04U,
    0xe5840024U,  // str r0, [r4, #36]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe594600cU,  // ldr r6, [r4, #12]          ; fichier
    0xe3a07000U,  // mov r7, #0
    0xe58d7000U,  // str r7, [sp]
    0xe28f00e4U,  // adrl r0, read
    0xe2800c04U,
    0xe3a01006U,  // mov r1, #6
    0xeb0000c5U,  // bl fill
    0xe584d014U,  // str sp, [r4, #20]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe59d7000U,  // ldr r7, [sp]
    0xe2877001U,  // add r7, r7, #1             ; une partie de plus
    0xe58d7000U,  // str r7, [sp]
    0xe28f00d4U,  // adrl r0, write
    0xe2800c04U,
    0xe3a01007U,  // mov r1, #7
    0xeb0000bbU,  // bl fill
    0xe584d018U,  // str sp, [r4, #24]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe28f0ff3U,  // adr r0, gsp
    0xe3a01008U,  // mov r1, #8
    0xeb0000bbU,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xe28f00c4U,  // adrl r0, top
    0xe2800c04U,
    0xe3a01008U,  // mov r1, #8
    0xeb0000b0U,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe28f00ccU,  // adrl r0, bottom
    0xe2800c04U,
    0xe3a01008U,  // mov r1, #8
    0xeb0000aaU,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe28f0fe7U,  // adr r0, dsp
    0xe3a01008U,  // mov r1, #8
    0xeb0000abU,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xe28f0feaU,  // adr r0, start_sound
    0xe3a01004U,  // mov r1, #4
    0xeb0000a1U,  // bl fill
    0xe28f0fefU,  // adr r0, zero
    0xe5840010U,  // str r0, [r4, #16]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32                   ; WriteProcessPipe
    0xe59f031cU,  // ldr r0, =0x00018002        ; six octets, sur la pile
    0xe5840100U,  // str r0, [r4, #0x100]
    0xe584d104U,  // str sp, [r4, #0x104]
    0xe28f0e39U,  // adr r0, read_zones
    0xe3a01004U,  // mov r1, #4
    0xeb000097U,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32                   ; ReadPipeIfPossible
    0xe1dd10b2U,  // ldrh r1, [sp, #2]          ; zone du compteur
    0xe1dd20b4U,  // ldrh r2, [sp, #4]          ; zone des voix
    0xe59f32f8U,  // ldr r3, =0x1ff40000        ; mémoire du processeur sonore
    0xe0831081U,  // add r1, r3, r1, lsl #1
    0xe0832082U,  // add r2, r3, r2, lsl #1
    0xe59f32f0U,  // ldr r3, =0x1f100000        ; seize échantillons de même valeur
    0xe59f02f0U,  // ldr r0, =0x10001000
    0xe3a0c008U,  // mov r12, #8
    // 3:
    0xe4830004U,  // str r0, [r3], #4
    0xe25cc001U,  // subs r12, r12, #1
    0x1afffffcU,  // bne 3b
    0xe3a005feU,  // mov r0, #0x3f800000        ; 1,0 à gauche
    0xe5820004U,  // str r0, [r2, #0x04]
    0xe5820034U,  // str r0, [r2, #0x34]        ; vitesse
    0xe3a0043fU,  // mov r0, #0x3f000000        ; 0,5 à droite
    0xe5820008U,  // str r0, [r2, #0x08]
    0xe59f02ccU,  // ldr r0, =0x00001810        ; adresse physique, moitiés échangées
    0xe58200acU,  // str r0, [r2, #0xac]
    0xe3a00601U,  // mov r0, #0x00100000
    0xe58200b0U,  // str r0, [r2, #0xb0]
    0xe3a00005U,  // mov r0, #5                 ; un canal, 16 bits
    0xe1c20bb4U,  // strh r0, [r2, #0xb4]
    0xe3a00002U,  // mov r0, #2                 ; en boucle
    0xe1c20bbcU,  // strh r0, [r2, #0xbc]
    0xe3a00001U,  // mov r0, #1
    0xe1c20bbeU,  // strh r0, [r2, #0xbe]
    0xe1c20ab0U,  // strh r0, [r2, #0xa0]
    0xe59f02a4U,  // ldr r0, =0x42270000
    0xe5820000U,  // str r0, [r2]
    0xe3a00004U,  // mov r0, #4                 ; première trame
    0xe1c100b0U,  // strh r0, [r1]
    0xe28f0fb3U,  // adr r0, hid
    0xe3a01008U,  // mov r1, #8
    0xeb000079U,  // bl open
    0xe3a0180aU,  // mov r1, #0x000a0000        ; GetIPCHandles
    0xe5841000U,  // str r1, [r4]
    0xef000032U,  // svc 0x32
    0xe594000cU,  // ldr r0, [r4, #12]
    0xe3a01201U,  // mov r1, #0x10000000
    0xe3a02001U,  // mov r2, #1
    0xe3a03201U,  // mov r3, #0x10000000
    0xef00001fU,  // svc 0x1f                   ; MapMemoryBlock
    0xe28f0faeU,  // adr r0, ir
    0xe3a01007U,  // mov r1, #7
    0xeb00006eU,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xe58d6010U,  // str r6, [sp, #16]
    0xe3a00000U,  // mov r0, #0
    0xe58d0014U,  // str r0, [sp, #20]          ; second stick
    0xe58d0018U,  // str r0, [sp, #24]          ; boutons de l'accessoire
    0xe58d701cU,  // str r7, [sp, #28]          ; le compte
    0xe1a07004U,  // mov r7, r4
    0xe3a00003U,  // mov r0, #3
    0xe3a01302U,  // mov r1, #0x08000000
    0xe3a02000U,  // mov r2, #0
    0xe3a03a01U,  // mov r3, #0x1000
    0xe3a04003U,  // mov r4, #3
    0xef000001U,  // svc 0x01                   ; ControlMemory : une page neuve
    0xe1a04007U,  // mov r4, r7
    0xe3a00003U,  // mov r0, #3
    0xe3a01302U,  // mov r1, #0x08000000
    0xe3a02a01U,  // mov r2, #0x1000
    0xe3a03001U,  // mov r3, #1
    0xef00001eU,  // svc 0x1e                   ; CreateMemoryBlock
    0xe1a07001U,  // mov r7, r1
    0xe28f0fe1U,  // adr r0, start_ir
    0xe3a01008U,  // mov r1, #8
    0xeb000051U,  // bl fill
    0xe5847020U,  // str r7, [r4, #32]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32                   ; InitializeIrnopShared, un seul message en attente
    0xe59f01f8U,  // ldr r0, =0x00060040
    0xe3a01001U,  // mov r1, #1
    0xe8840003U,  // stm r4, {r0, r1}
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32                   ; RequireConnection : le Circle Pad Pro
    0xe28f0fdeU,  // adr r0, send_ir
    0xe3a01003U,  // mov r1, #3
    0xeb000046U,  // bl fill
    0xe28f0fdeU,  // adr r0, ask_pad
    0xe584000cU,  // str r0, [r4, #12]
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32                   ; SendIrnop
    0xe59d701cU,  // ldr r7, [sp, #28]
    0xe3a08201U,  // mov r8, #0x10000000
    0xe3a0941fU,  // mov r9, #0x1f000000        ; mémoire vidéo
    0xe289a806U,  // add r10, r9, #0x60000
    0xe59f01bcU,  // ldr r0, =0x12345600
    0xe5890000U,  // str r0, [r9]
    // loop:
    0xe1a0200aU,  // mov r2, r10
    0xe1a00007U,  // mov r0, r7
    0xeb000036U,  // bl show                    ; parties
    0xe1a0000bU,  // mov r0, r11
    0xeb000034U,  // bl show                    ; région et langue
    0xe5980010U,  // ldr r0, [r8, #0x10]
    0xe0881200U,  // add r1, r8, r0, lsl #4
    0xe5915028U,  // ldr r5, [r1, #0x28]        ; boutons
    0xe5916034U,  // ldr r6, [r1, #0x34]        ; stick
    0xe1a00005U,  // mov r0, r5
    0xeb00002eU,  // bl show
    0xe6ff0076U,  // uxth r0, r6
    0xeb00002cU,  // bl show
    0xe1a00826U,  // lsr r0, r6, #16
    0xeb00002aU,  // bl show
    0xe59800b8U,  // ldr r0, [r8, #0xb8]
    0xe0881180U,  // add r1, r8, r0, lsl #3
    0xe59150c8U,  // ldr r5, [r1, #0xc8]        ; stylet
    0xe59160ccU,  // ldr r6, [r1, #0xcc]
    0xe6ff0075U,  // uxth r0, r5
    0xeb000024U,  // bl show
    0xe1a00825U,  // lsr r0, r5, #16
    0xeb000022U,  // bl show
    0xe1a00006U,  // mov r0, r6
    0xeb000020U,  // bl show
    0xe3a06302U,  // mov r6, #0x08000000
    0xe5960018U,  // ldr r0, [r6, #0x18]        ; messages reçus
    0xe3500000U,  // cmp r0, #0
    0x0a00000bU,  // beq 4f
    0xe5960020U,  // ldr r0, [r6, #0x20]
    0xe0866000U,  // add r6, r6, r0
    0xe5b60028U,  // ldr r0, [r6, #0x28]!       ; marque, réseau, taille, sorte
    0xe5b60004U,  // ldr r0, [r6, #4]!
    0xe58d0014U,  // str r0, [sp, #20]
    0xe1a00c20U,  // lsr r0, r0, #24
    0xe58d0018U,  // str r0, [sp, #24]
    0xe59f0128U,  // ldr r0, =0x00190040
    0xe3a01001U,  // mov r1, #1
    0xe8840003U,  // stm r4, {r0, r1}
    0xe59d0010U,  // ldr r0, [sp, #16]
    0xef000032U,  // svc 0x32                   ; ReleaseReceivedData
    // 4:
    0xe59d0014U,  // ldr r0, [sp, #20]
    0xeb00000eU,  // bl show
    0xe59d0018U,  // ldr r0, [sp, #24]
    0xeb00000cU,  // bl show
    0xe59a0780U,  // ldr r0, [r10, #0x780]      ; boutons montrés
    0xe1a00600U,  // lsl r0, r0, #12
    0xe1a00a20U,  // lsr r0, r0, #20
    0xe350000cU,  // cmp r0, #0xc               ; Select et Start : faute
    0x0f00003cU,  // svceq 0x3c
    0xe3500c03U,  // cmp r0, #0x300             ; L et R : fin
    0x0f000003U,  // svceq 0x03
    0xe3500b03U,  // cmp r0, #0xc00             ; X et Y : le programme se relance
    0x0a00001fU,  // beq relaunch
    0xe59f00e4U,  // ldr r0, =1000000
    0xe3a01000U,  // mov r1, #0
    0xef00000aU,  // svc 0x0a                   ; une milliseconde
    0xeaffffc5U,  // b loop
    // show:
    0xe1a00400U,  // lsl r0, r0, #8
    0xe48203c0U,  // str r0, [r2], #960
    0xe12fff1eU,  // bx lr
    // fill:
    0xe1a0c004U,  // mov r12, r4
    // 2:
    0xe4903004U,  // ldr r3, [r0], #4
    0xe48c3004U,  // str r3, [r12], #4
    0xe2511001U,  // subs r1, r1, #1
    0x1afffffbU,  // bne 2b
    0xe12fff1eU,  // bx lr
    // open:
    0xe5902000U,  // ldr r2, [r0]
    0xe5903004U,  // ldr r3, [r0, #4]
    0xe59f00acU,  // ldr r0, =0x00050100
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
    0xe28f0f41U,  // adr r0, archive
    0xe3a01006U,  // mov r1, #6
    0xebffffeaU,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe5940004U,  // ldr r0, [r4, #4]
    0xe49df004U,  // pop {pc}
    // relaunch:
    0xe1a0000dU,  // mov r0, sp
    0xe28f1068U,  // adr r1, srv
    0xef00002dU,  // svc 0x2d
    0xe1a05001U,  // mov r5, r1
    0xe28f008cU,  // adr r0, apt
    0xe3a01005U,  // mov r1, #5
    0xebffffe5U,  // bl open
    0xe1a06000U,  // mov r6, r0
    0xe28f0f77U,  // adr r0, prepare_jump
    0xe3a01005U,  // mov r1, #5
    0xebffffdbU,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32
    0xe28f0f77U,  // adr r0, jump
    0xe3a01007U,  // mov r1, #7
    0xebffffd6U,  // bl fill
    0xe1a00006U,  // mov r0, r6
    0xef000032U,  // svc 0x32                   ; ne revient pas
    0x00018002U,
    0x1ff40000U,
    0x1f100000U,
    0x10001000U,
    0x00001810U,
    0x42270000U,
    0x00060040U,
    0x12345600U,
    0x00190040U,
    0x000f4240U,
    0x00050100U,
    // srv:
    0x3a767273U,
    0x00000000U,
    // cfg:
    0x3a676663U,
    0x00000075U,
    // fs:
    0x553a7366U,
    0x00524553U,
    // gsp:
    0x3a707367U,
    0x7570473aU,
    // hid:
    0x3a646968U,
    0x52455355U,
    // dsp:
    0x3a707364U,
    0x5053443aU,
    // apt:
    0x3a545041U,
    0x00000055U,
    // ir:
    0x553a7269U,
    0x00524553U,
    // path:
    0x0000702fU,
    // start_sound:
    0x000d0082U,
    0x00000002U,
    0x00000004U,
    0x00010402U,
    // read_zones:
    0x001000c0U,
    0x00000002U,
    0x00000000U,
    0x00000006U,
    // zero:
    0x00000000U,
    // get_language:
    0x00010082U,
    0x00000001U,
    0x000a0002U,
    0x0000001cU,
    0x00000000U,
    // archive:
    0x080c00c2U,
    0x00000004U,
    0x00000001U,
    0x00000001U,
    0x00004002U,
    0x00000000U,
    // format:
    0x084c0242U,
    0x00000004U,
    0x00000001U,
    0x00000001U,
    0x00000020U,
    0x00000002U,
    0x00000002U,
    0x00000003U,
    0x00000003U,
    0x00000000U,
    0x00004002U,
    0x00000000U,
    // open_file:
    0x080201c2U,
    0x00000000U,
    0x00000000U,
    0x00000000U,
    0x00000003U,
    0x00000003U,
    0x00000007U,
    0x00000000U,
    0x0000c002U,
    0x00000000U,
    // read:
    0x080200c2U,
    0x00000000U,
    0x00000000U,
    0x00000004U,
    0x0000004cU,
    0x00000000U,
    // write:
    0x08030102U,
    0x00000000U,
    0x00000000U,
    0x00000004U,
    0x00000001U,
    0x0000004aU,
    0x00000000U,
    // top:
    0x00050200U,
    0x00000000U,
    0x00000000U,
    0x1f000000U,
    0x1f000000U,
    0x000003c0U,
    0x00000020U,
    0x00000000U,
    // bottom:
    0x00050200U,
    0x00000001U,
    0x00000000U,
    0x1f060000U,
    0x1f060000U,
    0x000003c0U,
    0x00000000U,
    0x00000000U,
    // start_ir:
    0x00180182U,
    0x00001000U,
    0x00000020U,
    0x00000001U,
    0x00000100U,
    0x00000008U,
    0x00000004U,
    0x00000000U,
    // send_ir:
    0x000d0042U,
    0x00000003U,
    0x0000c002U,
    // ask_pad:
    0x00300a01U,
    // prepare_jump:
    0x00310100U,
    0x00000002U,
    0x00000000U,
    0x00000000U,
    0x00000000U,
    // jump:
    0x00320084U,
    0x00000000U,
    0x00000000U,
    0x00000002U,
    0x00000000U,
    0x00000802U,
    0x00000000U,
});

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
