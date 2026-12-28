#include "machine/console.hpp"

#include "machine/object_archive.hpp"
#include "services/accessory_service.hpp"
#include "services/applet_service.hpp"
#include "services/backlight_service.hpp"
#include "services/camera_service.hpp"
#include "services/direct_sound_service.hpp"
#include "services/file_service.hpp"
#include "services/graphics_service.hpp"
#include "services/http_service.hpp"
#include "services/infrared_service.hpp"
#include "services/input_service.hpp"
#include "services/local_wireless_service.hpp"
#include "services/microphone_service.hpp"
#include "services/module_service.hpp"
#include "services/nfc_service.hpp"
#include "services/secure_connection_service.hpp"
#include "services/security_service.hpp"
#include "services/socket_service.hpp"
#include "services/sound_service.hpp"
#include "services/street_pass_service.hpp"
#include "services/video_conversion_service.hpp"

#include <algorithm>
#include <utility>

// États instantanés : tout ce que la console contient entre deux images, sauf ce qui
// vient du programme et de l'hôte.
namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t magic = 0x5256'4e53;  // « RVNS », comme les autres cœurs
constexpr std::uint32_t format_version = 2;
constexpr std::uint8_t console_number = 5;

// Services qui gardent quelque chose ; les autres répondent toujours la même chose.
template <class... Stateful>
struct ServiceList {
    template <class Archive>
    static void serialize(Archive& archive, Service& service) {
        static_cast<void>((serialize_as<Stateful>(archive, service) || ...));
    }

private:
    template <class T, class Archive>
    static bool serialize_as(Archive& archive, Service& service) {
        auto* exact = dynamic_cast<T*>(&service);
        if (exact != nullptr) archive(*exact);
        return exact != nullptr;
    }
};
using StatefulServices =
    ServiceList<AppletService, GraphicsService, InputService, FileService, SoundService, DirectSoundService, MicrophoneService,
                VideoConversionService, InfraredService, HttpService, SecureConnectionService, SocketService, LocalWirelessService,
                NfcService, SecurityService, BacklightService, CameraService, ModuleService, StreetPassService, AccessoryService>;

} // namespace

// Le temps se déduit du nombre d'images passées : celui du son, et ce qui en attend.
template <class Archive>
void Console::serialize_time(Archive& archive) {
    constexpr std::uint64_t longest_game = 1ULL << 40U;
    auto frames = next_frame_ / cycles_per_frame - 1U;
    archive(frames);
    archive.require(frames <= longest_game);
    const auto now = frames * cycles_per_frame;
    const auto sound_frames = now / SoundProcessor::cycles_per_frame;
    next_frame_ = now + cycles_per_frame;
    next_sound_frame_ = (sound_frames + 1U) * SoundProcessor::cycles_per_frame;
    if constexpr (Archive::loading)
        waiting_sound_.assign(static_cast<std::size_t>((sound_frames + 1U) * samples_per_sound_frame - now / SoundProcessor::cycles_per_sample), {});
    for (auto& sample : waiting_sound_) archive(sample);
}

template <class Archive>
void Console::serialize(Archive& archive) {
    for (const auto& service : all_services_) archive.known(service);
    serialize_time(archive);
    archive(kernel_, *storage_);
    for (const auto& service : all_services_) StatefulServices::serialize(archive, *service);
    archive(video_, graphics_processor_, sound_processor_, direct_mixer_);
    archive.contents();
    kernel_.serialize_owners(archive);
}

std::vector<std::uint8_t> Console::save_state() {
    detail::BinaryWriter out{fcram_size / 2U};
    out.u32(magic);
    out.u32(format_version);
    out.u8(console_number);
    out.raw(fingerprint_);
    StateWriter archive{out};
    serialize(archive);
    archive(memory_);
    return std::move(out).take();
}

void Console::load_state(std::span<const std::uint8_t> bytes) {
    detail::BinaryReader in{bytes};
    if (in.u32() != magic || in.u32() != format_version || in.u8() != console_number)
        throw SaveStateError("Cet état instantané n'est pas de cette version de RavenCore");
    auto fingerprint = fingerprint_;
    in.raw(fingerprint);
    if (fingerprint != fingerprint_) throw SaveStateError("Cet état instantané est celui d'un autre jeu");

    StateReader archive{in, romfs_};
    serialize(archive);
    archive.require(kernel_.now() - (next_frame_ - cycles_per_frame) < cycles_per_frame);
    archive.each<Mutex>([&archive](const Mutex& mutex) { archive.require((mutex.owner != nullptr) == (mutex.count != 0)); });
    std::size_t unfinished = 0;
    archive.each<Thread>([&unfinished](const Thread& thread) { unfinished += thread.status != Thread::Status::finished ? 1U : 0U; });
    archive.require(unfinished == kernel_.thread_count());
    archive.each<FileTree>([&archive](FileTree& tree) { archive.require(tree.restore()); });
    archive.each<StoredFile>([&archive](const StoredFile& file) { archive.require(file.valid()); });
    // Un dossier ôté de l'arborescence n'a plus rien.
    archive.each<FileNode>([&archive](const FileNode& node) { archive.require(!node.removed || node.entries.empty()); });
    archive(memory_);
    archive.require(in.exhausted());
    archive.finish();
}

} // namespace ravenemu::n3ds
