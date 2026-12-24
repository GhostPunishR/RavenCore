#include "ppu/geometry/geometry_engine.hpp"
#include "ppu/geometry/matrix.hpp"

#include "check.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <initializer_list>
#include <random>
#include <vector>

// Moteur de géométrie de l'ARM9, d'après GBATEK (« DS 3D Geometry
// Commands », « DS 3D Matrix Load/Multiply », « DS 3D Matrix Stack », « DS
// 3D Status », « DS 3D Tests »), piloté par ses registres comme le ferait le
// CPU. Nombres en virgule fixe : 1,0 = 1000h.
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::geometry;
using ravenemu::testing::check;

constexpr std::uint32_t all = 0xffff'ffffU;
constexpr std::int32_t fixed(double value) { return static_cast<std::int32_t>(value * 4096); }
constexpr std::uint32_t fx(double value) { return static_cast<std::uint32_t>(fixed(value)); }  // paramètre envoyé

// Ports des commandes : (commande × 4) + 400h, depuis 0x04000400.
constexpr std::uint32_t port(unsigned command) { return command * 4U; }
constexpr unsigned mtx_mode = 0x10, mtx_push = 0x11, mtx_pop = 0x12, mtx_store = 0x13, mtx_restore = 0x14,
                   mtx_identity = 0x15, mtx_load_4x4 = 0x16, mtx_load_4x3 = 0x17, mtx_mult_3x3 = 0x1a, mtx_scale = 0x1b,
                   mtx_trans = 0x1c,
                   polygon_attr = 0x29, begin_vtxs = 0x40, end_vtxs = 0x41, swap_buffers = 0x50, box_test = 0x70, pos_test = 0x71, vec_test = 0x72;
constexpr std::uint32_t gxstat = 0x200;
constexpr Cycles later = 10'000;  // assez pour finir les commandes envoyées

struct Bench {
    GeometryEngine engine;
    Cycles now{};

    Cycles send(unsigned command, std::initializer_list<std::uint32_t> parameters = {}) {
        Cycles resume = now;
        if (parameters.size() == 0) resume = engine.write(port(command), 0, all, now);
        for (const auto parameter : parameters) resume = engine.write(port(command), parameter, all, now);
        return resume;
    }
    std::uint32_t status() { return engine.read(gxstat, now); }
    void wait() {
        now += later;
        engine.run(now);
    }
    std::int32_t clip(unsigned index) { return static_cast<std::int32_t>(engine.read(0x240 + index * 4, now)); }
};

void matrix_maths_test() {
    const auto s = scale(std::initializer_list<std::uint32_t>{fx(2), fx(3), fx(4)});
    const auto t = translation(std::initializer_list<std::uint32_t>{fx(1), fx(2), fx(3)});
    check(multiply(identity(), t) == t && multiply(t, identity()) == t, "identité neutre");
    const auto st = multiply(s, t);
    const auto ts = multiply(t, s);
    check(st[12] == fixed(1) && st[13] == fixed(2) && st[14] == fixed(3) && st[0] == fixed(2),
          "S × T : la translation reste entière");
    check(ts[12] == fixed(2) && ts[13] == fixed(6) && ts[14] == fixed(12), "T × S : la translation est mise à l'échelle");
    auto tiny = identity();
    tiny[0] = 1;
    check(transform({-1, 0, 0, 0}, tiny)[0] == -1 && transform({1, 0, 0, 0}, tiny)[0] == 0 &&
              multiply(s, s)[0] == fixed(4),
          "produits de 24 bits de fraction, décalés de 12 (arrondi vers le bas)");
}

void matrix_commands_test() {
    Bench bench;
    bench.send(mtx_mode, {1});
    bench.send(mtx_scale, {fx(2), fx(2), fx(2)});
    bench.send(mtx_trans, {fx(1), 0, 0});
    bench.wait();
    check(bench.clip(12) == fixed(2) && bench.clip(0) == fixed(2), "C = M × C : translation après l'échelle, mise à l'échelle");
    bench.send(mtx_mode, {0});
    bench.send(mtx_trans, {0, fx(1), 0});
    bench.wait();
    check(bench.clip(13) == fixed(1) && bench.clip(12) == fixed(2), "découpage = position × projection");

    Bench both;
    both.send(mtx_mode, {2});
    both.send(mtx_scale, {fx(2), fx(2), fx(2)});
    both.send(mtx_mult_3x3, {0, fx(1), 0, fx(-1), 0, 0, 0, 0, fx(1)});  // quart de tour
    both.send(mtx_trans, {fx(5), 0, 0});
    both.wait();
    const auto vector = [&](unsigned index) { return static_cast<std::int32_t>(both.engine.read(0x280 + index * 4, both.now)); };
    check(vector(1) == fixed(1) && vector(3) == fixed(-1) && vector(0) == 0 && vector(8) == fixed(1),
          "mode 2 : rotation sur la matrice des vecteurs, sans l'échelle ; VECMTX en 3 × 3");
    // La dernière commande s'applique la première au sommet : translation, puis
    // rotation et échelle.
    check(both.clip(1) == fixed(2) && both.clip(12) == 0 && both.clip(13) == fixed(10),
          "mode 2 : la position prend l'échelle et la translation");
    both.send(mtx_mode, {3});
    both.send(mtx_identity);
    both.wait();
    check(both.clip(1) == fixed(2), "mode 3 : la texture ne touche pas le découpage");

    Bench load;
    load.send(mtx_mode, {1});
    load.send(mtx_load_4x3, {fx(2), 0, 0, 0, fx(2), 0, 0, 0, fx(2), fx(1), fx(2), fx(3)});
    load.wait();
    check(load.clip(0) == fixed(2) && load.clip(3) == 0 && load.clip(12) == fixed(1) && load.clip(14) == fixed(3) &&
              load.clip(15) == fixed(1),
          "MTX_LOAD_4x3 : quatrième colonne 0, 0, 0, 1,0");
}

void stack_test() {
    Bench bench;
    const auto level = [&] { return (bench.status() >> 8U) & 31U; };
    bench.send(mtx_mode, {1});
    bench.send(mtx_trans, {fx(1), 0, 0});
    bench.send(mtx_push);
    bench.send(mtx_trans, {fx(1), 0, 0});
    bench.send(mtx_push);
    bench.send(mtx_identity);
    bench.wait();
    check(level() == 2 && bench.clip(12) == 0, "deux PUSH : niveau 2");
    bench.send(mtx_pop, {2});
    bench.wait();
    check(level() == 0 && bench.clip(12) == fixed(1), "POP 2 : la première matrice poussée");
    bench.send(mtx_pop, {0x3f});  // -1
    bench.wait();
    check(level() == 1 && bench.clip(12) == fixed(2), "POP -1 : la matrice libérée revient");
    bench.send(mtx_store, {5});
    bench.send(mtx_identity);
    bench.send(mtx_restore, {5});
    bench.wait();
    check(bench.clip(12) == fixed(2) && level() == 1 && (bench.status() & 0x8000U) == 0, "STORE et RESTORE, pointeur inchangé");
    bench.send(mtx_store, {31});
    bench.wait();
    check((bench.status() & 0x8000U) != 0, "STORE 31 : erreur de pile");
    bench.engine.write(gxstat, 0x8000, all, bench.now);
    check((bench.status() & 0x8000U) == 0, "GXSTAT bit 15 écrit à 1 : erreur effacée");
    for (int push = 0; push < 30; ++push) bench.send(mtx_push);
    bench.wait();
    check(level() == 31 && (bench.status() & 0x8000U) == 0, "31 entrées : pas d'erreur");
    bench.send(mtx_push);
    bench.wait();
    check((bench.status() & 0x8000U) != 0, "PUSH sur l'entrée 31 : erreur");

    Bench projection;
    projection.send(mtx_mode, {0});
    projection.send(mtx_trans, {fx(3), 0, 0});
    projection.send(mtx_push);
    projection.send(mtx_identity);
    projection.wait();
    check((projection.status() & 0x2000U) != 0 && (projection.status() & 0x8000U) == 0, "projection : une entrée, niveau 1");
    projection.send(mtx_push);
    projection.wait();
    check((projection.status() & 0xa000U) == 0x8000U, "deuxième PUSH : erreur, le pointeur de 1 bit revient à 0");
    projection.send(mtx_pop, {7});  // paramètre ignoré
    projection.wait();
    check(projection.clip(12) == 0 && (projection.status() & 0x2000U) != 0, "POP de projection : un niveau, quel que soit le paramètre");
    projection.engine.write(gxstat, 0x8000, all, projection.now);
    check((projection.status() & 0xa000U) == 0, "acquittement : erreur effacée, pointeur de projection à 0");
    projection.send(mtx_pop, {1});
    projection.wait();
    check((projection.status() & 0xa000U) == 0xa000U, "POP de la pile de projection vide : erreur, pointeur à 1");

    Bench busy;
    busy.send(mtx_push);
    check((busy.status() & 0x4000U) != 0, "PUSH en cours : GXSTAT bit 14");
    busy.now += 17;
    check((busy.status() & 0x4000U) == 0, "PUSH fini (17 cycles)");
}

void packed_commands_test() {
    Bench bench;
    for (const auto word : {0x001c'0510U, 1U, fx(1), fx(2), fx(3), 0U}) bench.engine.write(0, word, all, bench.now);
    bench.wait();
    check(bench.clip(12) == fixed(1) && bench.clip(13) == fixed(2) && bench.clip(14) == fixed(3) && bench.status() == 0x0600'0000U,
          "GXFIFO groupé : MTX_MODE, commande 05h ignorée, MTX_TRANS ; mot nul ignoré");
    for (const auto word : {0x1515'1115U, 0x0000'1214U, 0U, 1U}) bench.engine.write(0x3c, word, all, bench.now);  // miroir
    bench.wait();
    check(bench.clip(12) == 0 && ((bench.status() >> 8U) & 31U) == 0, "commandes sans paramètre groupées, puis RESTORE et POP");
    bench.engine.write(0, 0x0000'0505U, all, bench.now);
    check(bench.status() == 0x0600'0000U, "commandes invalides : rien dans le FIFO");
}

void timing_test() {
    Bench bench;
    for (unsigned index = 0; index < 15; ++index) bench.engine.write(port(mtx_load_4x4), fx(1), all, bench.now);
    check(((bench.status() >> 16U) & 0x1ffU) == 11 && (bench.status() & 0x0800'0000U) != 0,
          "15 paramètres sur 16 : 4 dans le PIPE, 11 dans le FIFO, moteur occupé");
    bench.engine.write(port(mtx_load_4x4), fx(1), all, bench.now);
    bench.now += 33;
    check((bench.status() & 0x0800'0000U) != 0 && (bench.status() & 0x0400'0000U) != 0, "MTX_LOAD_4x4 : 34 cycles");
    bench.now += 1;
    check((bench.status() & 0x0800'0000U) == 0, "fini au 34e cycle");
    bench.send(mtx_mode, {2});
    bench.send(mtx_trans, {0, 0, 0});
    bench.now += 1 + 22 + 30 - 1;
    check((bench.status() & 0x0800'0000U) != 0, "MTX_TRANS en mode 2 : 30 cycles de plus");
    bench.now += 1;
    check((bench.status() & 0x0800'0000U) == 0, "fini");

    Bench full;
    for (unsigned index = 1; index <= 261; ++index)
        check(full.engine.write(port(mtx_identity), 0, all, full.now) == full.now, "place libre : pas d'attente");
    check(((full.status() >> 16U) & 0x1ffU) == 256 && (full.status() & 0x0100'0000U) != 0, "GXSTAT : 256 entrées, plein");
    check((full.status() & 0x0200'0000U) == 0 && !full.engine.wants_dma(), "plus de la moitié : ni bit 25, ni DMA");
    // À 19 cycles, la 2e commande laisse 3 entrées au PIPE : rien ne quitte le
    // FIFO (il faut moins de 3). À 38, la 3e en laisse 2 : 2 entrées passent.
    check(full.engine.write(port(mtx_identity), 0, all, full.now) == 38,
          "FIFO et PIPE pleins (260) : la 262e écriture attend qu'une place se libère");
}

void irq_test() {
    Bench bench;
    bench.engine.write(gxstat, 0x8000'0000U, all, bench.now);  // IRQ quand le FIFO est vide
    check(bench.engine.irq_condition() && (bench.status() >> 30U) == 2, "FIFO vide : condition vraie, bits 30-31 relus");
    for (int index = 0; index < 10; ++index) bench.send(mtx_identity);
    check(!bench.engine.irq_condition(), "FIFO occupé : condition fausse");
    bench.wait();
    check(bench.engine.irq_condition(), "vidé : condition vraie");
    bench.engine.write(gxstat, 0x4000'0000U, all, bench.now);  // moins de la moitié
    for (int index = 0; index < 141; ++index) bench.send(mtx_identity);  // une s'exécute, 4 au PIPE, 136 au FIFO
    check(!bench.engine.irq_condition() && !bench.engine.wants_dma(), "136 entrées dans le FIFO : plus de la moitié");
    bench.now += 19 * 9;
    check(((bench.status() >> 16U) & 0x1ffU) == 128 && !bench.engine.irq_condition() && !bench.engine.wants_dma(),
          "128 entrées : pas moins de la moitié");
    bench.now += 19;
    check(((bench.status() >> 16U) & 0x1ffU) == 126 && bench.engine.irq_condition() && bench.engine.wants_dma(),
          "126 entrées : condition vraie, DMA demandée");
}

void swap_buffers_test() {
    Bench bench;
    bench.send(mtx_mode, {1});
    bench.send(mtx_trans, {fx(1), 0, 0});
    bench.send(swap_buffers, {0});
    bench.send(mtx_identity);
    bench.wait();
    check(bench.clip(12) == fixed(1) && (bench.status() & 0x0800'0000U) != 0, "SWAP_BUFFERS : le moteur attend le V-Blank");
    bench.engine.on_vblank(bench.now);
    bench.now += 391;
    check(bench.clip(12) == fixed(1), "V-Blank, puis 392 cycles");
    bench.now += 1;
    check(bench.clip(12) == 0 && (bench.status() & 0x0800'0000U) != 0, "la commande suivante commence ensuite (effet dès son début)");
    bench.now += 19;
    check((bench.status() & 0x0800'0000U) == 0, "et finit 19 cycles plus tard");
}

void tests_test() {
    Bench bench;
    bench.send(mtx_mode, {2});
    bench.send(mtx_trans, {fx(1), fx(2), fx(3)});
    bench.wait();
    bench.send(pos_test, {fx(0.5) & 0xffffU, 0});
    check((bench.status() & 1U) != 0, "POS_TEST en cours : bit 0");
    bench.wait();
    const auto result = [&](unsigned index) { return static_cast<std::int32_t>(bench.engine.read(0x220 + index * 4, bench.now)); };
    check(result(0) == fixed(1.5) && result(1) == fixed(2) && result(2) == fixed(3) && result(3) == fixed(1) && (bench.status() & 1U) == 0,
          "POS_TEST : (x, y, z, 1) × découpage");
    bench.send(vec_test, {256U | (0x300U << 10U)});  // x = 0,5, y = -0,5 (9 bits de fraction)
    bench.wait();
    check(bench.engine.read(0x230, bench.now) == (0x0800U | (0xf800U << 16U)) && (bench.engine.read(0x234, bench.now) & 0xffffU) == 0,
          "VEC_TEST : 12 bits de fraction, signe sur 4 bits");
    bench.send(mtx_scale, {fx(2), fx(2), fx(2)});  // ne touche pas les vecteurs
    bench.send(mtx_mult_3x3, {fx(2), 0, 0, 0, fx(2), 0, 0, 0, fx(2)});
    bench.send(vec_test, {256U});
    bench.wait();
    check((bench.engine.read(0x230, bench.now) & 0xffffU) == 0xf000U, "VEC_TEST : 1,0 déborde en -1,0, comme le décrit GBATEK");
}

// BOX_TEST : les six faces de la boîte, découpées par le volume de vue.
void box_test_test() {
    Bench bench;
    const auto pair = [](double low, double high) { return (fx(low) & 0xffffU) | (fx(high) << 16U); };
    const auto visible = [&](std::array<double, 3> corner, std::array<double, 3> size) {
        bench.send(box_test, {pair(corner[0], corner[1]), pair(corner[2], size[0]), pair(size[1], size[2])});
        check((bench.status() & 1U) != 0, "BOX_TEST en cours : bit 0");
        bench.wait();
        check((bench.status() & 1U) == 0, "BOX_TEST fini");
        return (bench.status() & 2U) != 0;
    };
    const auto attributes = [&](std::uint32_t value) {  // appliqués par BEGIN_VTXS
        bench.send(polygon_attr, {value});
        bench.send(begin_vtxs, {0});
        bench.send(end_vtxs);
    };
    constexpr std::uint32_t far_faces = 0x1000, one_dot_faces = 0x2000;
    attributes(far_faces | one_dot_faces);
    check(visible({-0.5, -0.5, -0.5}, {1, 1, 1}), "boîte dans le volume de vue");
    check(visible({0, 0, 0}, {0, 0, 0}), "boîte d'un point, dans le volume");
    for (unsigned axis = 0; axis < 3; ++axis) {
        std::array<double, 3> corner{-0.5, -0.5, -0.5};
        corner[axis] = 1.5;
        check(!visible(corner, {1, 1, 1}), "boîte au-delà d'une face du volume");
        corner[axis] = -2.5;
        check(!visible(corner, {1, 1, 1}), "boîte en deçà de la face opposée");
        std::array<double, 3> size{1, 1, 1};
        size[axis] = 2.5;
        check(visible(corner, size), "le même coin, assez de largeur, de hauteur ou de profondeur pour entrer");
        corner[axis] = 1.5;
        size[axis] = -1;
        check(visible(corner, size), "largeur, hauteur ou profondeur négative");
    }
    check(!visible({-2, -2, -2}, {4, 4, 4}), "boîte autour de tout le volume : aucune face dedans (GBATEK)");
    for (unsigned axis = 0; axis < 3; ++axis) {
        std::array<double, 3> corner{-2, -2, -2};
        std::array<double, 3> size{4, 4, 4};
        size[axis] = 2.5;  // de -2 à 0,5
        const auto last_face = visible(corner, size);
        corner[axis] = -0.5;  // de -0,5 à 2
        check(last_face && visible(corner, size), "une seule des six faces traverse le volume");
    }
    check(visible({-2, -0.5, -0.5}, {4, 1, 1}), "tous les coins dehors, des faces qui traversent");

    // Un huitième de tour : un mur qui passe au large du coin du volume,
    // sans que ses coins soient du même côté d'une face.
    bench.send(mtx_mode, {0});
    bench.send(mtx_load_4x3, {fx(1), fx(1), 0, fx(-1), fx(1), 0, 0, 0, fx(1), 0, 0, 0});
    check(!visible({1.25, -1.25, 0}, {0, 2.5, 0.5}) && visible({0.75, -1.25, 0}, {0, 2.5, 0.5}), "découpage exact, pas coin par coin");
    bench.send(mtx_identity);

    // Un couloir traverse le plan lointain et le plan proche.
    check(visible({-0.5, -0.5, -1.5}, {1, 1, 3}), "faces coupant le plan lointain, permises");
    attributes(one_dot_faces);
    check(!visible({-0.5, -0.5, -1.5}, {1, 1, 3}) && visible({-0.5, -0.5, -0.5}, {1, 1, 1}), "cachées si POLYGON_ATTR bit 12 est à 0");

    bench.engine.write(0x210, 0, all, bench.now);  // DISP_1DOT_DEPTH : 0
    check(visible({0, 0, 0}, {0, 0, 0}), "faces d'un point, permises");
    attributes(far_faces);
    check(!visible({0, 0, 0}, {0, 0, 0}) && visible({-0.5, -0.5, -0.5}, {1, 1, 1}), "cachées si POLYGON_ATTR bit 13 est à 0");

    // Derrière des commandes lentes : occupé dès l'envoi, et jamais libre avec
    // la réponse du test d'avant.
    for (unsigned count = 0; count < 4; ++count) bench.send(mtx_mult_3x3, {fx(1), 0, 0, 0, fx(1), 0, 0, 0, fx(1)});
    bench.send(box_test, {pair(1.5, 1.5), pair(1.5, 1), pair(1, 1)});
    unsigned waited = 0;
    for (; (bench.status() & 1U) != 0 && waited < later; ++waited) ++bench.now;
    check(waited > 4 * 28 + 100 && waited < later && (bench.status() & 2U) == 0, "BOX_TEST en file : bit 0 levé jusqu'à sa réponse");
}

// File de commandes : le même comportement qu'un tube de 4 entrées et un FIFO
// séparés, entrées sorties rendues au passage de 1024 comprises.
void command_fifo_test() {
    CommandFifo fifo;
    std::vector<std::uint32_t> pipe;
    std::deque<std::uint32_t> waiting;
    std::mt19937 random{3};
    std::uint32_t next = 0;
    for (unsigned step = 0; step < 20'000; ++step) {
        // De longues montées, puis de longues descentes, parfois jusqu'au vide.
        const auto rising = (step / 1500) % 2 == 0;
        if (random() % 8 < (rising ? 5U : 3U)) {
            fifo.push(Entry{0x20, next});
            if (waiting.empty() && pipe.size() < 4) pipe.push_back(next);
            else waiting.push_back(next);
            ++next;
        } else if (!pipe.empty()) {
            fifo.pop();
            pipe.erase(pipe.begin());
            if (pipe.size() < 3)
                for (unsigned moved = 0; moved < 2 && !waiting.empty(); ++moved) {
                    pipe.push_back(waiting.front());
                    waiting.pop_front();
                }
        }
        check(fifo.empty() == pipe.empty() && fifo.total() == pipe.size() + waiting.size() &&
                  fifo.fifo_count() == std::min<std::size_t>(waiting.size(), 256) && fifo.full() == (waiting.size() >= 256) &&
                  (pipe.empty() || fifo.front().parameter == pipe.front()),
              "file de commandes : tube et FIFO");
    }
    check(next > 9000, "assez d'entrées pour rendre leur place plusieurs fois");
}

} // namespace

int main() {
    command_fifo_test();
    matrix_maths_test();
    matrix_commands_test();
    stack_test();
    packed_commands_test();
    timing_test();
    irq_test();
    swap_buffers_test();
    tests_test();
    box_test_test();
    return 0;
}
