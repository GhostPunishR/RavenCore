#include "check.hpp"
#include "ppu/yuv_converter.hpp"
#include "service_client.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

/** Conversion des images de vidéo par « y2r:u ». */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t y_plane = buffer, u_plane = buffer + 0x2000, v_plane = buffer + 0x3000, output = buffer + 0x4000;
constexpr std::uint32_t width = 16, lines = 24;

struct Video {
    Video() : service(client.open("y2r:u")) {
        check(client.send(*service, 0x2b) == 0 && client.send(*service, 0xf) == 0, "pilote");
        event = client.object<Event>(3);
        check(event != nullptr && !event->signaled, "événement de fin");
    }
    Result send(std::uint32_t command, std::initializer_list<std::uint32_t> words = {}) { return client.send(*service, command, words); }
    std::uint32_t get(std::uint32_t command) {
        check(send(command) == 0, "lecture d'un réglage");
        return client.word(2);
    }
    void set(std::uint32_t input, std::uint32_t format, std::uint32_t rotation, bool tiled, std::uint32_t standard = 0) {
        check(send(0x29, {input | format << 8U | rotation << 16U | std::uint32_t{tiled} << 24U, width | lines << 16U, standard | 0x80U << 16U}) == 0,
              "réglages");
    }
    void put(std::uint32_t address, std::uint32_t value) { client.kernel().memory.space().write(address, static_cast<std::uint8_t>(value)); }
    std::uint32_t byte(std::uint32_t address) { return client.kernel().memory.space().read<std::uint8_t>(address); }
    void run() {
        check(send(0x26) == 0 && event->signaled && get(0x28) == 0 && get(0x19) == 1, "conversion finie");
        event->signaled = false;
    }

    Client client;
    std::shared_ptr<Service> service;
    std::shared_ptr<Event> event;
};

std::uint32_t luminance(std::uint32_t x, std::uint32_t y) { return 20 + x * 3 + y * 7; }
std::uint32_t blue(std::uint32_t x, std::uint32_t y) { return 100 + x * 5 + y * 2; }
std::uint32_t red(std::uint32_t x, std::uint32_t y) { return 180 - x * 4 - y * 3; }

// Formule de la norme BT.601, en nombres réels.
std::array<double, 3> expected(double y, double u, double v) {
    return {y + 1.402 * (v - 128), y - 0.344136 * (u - 128) - 0.714136 * (v - 128), y + 1.772 * (u - 128)};
}
void check_color(Video& video, std::uint32_t address, std::uint32_t x, std::uint32_t y, std::uint32_t chroma_y) {
    const auto wanted = expected(luminance(x, y), blue(x / 2, chroma_y), red(x / 2, chroma_y));
    for (std::uint32_t component = 0; component < 3; ++component)
        check(std::abs(video.byte(address + 2 - component) - std::clamp(wanted[component], 0.0, 255.0)) <= 1.0, "couleur d'un point");
}

// Trois plans, avec ou sans octet perdu, une chrominance par ligne ou pour deux.
void planes_test(bool half, std::uint32_t step) {
    Video video;
    const auto chroma_lines = half ? lines / 2 : lines;
    for (std::uint32_t y = 0; y < lines; ++y)
        for (std::uint32_t x = 0; x < width; ++x) video.put(y_plane + (y * width + x) * step, luminance(x, y));
    // Les plans de chrominance ont quatre octets de trop à chaque ligne.
    const auto line = width / 2 * step;
    for (std::uint32_t y = 0; y < chroma_lines; ++y)
        for (std::uint32_t x = 0; x < width / 2; ++x) {
            video.put(u_plane + y * (line + 4) + x * step, blue(x, y));
            video.put(v_plane + y * (line + 4) + x * step, red(x, y));
        }
    video.set((half ? 1U : 0U) | (step == 2 ? 2U : 0U), 1, 0, false);
    check(video.send(0x10, {y_plane, width * lines * step, width * step, 0}) == 0, "luminance");
    check(video.send(0x11, {u_plane, line * chroma_lines, line, 4}) == 0 && video.send(0x12, {v_plane, line * chroma_lines, line, 4}) == 0, "chrominances");
    check(video.send(0x18, {output, width * lines * 3, width * 3, 16}) == 0, "sortie");
    video.run();
    for (std::uint32_t y = 0; y < lines; ++y)
        for (std::uint32_t x = 0; x < width; ++x) check_color(video, output + y * (width * 3 + 16) + x * 3, x, y, half ? y / 2 : y);
    check(video.byte(output + width * 3) == 0, "saut intact");
}

// Une image Y, U, Y, V en noir et blanc, dont chaque point a sa valeur.
void fill_packed(Video& video) {
    for (std::uint32_t y = 0; y < lines; ++y)
        for (std::uint32_t x = 0; x < width; ++x) {
            video.put(y_plane + (y * width + x) * 2, luminance(x, y));
            video.put(y_plane + (y * width + x) * 2 + 1, 128);
        }
    check(video.send(0x13, {y_plane, width * lines * 2, width * 2, 0}) == 0, "image");
    check(video.send(0x18, {output, width * lines * 4, width * 4, 0}) == 0, "sortie");
}

// Chaque bande de huit lignes tourne à part ; les pavés suivent une courbe en Z.
void layout_test() {
    for (std::uint32_t rotation = 0; rotation < 4; ++rotation)
        for (const bool tiled : {false, true}) {
            Video video;
            video.set(4, 0, rotation, tiled);
            fill_packed(video);
            video.run();
            const auto columns = rotation % 2 == 0 ? width : 8, rows = rotation % 2 == 0 ? 8 : width;
            for (std::uint32_t band = 0; band < lines / 8; ++band)
                for (std::uint32_t row = 0; row < rows; ++row)
                    for (std::uint32_t column = 0; column < columns; ++column) {
                        const std::uint32_t source_x[] = {column, row, width - 1 - column, width - 1 - row};
                        const std::uint32_t source_y[] = {row, 7 - column, 7 - row, column};
                        std::uint32_t place = row * columns + column;
                        if (tiled) {
                            place = (row / 8 * (columns / 8) + column / 8) * 64;
                            for (std::uint32_t bit = 0; bit < 3; ++bit)
                                place += (column >> bit & 1U) << (2 * bit) | (row >> bit & 1U) << (2 * bit + 1);
                        }
                        const auto address = output + (band * width * 8 + place) * 4;
                        const auto light = luminance(source_x[rotation], band * 8 + source_y[rotation]);
                        check(video.byte(address) == 0x80 && video.byte(address + 1) == light && video.byte(address + 3) == light, "place d'un point");
                    }
        }
}

void formats_test() {
    Video video;
    fill_packed(video);
    video.put(y_plane, 0xff);
    video.put(y_plane + 1, 128);
    video.put(y_plane + 3, 128);
    for (const auto& [format, white] : {std::pair{0U, 0xffff'ff80U}, {1U, 0xff'ffffU}, {2U, 0xffffU}, {3U, 0xffffU}}) {
        video.set(4, format, 0, false);
        check(video.send(0x13, {y_plane, width * lines * 2, width * 2, 0}) == 0 && video.send(0x18, {output, width * lines * 4, 0, 0}) == 0, "transferts");
        video.run();
        const auto mask = format == 0 ? 0xffff'ffffU : format == 1 ? 0xff'ffffU : 0xffffU;
        check((video.client.read(output) & mask) == white, "format de sortie");
    }
    // Étendue réduite : 16 est le noir et 235 le blanc.
    for (const std::uint32_t standard : {2U, 3U}) {
        video.put(y_plane, 16);
        video.put(y_plane + 2, 235);
        video.set(4, 1, 0, false, standard);
        fill_packed(video);
        video.put(y_plane, 16);
        video.put(y_plane + 2, 235);
        video.run();
        check((video.client.read(output) & 0xff'ffffU) == 0 && video.byte(output + 3) == 255 && video.byte(output + 5) == 255, "étendue réduite");
    }
}

void settings_test() {
    Video video;
    for (const auto& [command, value, wrong] : {std::array{0x1U, 3U, 5U}, {0x3U, 2U, 4U}, {0x5U, 3U, 4U}, {0x7U, 1U, 2U}, {0x1aU, 1024U, 12U}, {0x1cU, 240U, 0U}}) {
        check(video.send(command, {value}) == 0 && video.get(command + 1) == value, "réglage gardé");
        check(result::failed(video.send(command, {wrong})) && video.get(command + 1) == value, "réglage refusé");
    }
    for (const std::uint32_t command : {0x9U, 0xbU, 0xdU, 0x22U}) check(video.send(command, {1}) == 0 && video.get(command + 1) == 1, "option");
    check(video.send(0x1e, {0x0002'0001, 0x0004'0003, 0xfff0'0005, 0x0008'0007}) == 0 && video.send(0x1f) == 0, "facteurs");
    check(video.client.word(2) == 0x0002'0001 && video.client.word(4) == 0xfff0'0005, "facteurs gardés");
    check(video.send(0x21, {0}) == 0 && (video.client.word(2) & 0xffffU) == 0x100 && result::failed(video.send(0x21, {4})), "norme");
    check(video.send(0x24, {1, 2, 3, 4, 5, 6, 7, 8}) == 0 && video.send(0x25) == 0 && video.client.word(2) == 1 && video.client.word(9) == 8, "trame");

    // Sans interruption, l'événement ne vient pas ; une image trop courte ou hors de la mémoire est notée.
    video.set(4, 0, 0, false);
    fill_packed(video);
    check(video.send(0xd, {0}) == 0 && video.send(0x26) == 0 && !video.event->signaled, "sans événement");
    check(video.client.log.empty() && video.send(0x26) == 0 && !video.client.log.empty(), "transferts épuisés");
    video.client.log.clear();
    check(video.send(0x13, {0x0800'0000U - 0x100U, width * lines * 2, width * 2, 0}) == 0 && video.send(0x26) == 0 && !video.client.log.empty(), "hors de la mémoire");
}

} // namespace

int main() {
    for (const bool half : {false, true})
        for (const std::uint32_t step : {1U, 2U}) planes_test(half, step);
    layout_test();
    formats_test();
    settings_test();
    return 0;
}
