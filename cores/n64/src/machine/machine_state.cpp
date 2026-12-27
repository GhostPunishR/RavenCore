#include "machine/machine.hpp"

#include "ravenemu/binary_io.hpp"
#include "ravenemu/core.hpp"
#include "ravenemu/state_archive.hpp"

#include <array>

// États instantanés : l'en-tête commun aux cœurs RavenCore (« RVNS », version,
// console, empreinte de la ROM), puis chaque composant, décrit une seule fois
// par sa fonction `serialize`. Une valeur que la console ne peut pas contenir
// refuse l'état : aucune n'est lue sans être vérifiée si elle sert d'indice, de
// borne ou de date. Ce qu'un jeu écrit sur un disque 64DD n'y est pas : il reste
// sur le disque, comme sur une vraie console.
namespace ravenemu::n64 {
namespace {

constexpr std::uint32_t magic = 0x52564E53; // « RVNS »
constexpr std::uint16_t version = 3;
constexpr std::uint8_t console = 4; // 0 : Game Boy, 2 : GBA, 3 : DS

} // namespace

// L'ordonnanceur vient en premier : d'autres vérifient leurs dates avec lui.
template <class Archive>
void Machine::serialize(Archive& archive) {
    archive(scheduler_, wall_clock_, pins_, rdram_, rdram_interface_, mips_, signal_, display_, signal_program_, video_, audio_);
    archive(save_memory_, peripheral_, peripheral_chip_, serial_, cpu_, *save_);
    if (disk_drive_) archive(*disk_drive_);
}

std::vector<std::uint8_t> Machine::save_state() const {
    ravenemu::detail::BinaryWriter out(rdram_.size() * 2U);
    out.u32(magic);
    out.u16(version);
    out.u8(console);
    out.raw(rom_->hash());
    out.boolean(rdram_.size() == Rdram::expanded_size);
    out.boolean(disk_ != nullptr);
    if (disk_) out.raw(disk_->hash());
    ravenemu::state::Writer writer{out};
    // La même fonction sert à lire : l'écriture ne change rien à la machine.
    const_cast<Machine&>(*this).serialize(writer);
    return std::move(out).take();
}

void Machine::load_state(std::span<const std::uint8_t> bytes) {
    ravenemu::detail::BinaryReader in{bytes};
    if (in.u32() != magic) throw SaveStateError("Ce fichier n'est pas un état RavenEmu");
    if (in.u16() != version) throw SaveStateError("Version d'état Nintendo 64 non prise en charge");
    if (in.u8() != console) throw SaveStateError("État issu d'une autre console");
    std::array<std::uint8_t, 32> hash{};
    in.raw(hash);
    if (hash != rom_->hash()) throw SaveStateError("État issu d'une autre ROM");
    if (in.boolean() != (rdram_.size() == Rdram::expanded_size)) {
        throw SaveStateError(rdram_.size() == Rdram::expanded_size ? "État d'une console sans Expansion Pak" : "État d'une console avec Expansion Pak");
    }
    if (in.boolean() != (disk_ != nullptr)) throw SaveStateError(disk_ ? "État d'une console sans 64DD" : "État d'une console avec un 64DD");
    if (disk_) {
        in.raw(hash);
        if (hash != disk_->hash()) throw SaveStateError("État issu d'un autre disque");
    }
    ravenemu::state::Reader reader{in};
    serialize(reader);
    if (!in.exhausted()) throw SaveStateError("État instantané corrompu");
}

} // namespace ravenemu::n64
