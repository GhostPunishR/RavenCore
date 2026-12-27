#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Un lot de points d'une même primitive, qui avancent ensemble d'étape en
// étape : profondeur, textures, combineur, mélangeur, écriture. Chaque
// grandeur a son tableau, pour que chaque étape soit une boucle courte que le
// compilateur sait traiter par blocs. Une primitive ne passe jamais deux fois
// au même point : l'ordre à l'intérieur d'un lot ne compte pas.
namespace ravenemu::n64 {

inline constexpr std::size_t batch_capacity = 64;

template <class Value>
using Lane = std::array<Value, batch_capacity>;

// Une couleur, un tableau par composante, dans l'ordre rouge, vert, bleu,
// alpha. Le combineur compte sur neuf bits signés.
using ColorLanes = std::array<Lane<std::int16_t>, 4>;

struct alignas(64) FragmentBatch {
    std::size_t count = 0;

    // Où : numéro du point dans l'image, et colonne et ligne pour la trame.
    Lane<std::uint32_t> pixel;
    Lane<std::uint8_t> dither_cell; // (y & 3) * 4 + (x & 3)
    // Couverture : zéro à huit huitièmes, et si le coin haut gauche en est.
    Lane<std::uint8_t> coverage;
    Lane<std::uint8_t> corner_covered;
    Lane<std::uint32_t> noise; // si le combineur ou le mélangeur s'en sert

    // Interpolés en s15.16, puis réduits.
    Lane<std::int32_t> s, t, w;
    Lane<std::int32_t> depth; // 15.3 une fois borné
    ColorLanes shade;

    // Ce que la mémoire contenait, et ce que la profondeur en a conclu.
    Lane<std::uint8_t> memory_coverage; // zéro à sept
    Lane<std::uint8_t> farther;         // peut être derrière ce qui est déjà là

    ColorLanes texel0, texel1;
    ColorLanes next_texel0; // celui du point de droite
    Lane<std::int16_t> level_fraction;
    ColorLanes combined;

    // Ne garde que les `kept_count` points dont `kept` donne le rang, en ordre
    // croissant. Ce que les étapes suivantes calculent n'est pas déplacé.
    void keep(const Lane<std::uint8_t>& kept, std::size_t kept_count) noexcept {
        const auto pack = [&](auto& lane) {
            for (std::size_t i = 0; i < kept_count; ++i) lane[i] = lane[kept[i]];
        };
        pack(pixel);
        pack(dither_cell);
        pack(coverage);
        pack(corner_covered);
        pack(s);
        pack(t);
        pack(w);
        pack(depth);
        for (auto& channel : shade) pack(channel);
        pack(memory_coverage);
        pack(farther);
        count = kept_count;
    }
};

} // namespace ravenemu::n64
