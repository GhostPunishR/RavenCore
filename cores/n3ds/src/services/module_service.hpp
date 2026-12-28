#pragma once

#include "kernel/kernel.hpp"
#include "modules/module_loader.hpp"
#include "services/service.hpp"

// « ldr:ro », qui charge les modules de code d'un jeu (« .cro ») et les lie entre eux
// (3dbrew, « RO Services »). La console vérifie d'abord la signature d'une liste de
// leurs empreintes (« .crr ») ; le jeu ayant été démarré, ici tous conviennent.
namespace ravenemu::n3ds {

class ModuleService final : public Service {
public:
    ModuleService(Kernel& kernel, const Program& program) : loader_(kernel.memory, program) {}
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) { archive(loader_); }

private:
    void initialize(Request& request);
    void load(Request& request);
    void with_process(Request& request, unsigned handle_index, Result (ModuleLoader::*operation)(std::uint32_t));

    ModuleLoader loader_;
};

} // namespace ravenemu::n3ds
