#include "machine/machine.hpp"

#include "ravenemu/sha256.hpp"
#include "ravenemu/state_archive.hpp"

#include <algorithm>

// États instantanés de la machine NDS : l'en-tête commun aux cœurs RavenCore
// (« RVNS », version, console, empreinte de la ROM), puis l'état de chaque
// composant, décrit une seule fois par sa fonction `serialize`.
namespace ravenemu::nds {

namespace {

constexpr std::uint32_t magic = 0x52564e53U;  // « RVNS »
constexpr std::uint16_t version = 1;
// Version 2 : la version 1, puis la veille. Écrite seulement quand la console
// dort : les autres états restent ceux de la version 1, que les versions
// précédentes de RavenCore relisent.
constexpr std::uint16_t asleep_version = 2;
// Version 3 : la version 2, puis la Wi-Fi. Écrite seulement quand le jeu s'en
// est servi (Wifi::used) ; un état de version 1 ou 2 se relit avec la Wi-Fi à
// la mise sous tension.
constexpr std::uint16_t wifi_version = 3;
// Version 4 : la version 3, puis la puce infrarouge de la cartouche. Écrite
// pour les seules cartouches qui en ont une (GameCard::has_infrared) : les
// états des autres jeux ne changent pas. Un état plus ancien garde
// l'identifiant de puce de son démarrage, sans le drapeau infrarouge : la
// cartouche y reste sans puce infrarouge jusqu'au redémarrage du jeu. Une
// version 1 à 3 qui porte ce drapeau est incohérente.
constexpr std::uint16_t infrared_version = 4;
constexpr std::uint8_t console = 3;  // DS (0 : Game Boy, 2 : GBA)

} // namespace

template <class Archive>
void Machine::serialize(Archive& archive, std::uint16_t format) {
    hw.line_thread.finish();    // l'image à l'écran
    hw.render_thread.finish();  // l'image 3D, et ce que lit son rendu
    if constexpr (Archive::loading) {  // les images d'avant ne valent plus
        bus9.close_code();
        bus7.close_code();
        hw.render_thread.forget();
        hw.drawn_a.forget();
        hw.drawn_b.forget();
    }
    archive(hw, bus9, bus7, arm9, arm7, bios9, bios7);
    if (format >= asleep_version) archive(hw.asleep);
    if (format >= wifi_version) archive(hw.wifi);
    if (format >= infrared_version) archive(hw.card.infrared());
}

const std::array<std::uint8_t, 32>& Machine::rom_hash() const {
    if (!rom_hash_) rom_hash_ = ravenemu::detail::sha256(hw.card.rom());
    return *rom_hash_;
}

void Machine::reuse_rom_hash(const Machine& other) {
    if (!other.rom_hash_) return;
    const auto shared = hw.card.shared_rom() == other.hw.card.shared_rom();
    if (shared || std::ranges::equal(hw.card.rom(), other.hw.card.rom())) rom_hash_ = other.rom_hash_;
}

std::vector<std::uint8_t> Machine::save_state() const { return save_state(state::native_index_bytes); }

std::vector<std::uint8_t> Machine::save_state(unsigned index_bytes) const {
    ravenemu::detail::BinaryWriter out(6U << 20U);
    auto format = version;
    if (hw.asleep) format = asleep_version;
    if (hw.wifi.used()) format = wifi_version;
    if (hw.card.has_infrared()) format = infrared_version;
    out.u32(magic);
    out.u16(format);
    out.u8(console);
    out.raw(rom_hash());
    state::Writer writer{out, index_bytes};
    // La même fonction sert à lire : l'écriture ne change rien à la machine.
    const_cast<Machine&>(*this).serialize(writer, format);
    return std::move(out).take();
}

// Chaque version a deux dispositions (state_archive.hpp, `index`) : celle de
// cette plateforme d'abord, puis l'autre. Une lecture complète réécrit tout
// l'état, y compris ce qu'une première lecture refusée a laissé.
void Machine::load_state(std::span<const std::uint8_t> bytes) {
    try {
        read_state(bytes, state::native_index_bytes);
    } catch (const SaveStateError&) {
        read_state(bytes, state::native_index_bytes == 8 ? 4U : 8U);
    }
}

void Machine::read_state(std::span<const std::uint8_t> bytes, unsigned index_bytes) {
    ravenemu::detail::BinaryReader in{bytes};
    if (in.u32() != magic) throw SaveStateError("Ce fichier n'est pas un état RavenEmu");
    const auto format = in.u16();
    if (format < version || format > infrared_version) throw SaveStateError("Version d'état NDS non prise en charge");
    if (in.u8() != console) throw SaveStateError("État issu d'une autre console");
    std::array<std::uint8_t, 32> hash{};
    in.raw(hash);
    if (hash != rom_hash()) throw SaveStateError("État issu d'une autre ROM");
    state::Reader reader{in, index_bytes};
    hw.asleep = false;
    hw.wifi.reset();
    serialize(reader, format);
    if (!in.exhausted()) throw SaveStateError("État NDS corrompu");
    if (format < infrared_version && hw.card.has_infrared()) throw SaveStateError("État NDS corrompu");
    check_times();
    hw.sound.output().clear();
}

// Dates d'un état écrit entre deux tranches de temps : tout ce qui est échu
// avant `now` est traité. Le prochain événement d'écran, celui de la phase en
// cours, tombe donc dans la ligne qui suit (à `now` même pour une machine
// neuve) ; le son, les timers et les CPU ont avancé jusqu'à `now`, ou un peu
// au-delà par un accès du CPU en fin de tranche. Un état faux ne doit ni
// bloquer run_frame (aucune image ne finirait) ni lancer un rattrapage sans
// fin : une image de retard au plus, aucune date démesurée. Le compteur de
// microsecondes de la Wi-Fi a été calculé au plus tard à l'horloge de l'ARM7 :
// daté après, il resterait figé jusqu'à ce que l'horloge le rattrape.
void Machine::check_times() const {
    // Plus de mille ans de jeu. Sous cette borne, que `now` suit à un
    // échantillon près par le son, les sommes de dates ne débordent pas.
    constexpr Cycles time_limit = Cycles{1} << 60U;
    constexpr auto frame = LcdTiming::frame_cycles;
    const auto now = hw.now;
    const auto recent = [now](Cycles time, Cycles lag) { return time <= time_limit && (time >= now || now - time <= lag); };
    const auto lcd = hw.scheduler.time_of(Event::lcd);
    const auto consistent = lcd >= now && lcd - now <= LcdTiming::line_cycles &&
                            hw.lcd.expects_event_at(lcd) && recent(hw.sound.sample_time(), Sound::cycles_per_sample - 1) &&
                            recent(hw.timers9.last(), frame) && recent(hw.timers7.last(), frame) &&
                            recent(hw.arm9_time(), frame) && recent(hw.arm7_time(), frame) &&
                            hw.wifi.counter_updated_at() <= hw.arm7_time();
    if (!consistent) throw SaveStateError("État NDS corrompu");
}

} // namespace ravenemu::nds
