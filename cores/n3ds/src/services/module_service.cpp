#include "services/module_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {
namespace {

constexpr Result already_started =
    result::make(result::Level::usage, result::Summary::invalid_state, result::Module::ro, result::already_initialized_value);
constexpr Result not_a_process =
    result::make(result::Level::usage, result::Summary::internal, result::Module::ro, result::invalid_handle_value);
static_assert(already_started == 0xe0a1'2ff9 && not_a_process == 0xe161'2ff7);

} // namespace

void ModuleService::handle(Request& request) {
    // Chaque commande présente en dernier une poignée du jeu sur lui-même.
    switch (request.command()) {
    case 0x1: return initialize(request);
    case 0x2:                                     // LoadCRR
    case 0x3: return request.reply(result::success);  // UnloadCRR
    case 0x4:                                     // LoadCRO, puis la même du système 7.2
    case 0x9: return load(request);
    case 0x5: return with_process(request, 5, &ModuleLoader::unload);
    case 0x6: return with_process(request, 3, &ModuleLoader::link);
    case 0x7: return with_process(request, 3, &ModuleLoader::unlink);
    case 0x8:
        loader_.stop();
        return request.reply(result::success);
    default: return request.unsupported("ldr:ro");
    }
}

// 1 : adresse du fichier qui décrit le programme ; 2 : taille ; 3 : où le placer.
void ModuleService::initialize(Request& request) {
    if (loader_.started()) return request.reply(already_started);
    if (!request.object<Process>(5)) return request.reply(not_a_process);
    request.reply(loader_.start({request.word(1), request.word(3), request.word(2)}));
}

// 1 : fichier ; 2 : où le placer ; 3 : taille ; 4 et 6 : mémoire des données et sa
// taille ; 7 et 8 : de même, pour celles qui partent de zéro ; 9 : lié aussitôt ;
// 10 : ce que le jeu ne reprendra pas. Rend la taille du module, que ce cœur garde entier.
void ModuleService::load(Request& request) {
    if (!request.object<Process>(13)) return request.reply(not_a_process);
    const auto size = request.word(3);
    const auto done = loader_.load({request.word(1), request.word(2), size}, {request.word(4), request.word(6), request.word(7), request.word(8)},
                                   (request.word(9) & 0xffU) != 0, request.word(10) != 0);
    request.reply(done, 2);
    request.set(2, result::failed(done) ? 0U : size);
}

void ModuleService::with_process(Request& request, unsigned handle_index, Result (ModuleLoader::*operation)(std::uint32_t)) {
    request.reply(request.object<Process>(handle_index) ? (loader_.*operation)(request.word(1)) : not_a_process);
}

} // namespace ravenemu::n3ds
