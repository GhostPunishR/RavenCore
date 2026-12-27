#include "check.hpp"
#include "disk/disk_drive.hpp"
#include "disk/drive_firmware.hpp"
#include "machine/machine.hpp"
#include "ravenemu/core.hpp"
#include "test_disk.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <vector>

// Le lecteur 64DD : commandes, horloge, transferts, et la console qui démarre
// sur un disque.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

constexpr std::uint32_t c2_buffer = 0x05000000;
constexpr std::uint32_t sector_buffer = 0x05000400;
constexpr std::uint32_t data_register = 0x05000500;
constexpr std::uint32_t command_register = 0x05000508;
constexpr std::uint32_t status_register = command_register;
constexpr std::uint32_t track_register = 0x0500050C;
constexpr std::uint32_t transfer_register = 0x05000510;
constexpr std::uint32_t sector_register = 0x0500051C;
constexpr std::uint32_t reset_register = 0x05000520;
constexpr std::uint32_t sector_byte_register = 0x05000528;
constexpr std::uint32_t identity_register = 0x05000540;

constexpr std::uint32_t data_request = 0x40000000;
constexpr std::uint32_t c2_request = 0x10000000;
constexpr std::uint32_t transfer_interrupt = 0x04000000;
constexpr std::uint32_t command_interrupt = 0x02000000;
constexpr std::uint32_t disk_present = 0x01000000;
constexpr std::uint32_t busy = 0x00800000;
constexpr std::uint32_t reset_state = 0x00400000;
constexpr std::uint32_t motor_stopped = 0x00100000;
constexpr std::uint32_t head_retracted = 0x00080000;
constexpr std::uint32_t write_protected = 0x00040000;
constexpr std::uint32_t command_failed = 0x00020000;
constexpr std::uint32_t disk_changed = 0x00010000;

constexpr std::uint32_t start = 0x80000000;
constexpr std::uint32_t read_mode = 0x40000000;
constexpr std::uint32_t masked = 0x20000000;
constexpr std::uint32_t reset_transfer = 0x10000000;
constexpr std::uint32_t two_blocks = 0x02000000;
constexpr std::uint32_t clear_command_interrupt = 0x01000000;
constexpr std::uint32_t second_block = 0x005A0000;

constexpr std::uint32_t running = 0x80000000;
constexpr std::uint32_t another_block = 0x01000000;
constexpr std::uint32_t sector_errors = 0x00600000;

// Un lecteur seul, et de quoi lui parler comme un jeu.
struct Drive {
    explicit Drive(std::uint32_t region = japanese_disk) : disk{std::make_shared<Disk>(build_disk(region))} { command(0x0009); }

    std::shared_ptr<Disk> disk;
    InterruptPins pins;
    Scheduler scheduler;
    WallClock clock{scheduler};
    DiskDrive drive{disk, pins, scheduler, clock};

    std::uint32_t read(std::uint32_t address) { return drive.read_word(address); }
    void write(std::uint32_t address, std::uint32_t value) { drive.write_word(address, value); }
    [[nodiscard]] bool interrupted() const { return (pins.pending & InterruptPins::cartridge) != 0; }

    // Avance jusqu'à la prochaine chose que fait le lecteur ; faux s'il n'a rien à faire.
    bool advance() {
        if (scheduler.next() == Scheduler::never) return false;
        scheduler.now = scheduler.next();
        scheduler.dispatch([this](Event event) { event == Event::disk_command ? drive.finish_command() : drive.reach_sector(); });
        return true;
    }
    // Une commande, menée au bout ; rend STATUS et prend acte de l'interruption.
    std::uint32_t command(std::uint32_t code, std::uint32_t data = 0) {
        write(data_register, data << 16U);
        write(command_register, code << 16U);
        while ((read(status_register) & busy) != 0) check(advance(), "la commande finit");
        const auto status = read(status_register);
        check((status & command_interrupt) != 0 && interrupted(), "la fin est annoncée");
        write(transfer_register, clear_command_interrupt);
        check((read(status_register) & command_interrupt) == 0 && !interrupted(), "puis l'annonce est effacée");
        return status;
    }
    std::uint32_t answer(std::uint32_t code, std::uint32_t data = 0) {
        command(code, data);
        return read(data_register) >> 16U;
    }

    // Prépare un transfert, le lance.
    void transfer(std::uint32_t settings, std::size_t sector_size) {
        write(sector_byte_register, static_cast<std::uint32_t>(sector_size - 1) << 16U);
        write(transfer_register, reset_transfer);
        write(transfer_register, settings);
        write(transfer_register, settings | start);
    }
    // L'annonce suivante : STATUS, ou rien si le transfert est fini.
    std::optional<std::uint32_t> next_interrupt() {
        while (!interrupted())
            if (!advance()) return std::nullopt;
        const auto status = read(status_register);
        check((status & transfer_interrupt) != 0 && !interrupted(), "lire STATUS prend acte du secteur");
        return status;
    }
    // Lit la piste comme le fait un jeu, `blocks` blocs.
    std::vector<std::uint8_t> read_track(std::uint32_t settings, std::size_t sector_size, std::size_t blocks) {
        transfer(settings | read_mode, sector_size);
        std::vector<std::uint8_t> data;
        for (std::size_t block = 0; block < blocks; ++block) {
            for (unsigned sector = 0; sector < 85; ++sector) {
                const auto status = next_interrupt();
                check(status && (*status & data_request) != 0 && (*status & c2_request) == 0, "un secteur attend");
                check(((read(transfer_register) & another_block) != 0) == (block + 1 < blocks), "un autre bloc suit, ou non");
                check((read(transfer_register) & sector_errors) == 0, "sans erreur");
                std::vector<std::uint8_t> bytes(sector_size);
                drive.read(sector_buffer, bytes);
                check((read(status_register) & data_request) == 0, "le secteur est pris");
                data.insert(data.end(), bytes.begin(), bytes.end());
            }
            for (unsigned sector = 0; sector < 4; ++sector) {
                const auto status = next_interrupt();
                check(status && (*status & data_request) == 0, "secteurs de correction");
                check(((*status & c2_request) != 0) == (sector == 3), "tous là au quatrième");
            }
            std::vector<std::uint8_t> correction(4 * sector_size, std::uint8_t{0xEE});
            drive.read(c2_buffer, correction);
            check(std::ranges::all_of(correction, [](auto byte) { return byte == 0; }), "aucune erreur à corriger");
            check((read(status_register) & c2_request) == 0, "la correction est prise");
        }
        check((read(transfer_register) & running) != 0, "le secteur vide passe encore");
        check(!next_interrupt() && (read(transfer_register) & running) == 0, "puis le transfert s'arrête seul");
        return data;
    }
};

bool holds(const std::vector<std::uint8_t>& data, std::size_t at, const Disk& disk, std::size_t block) {
    const auto expected = disk.block(block);
    return at + expected.size() <= data.size() && std::ranges::equal(expected, std::span{data}.subspan(at, expected.size()));
}

void a_reset_is_visible() {
    Drive drive;
    check(drive.read(status_register) == (disk_present | motor_stopped | head_retracted), "au repos, un disque dedans");
    check((drive.read(status_register) & 0xFFFF) == 0, "la moitié basse nulle dit qu'un lecteur est là");
    drive.command(0x0005);
    drive.write(reset_register, 0x55550000);
    check((drive.read(status_register) & busy) == 0, "il faut la bonne valeur");
    drive.write(reset_register, 0xAAAA0000);
    check(drive.read(status_register) == (disk_present | busy | reset_state | motor_stopped | head_retracted | disk_changed), "remis à zéro");
    drive.advance();
    check((drive.read(status_register) & (busy | command_interrupt)) == 0 && !drive.interrupted(), "prêt, sans interruption");
    check((drive.command(0x0008) & (reset_state | disk_changed)) == reset_state, "le changement de disque s'efface seul");
    check((drive.command(0x0009) & (reset_state | disk_changed)) == 0, "ou avec la remise à zéro");
}

void the_mechanism_obeys() {
    Drive drive;
    check((drive.command(0x0005) & (motor_stopped | head_retracted)) == 0, "en marche");
    check((drive.command(0x000D) & (motor_stopped | head_retracted)) == head_retracted, "en attente");
    check((drive.command(0x0004) & (motor_stopped | head_retracted)) == (motor_stopped | head_retracted), "au repos");
    check((drive.command(0x0001, 0x1123) & (motor_stopped | command_failed)) == 0, "chercher une piste remet le moteur en marche");
    check(drive.read(track_register) == 0x71230000, "face 1, piste 0x123, tête en place");
    drive.command(0x000D);
    check(drive.read(track_register) == 0x11230000, "tête rentrée");

    const auto before = drive.scheduler.now;
    drive.command(0x0001, 0x0123);
    const auto near = drive.scheduler.now - before;
    drive.command(0x0001, 0x0496);
    const auto far = drive.scheduler.now - before - near;
    check(far > near && near > 0, "une piste plus loin prend plus de temps");
    drive.command(0x0004);
    const auto stopped = drive.scheduler.now;
    drive.command(0x0001, 0x0123);
    check(drive.scheduler.now - stopped > 2 * far, "relancer le moteur aussi");

    drive.write(data_register, 0x02000000);
    drive.write(command_register, 0x00010000);
    drive.write(command_register, 0x00770000);
    while ((drive.read(status_register) & busy) != 0) drive.advance();
    check(drive.read(track_register) == 0x62000000 && (drive.read(status_register) & command_failed) == 0, "une commande à la fois");
}

void failures_have_a_cause() {
    Drive drive;
    check((drive.command(0x0001, 0x0497) & command_failed) != 0, "piste hors du disque");
    check(drive.answer(0x000C) == 0x0020 && (drive.read(status_register) & command_failed) == 0, "argument invalide, dit une fois");
    check((drive.command(0x0001, 0x2000) & command_failed) != 0, "troisième face");
    check((drive.command(0x0077) & command_failed) != 0 && drive.answer(0x000C) == 0x0010, "commande inconnue");
    drive.command(0x0077);
    check((drive.command(0x0001, 0) & command_failed) == 0 && drive.answer(0x000C) == 0, "une commande réussie efface l'échec");
}

void drives_say_what_they_are() {
    Drive retail;
    check(retail.read(identity_register) == 0x00030000 && retail.answer(0x000A) == 0x0114 && retail.answer(0x000A, 1) == 0x5300, "lecteur du commerce");
    Drive development{development_disk};
    check(development.read(identity_register) == 0x00040000 && development.answer(0x000A) == 0x1114, "lecteur de développement");
    check(retail.answer(0x001C, 0x1234) == 0x1200 && retail.answer(0x001D, 0x1234) == 0 && retail.answer(0x001B) == 1, "réglages d'usine");
}

void the_clock_is_set_and_read() {
    Drive drive;
    drive.clock.set(*to_seconds({.year = 1999, .month = 12, .day = 1, .hour = 13, .minute = 5, .second = 6}));
    check(drive.answer(0x0014) == 0x0506 && drive.answer(0x0013) == 0x0113 && drive.answer(0x0012) == 0x9912, "à l'heure du joueur");
    drive.command(0x000F, 0x0002);
    drive.command(0x0010, 0x2923);
    check(drive.answer(0x0012) == 0x9912, "rien ne change avant les secondes");
    drive.command(0x0011, 0x5958);
    check(drive.answer(0x0014) == 0x5958 && drive.answer(0x0013) == 0x2923 && drive.answer(0x0012) == 0x0002, "le 29 février 2000");
    drive.scheduler.now += 2 * cpu_frequency;
    check(drive.answer(0x0013) == 0x2923, "l'heure lue reste figée");
    check(drive.answer(0x0014) == 0x0000 && drive.answer(0x0013) == 0x0100 && drive.answer(0x0012) == 0x0003, "puis passe au mois suivant");
    drive.command(0x000F, 0x0013);
    drive.command(0x0011, 0x0000);
    drive.command(0x0014);
    check(drive.answer(0x0012) == 0x0003, "une date impossible est ignorée");
    drive.command(0x000F, 0x9501);
    drive.command(0x0011, 0x0000);
    drive.command(0x0014);
    check(drive.answer(0x0012) == 0x9501, "jusqu'en 2095");
}

void tracks_are_read() {
    Drive drive;
    drive.command(0x0001, 0x0000);
    check(holds(drive.read_track(0, 232, 1), 0, *drive.disk, 0), "premier bloc de la première piste");
    check(holds(drive.read_track(second_block, 232, 1), 0, *drive.disk, 1), "second bloc");
    // Bloc 24, celui du programme : treizième piste saine, celle de rang 18.
    drive.command(0x0001, 18);
    const auto both = drive.read_track(two_blocks, 232, 2);
    check(holds(both, 0, *drive.disk, 24) && holds(both, 232 * 85, *drive.disk, 25), "deux blocs à la suite");
    const auto wrapped = drive.read_track(two_blocks | second_block, 232, 2);
    check(holds(wrapped, 0, *drive.disk, 25) && holds(wrapped, 232 * 85, *drive.disk, 24), "du second au premier");
    drive.command(0x0001, 0x1000 | (158 + 157));
    check(holds(drive.read_track(second_block, 208, 1), 0, *drive.disk, 858), "face 1");
}

void a_transfer_takes_its_time() {
    Drive drive;
    drive.command(0x0001, 18);
    drive.transfer(read_mode, 232);
    check(!drive.interrupted(), "le premier secteur se fait attendre");
    drive.next_interrupt();
    const auto first = drive.scheduler.now;
    drive.next_interrupt();
    check(drive.scheduler.now - first > cpu_frequency / 10'000, "les suivants aussi");
    drive.write(transfer_register, read_mode | start);
    // Le jeu ne prend pas acte : le disque attend, et rien n'est perdu.
    std::array<std::uint8_t, 232> bytes{};
    while (!drive.interrupted()) drive.advance();
    for (int i = 0; i < 10; ++i) drive.advance();
    drive.drive.read(sector_buffer, bytes);
    check(std::ranges::equal(bytes, drive.disk->sector(24, 2)), "le secteur est toujours là, et relancer un transfert en cours n'y change rien");
    drive.write(transfer_register, reset_transfer);
    check(!drive.interrupted() && (drive.read(status_register) & data_request) == 0 && !drive.advance(), "un transfert s'abandonne");

    drive.transfer(read_mode | masked, 232);
    while ((drive.read(status_register) & transfer_interrupt) == 0) {
        check(!drive.interrupted(), "interruption masquée");
        drive.advance();
    }
    drive.write(reset_register, 0xAAAA0000);
    check(drive.advance() && !drive.advance() && (drive.read(transfer_register) & running) == 0, "remettre le lecteur à zéro l'arrête");
}

void the_disk_turns() {
    Drive drive;
    drive.command(0x0001, 0x0000);
    const auto first_sector = [&](std::uint32_t half, unsigned expected) {
        drive.transfer(read_mode | half, 232);
        drive.next_interrupt();
        check(drive.read(sector_register) >> 24U == expected, "numéro du secteur suivant sur la piste");
        drive.write(transfer_register, reset_transfer);
        return drive.scheduler.now;
    };
    constexpr Cycles turn = 180 * BufferManager::sector_time;
    const auto once = first_sector(0, 1);
    drive.scheduler.now += 1'234'567;
    check((first_sector(0, 1) - once) % turn == 0, "un secteur passe une fois par tour");
    check((first_sector(second_block, 91) - once) % turn == turn / 2, "le second bloc un demi-tour plus loin");
}

void unreadable_sectors_are_reported() {
    Drive drive;
    const auto failing = [&](std::uint32_t track, std::uint32_t half, std::size_t size) {
        drive.command(0x0001, track);
        drive.transfer(read_mode | half, size);
        const auto status = drive.next_interrupt();
        const bool fails = status && (*status & data_request) != 0 && (drive.read(transfer_register) & sector_errors) == sector_errors;
        drive.write(transfer_register, reset_transfer);
        return fails;
    };
    check(!failing(0, 0, 232), "bloc 0");
    check(failing(2, 0, 232) && failing(2, second_block, 232), "blocs 2 et 3, illisibles sur un disque du commerce");
    check(failing(1, 0, 232), "piste défectueuse");
    check(failing(0, 0, 192), "secteurs d'une autre taille");
    check(!failing(0, 0, 232), "l'erreur ne reste pas");
}

void tracks_are_written() {
    Drive drive;
    const auto place = [&](std::size_t block) {
        for (std::uint32_t head = 0; head < 2; ++head)
            for (std::uint32_t track = 0; track < 1175; ++track)
                for (std::uint32_t half = 0; half < 2; ++half)
                    if (drive.disk->geometry().block_at(head, track, half) == block) return std::pair{(head << 12U) | track, half * second_block};
        throw std::runtime_error("bloc sans place");
    };
    const auto [track, half] = place(first_written_block);
    check((drive.command(0x0002, track) & write_protected) == 0, "partie à écrire");
    drive.transfer(half | two_blocks, 192);
    for (unsigned sector = 0; sector < 170; ++sector) {
        const auto status = drive.next_interrupt();
        check(status && (*status & data_request) != 0, "le lecteur demande un secteur");
        for (int i = 0; i < 3; ++i) drive.advance(); // le jeu tarde
        check(!drive.interrupted(), "il l'attend");
        drive.drive.write(sector_buffer, std::vector<std::uint8_t>(192, static_cast<std::uint8_t>(sector + 1)));
    }
    const auto last = drive.next_interrupt();
    check(last && (*last & data_request) == 0, "une dernière annonce, sans demande");
    check(!drive.next_interrupt() && (drive.read(transfer_register) & running) == 0, "puis l'arrêt");
    const std::size_t other = first_written_block ^ 1U;
    for (unsigned sector = 0; sector < 85; ++sector) {
        check(drive.disk->sector(first_written_block, sector)[191] == sector + 1, "premier bloc écrit");
        check(drive.disk->sector(other, sector)[0] == static_cast<std::uint8_t>(sector + 86), "puis l'autre bloc de la piste");
    }
    check(drive.disk->sector(first_written_block + 2, 0)[0] == disk_byte(first_written_block + 2, 0), "et rien d'autre");
    const auto change = drive.disk->take_change();
    check(change && change->offset == 0 && change->length == 2 * 85 * 192, "l'hôte sait quoi garder");
}

void the_program_area_is_protected() {
    const auto try_to_write = [](Drive& drive, std::uint32_t track) {
        const auto status = drive.command(0x0002, track);
        drive.transfer(0, 192);
        drive.next_interrupt();
        drive.drive.write(sector_buffer, std::vector<std::uint8_t>(192, std::uint8_t{0x77}));
        drive.next_interrupt();
        drive.write(transfer_register, reset_transfer);
        return status;
    };
    Drive drive;
    check((try_to_write(drive, 18) & write_protected) != 0 && drive.disk->sector(24, 0)[0] != 0x77, "partie figée");
    // Piste 465, la première de la zone 3 : à écrire sur un disque de type 0,
    // figée au-delà. Son premier bloc est le 1443.
    drive.command(0x000B, 0x0001);
    check((try_to_write(drive, 465) & write_protected) != 0, "le type déclaré décide");
    check((drive.command(0x0008) & write_protected) == 0, "le refus ne vaut que pour cette commande");
    drive.command(0x000B, 0x0008);
    check((try_to_write(drive, 465) & write_protected) != 0, "un type inconnu ne permet rien");
    drive.command(0x000B, 0x0000);
    check((try_to_write(drive, 465) & write_protected) == 0 && drive.disk->sector(first_written_block + 1, 0)[0] == 0x77, "zone 3 d'un type 0");
    drive.command(0x0001, 465);
    drive.transfer(0, 192);
    drive.next_interrupt();
    drive.drive.write(sector_buffer, std::vector<std::uint8_t>(192, std::uint8_t{0x11}));
    drive.next_interrupt();
    check(drive.disk->sector(first_written_block + 1, 0)[0] == 0x77, "pas d'écriture là où la tête est venue lire");

    Drive development{development_disk};
    check((try_to_write(development, 18) & write_protected) == 0, "un lecteur de développement écrit partout");
}

} // namespace

// La console et son lecteur.
namespace {

struct Console {
    explicit Console(MachineOptions options, std::shared_ptr<const Rom> rom = nullptr) : machine{std::move(rom), std::move(options)} {}
    Machine machine;
    std::uint32_t word(std::uint32_t address) { return machine.bus().read<std::uint32_t>(address); }
    void write(std::uint32_t address, std::uint32_t value) {
        machine.bus().write<std::uint32_t>(address, value);
        machine.bus().write<std::uint32_t>(0x04600010, 3); // laisse le bus libre aussitôt
    }
    void copy(std::uint32_t direction, std::uint32_t address, std::uint32_t length) {
        write(0x04600000, 0x100000);
        write(0x04600004, address);
        write(0x04600008 + direction, length - 1);
    }
};

// Un programme qui range 0x1234 à 0x80200000, puis lit STATUS à côté.
std::vector<std::uint32_t> marker_program() {
    return {mips::lui(8, 0x8020), mips::ori(9, 0, 0x1234), mips::sw(9, 8, 0), mips::lui(10, 0xA500), mips::lw(11, 10, 0x508), mips::sw(11, 8, 4)};
}

void a_disk_starts_alone() {
    Console console{{.disk = std::make_shared<Disk>(build_disk(japanese_disk, marker_program()))}};
    auto& ram = console.machine.rdram();
    check(console.machine.cpu().program_counter() == 0xFFFFFFFF80000400ULL, "au début du programme");
    check(ram.read<std::uint32_t>(0x1A0) == 0x4452544A, "l'identité du disque");
    check(ram.read<std::uint8_t>(0x10) == 0xE8 && ram.read<std::uint8_t>(0x90) == 0x48 && ram.read<std::uint8_t>(0x110) == 0xD3 && ram.read<std::uint8_t>(0x190) == 0x16,
          "sa région");
    check(ram.read<std::uint32_t>(0x300) == 1 && ram.read<std::uint32_t>(0x304) == 1 && ram.read<std::uint32_t>(0x308) == 0xA6000000 &&
              ram.read<std::uint32_t>(0x318) == Rdram::expanded_size,
          "ce que le système du jeu attend");
    check(ram.read<std::uint8_t>(0x400 + 232 * 85 + 9) == disk_byte(25, 9), "le deuxième bloc suit le premier");
    check(ram.read<std::uint8_t>(0x400 + 2 * 232 * 85 + 9) == 0, "et le troisième n'est pas chargé");
    check(console.machine.run_to_entry_point(), "déjà à la première instruction");
    console.machine.run_field();
    check(ram.read<std::uint32_t>(0x200000) == 0x1234, "le programme tourne");
    check((ram.read<std::uint32_t>(0x200004) & 0xFFFF) == 0 && (ram.read<std::uint32_t>(0x200004) & disk_present) != 0, "et trouve le lecteur");
    check(console.word(0x10000000) == 0x00000002, "aucune cartouche ne répond");
    expect_failure<ravenemu::RomLoadError>([] { Machine{nullptr, {}}; }, "ni cartouche ni disque");
}

void the_drive_memory_starts_the_disk() {
    // Une mémoire de lecteur de test : elle range la graine du circuit et l'origine.
    auto image = std::vector<std::uint8_t>(0x100000);
    const auto blank = blank_firmware(DiskRegion::japan);
    std::copy_n(blank->bytes().begin(), image.size(), image.begin());
    std::size_t at = 0x40;
    for (const auto word : {mips::lui(8, 0xA020), mips::sw(22, 8, 0), mips::sw(19, 8, 4), mips::beq(0, 0, -1), mips::nop}) {
        put32(image, at, word);
        at += 4;
    }
    const auto firmware = std::make_shared<const Rom>(image);
    const auto disk = std::make_shared<Disk>(build_disk());
    Console console{{.disk = disk, .disk_firmware = firmware}};
    console.machine.run_field();
    check(console.machine.rdram().read<std::uint32_t>(0x200000) == 0xDD && console.machine.rdram().read<std::uint32_t>(0x200004) == 1, "son programme démarre");
    check(!console.machine.run_to_entry_point(), "le début du jeu n'est pas connu");

    // Elle ne va pas avec un disque américain : la mémoire vide la remplace.
    const auto american_copy = std::make_shared<Disk>(build_disk(american_disk));
    Console american{{.disk = american_copy, .disk_firmware = firmware}};
    check(american.machine.run_to_entry_point(), "démarrage direct");
    check(american.word(0x0609FF00) >> 24U == 0x04 && american.word(0x06001010) == 0x2129FFF8, "une mémoire de la bonne région");
    check(console.word(0x0609FF00) >> 24U == 0xC3, "japonaise");
    image[0x9FF00] = 0x04;
    Console matching{{.disk = american_copy, .disk_firmware = std::make_shared<const Rom>(image)}};
    matching.machine.run_field();
    check(matching.machine.rdram().read<std::uint32_t>(0x200000) == 0xDE, "l'américaine a une autre graine");
}

void a_cartridge_comes_first() {
    const auto rom = std::make_shared<const Rom>(build_rom({mips::lui(8, 0xA020), mips::sw(22, 8, 0)}));
    Console alone{{}, rom};
    check((alone.word(status_register) & 0xFFFF) != 0, "sans lecteur, rien ne répond");
    check(alone.word(0x06001010) == 0x10101012, "ni sa mémoire");
    Console console{{.disk = std::make_shared<Disk>(build_disk())}, rom};
    console.machine.run_field();
    check(console.machine.rdram().read<std::uint32_t>(0x200000) == 0x3F, "la console démarre sur la cartouche");
    check((console.word(status_register) & 0xFFFF) == 0, "et voit le lecteur");
}

// Par le bus : commande, interruption, DMA.
void a_game_reads_through_the_bus() {
    Console console{{.disk = std::make_shared<Disk>(build_disk())}};
    auto& machine = console.machine;
    const auto wait = [&] {
        for (int field = 0; field < 60; ++field) {
            if ((machine.cpu().system().read(13) & 0x800U) != 0) return true;
            machine.run_field();
        }
        return false;
    };
    console.write(data_register, 18U << 16U);
    console.write(command_register, 0x00010001);
    check(wait() && (console.word(status_register) & command_interrupt) != 0, "la commande interrompt le processeur");
    console.write(transfer_register, clear_command_interrupt);
    check((machine.cpu().system().read(13) & 0x800U) == 0, "jusqu'à ce qu'il en prenne acte");
    console.write(sector_byte_register, 231U << 16U);
    console.write(transfer_register, read_mode | start);
    check(wait() && (console.word(status_register) & data_request) != 0, "le secteur aussi");
    check((machine.cpu().system().read(13) & 0x800U) == 0, "lire STATUS en prend acte");
    console.copy(4, sector_buffer, 232);
    check(machine.rdram().read<std::uint8_t>(0x100000 + 231) == disk_byte(24, 231), "copié en mémoire");
    check((console.word(status_register) & data_request) == 0, "la demande est servie");
    // Le programme du séquenceur se relit.
    machine.rdram().write<std::uint32_t>(0x100000, 0xCAFE1234);
    console.copy(0, 0x05000580, 64);
    check(console.word(0x05000580) == 0xCAFE1234, "mémoire du séquenceur");
}

void states_resume_a_transfer() {
    const auto disk = std::make_shared<Disk>(build_disk());
    Console console{{.disk = disk}};
    console.write(data_register, 18U << 16U);
    console.write(command_register, 0x00010001);
    for (int field = 0; field < 40; ++field) console.machine.run_field();
    console.write(transfer_register, clear_command_interrupt);
    console.write(sector_byte_register, 231U << 16U);
    console.write(transfer_register, read_mode | start);
    const auto state = console.machine.save_state();
    Console other{{.disk = disk}};
    other.machine.load_state(state);
    check(other.machine.save_state() == state, "l'état se relit");
    for (auto* each : {&console, &other}) {
        for (int field = 0; field < 4; ++field) each->machine.run_field();
        check((each->word(status_register) & data_request) != 0, "le transfert continue");
        each->copy(4, sector_buffer, 232);
        check(each->machine.rdram().read<std::uint8_t>(0x100000 + 231) == disk_byte(24, 231), "au même endroit");
    }
    check(console.machine.save_state() == other.machine.save_state(), "les deux consoles restent d'accord");

    auto american = std::make_shared<Disk>(build_disk(american_disk));
    expect_failure<ravenemu::SaveStateError>([&] { Console{{.disk = american}}.machine.load_state(state); }, "un autre disque");
    const auto rom = std::make_shared<const Rom>(build_rom());
    const auto without = Console{{}, rom}.machine.save_state();
    expect_failure<ravenemu::SaveStateError>([&] { Console{{.disk = disk}, rom}.machine.load_state(without); }, "un état sans lecteur");
}

} // namespace

int main() {
    try {
        a_reset_is_visible();
        the_mechanism_obeys();
        failures_have_a_cause();
        drives_say_what_they_are();
        the_clock_is_set_and_read();
        tracks_are_read();
        a_transfer_takes_its_time();
        the_disk_turns();
        unreadable_sectors_are_reported();
        tracks_are_written();
        the_program_area_is_protected();
        a_disk_starts_alone();
        the_drive_memory_starts_the_disk();
        a_cartridge_comes_first();
        a_game_reads_through_the_bus();
        states_resume_a_transfer();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Lecteur 64DD : tous les tests passent\n";
    return 0;
}
