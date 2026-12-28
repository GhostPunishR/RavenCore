#include "services/graphics_service.hpp"

#include "ppu/image_transfer.hpp"
#include "ppu/memory_fill.hpp"
#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

// Disposition de la mémoire partagée d'après libctru (gspgpu.c), pour le premier
// et seul programme inscrit.
constexpr std::uint32_t interrupt_queue = 0;        // position, nombre, erreur, puis les numéros
constexpr std::uint32_t interrupt_numbers = 0x0c;
constexpr std::uint32_t interrupt_capacity = 0x34;
constexpr std::uint32_t buffer_requests = 0x200;    // un bloc de 0x40 par écran
constexpr std::uint32_t command_queue = 0x800;      // position, nombre, puis quinze commandes à 0x20
constexpr std::uint32_t command_capacity = 15;
constexpr std::uint32_t command_bytes = 0x20;

constexpr std::uint32_t largest_register_access = 0x80;
constexpr auto bad_address = result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::gsp, 513);

} // namespace

GraphicsService::GraphicsService(Kernel& kernel, VideoRegisters& registers, GraphicsProcessor& processor)
    : kernel_(kernel), registers_(registers), processor_(processor) {
    shared_->pages = {kernel.memory.allocate_system(page_size)};
}

void GraphicsService::handle(Request& request) {
    switch (request.command()) {
    case 0x01: return write_registers(request, false);  // WriteHWRegs
    case 0x02: return write_registers(request, true);   // WriteHWRegsWithMask
    case 0x03: return repeat_register(request);         // WriteHWRegRepeat
    case 0x04: return read_registers(request);          // ReadHWRegs
    case 0x05: {                                        // SetBufferSwap
        const Buffer buffer{request.word(2), request.word(3), request.word(4),
                            request.word(5), request.word(6), request.word(7)};
        set_buffer(request.word(1) == 0 ? Screen::top : Screen::bottom, buffer);
        return request.reply(result::success);
    }
    case 0x08:  // FlushDataCache : la mémoire émulée n'a pas de cache
    case 0x09:  // InvalidateDataCache
    case 0x16:  // AcquireRight : le programme est seul
    case 0x17:  // ReleaseRight
    case 0x19:  // SaveVramSysArea
    case 0x1a:  // RestoreVramSysArea
    case 0x1b:  // ResetGpuCore
    case 0x1c:  // SetLedForceOff
    case 0x1e:  // SetInternalPriorities
    case 0x1f:  // StoreDataCache
        return request.reply(result::success);
    case 0x0b: {  // SetLcdForceBlack
        const auto forced = (request.word(1) & 1U) != 0 ? display_register::forced : 0U;
        for (const auto screen : {Screen::top, Screen::bottom})
            registers_.lcd(display_register::forced_color(screen)) = forced;
        return request.reply(result::success);
    }
    case 0x0c:  // TriggerCmdReqQueue
        run_commands();
        return request.reply(result::success);
    case 0x13: {  // RegisterInterruptRelayQueue
        relay_ = request.object<Event>(3);
        if (!relay_) return request.reply(result::invalid_handle);
        // Le premier inscrit doit régler lui-même les registres.
        constexpr auto first_user = result::make(result::Level::success, result::Summary::success, result::Module::gsp, 519);
        request.reply(initialized_ ? result::success : first_user, 2, 2);
        initialized_ = true;
        request.set(2, 0);
        return request.set_handles(3, {shared_});
    }
    case 0x14:  // UnregisterInterruptRelayQueue
        relay_.reset();
        initialized_ = false;
        return request.reply(result::success);
    case 0x10:  // SetAxiConfigQoSMode
    case 0x11:  // SetPerfLogMode : les durées restent nulles
        return request.reply(result::success);
    case 0x12: return request.reply_zeros(14);  // GetPerfLog
    case 0x18: {  // ImportDisplayCaptureInfo : adresses, format et pas des deux écrans
        request.reply(result::success, 9);
        unsigned word = 2;
        for (const auto screen : {Screen::top, Screen::bottom}) {
            const auto value = [&](std::uint32_t field) { return registers_.gpu(display_register::begin(screen) + field); };
            // L'image montrée est l'une des deux que le programme fait alterner.
            const bool second = (value(display_register::select) & 1U) != 0;
            request.set(word++, kernel_.memory.linear_address(value(second ? display_register::left_1 : display_register::left_0)));
            request.set(word++, kernel_.memory.linear_address(value(second ? display_register::right_1 : display_register::right_0)));
            request.set(word++, value(display_register::format));
            request.set(word++, value(display_register::stride));
        }
        return;
    }
    default: return request.unsupported("gsp::Gpu");
    }
}

// --- Registres ---

void GraphicsService::write_registers(Request& request, bool masked) {
    const auto address = VideoRegisters::lcd_begin - 0x20'2000U + request.word(1);
    const auto size = request.word(2);
    if (size > largest_register_access || size % 4U != 0) return request.reply(bad_address);
    const auto values = request.read(request.word(4), size);
    const auto masks = masked ? request.read(request.word(6), size) : std::vector<std::uint8_t>(size, 0xff);
    for (std::uint32_t offset = 0; offset < size; offset += 4U) {
        auto* target = registers_.find(address + offset);
        if (target == nullptr) return request.reply(bad_address);
        const auto mask = little_endian<std::uint32_t>(masks, offset);
        *target = (*target & ~mask) | (little_endian<std::uint32_t>(values, offset) & mask);
    }
    request.reply(result::success);
}

// Les mêmes valeurs, l'une après l'autre dans un seul registre : il garde la dernière.
void GraphicsService::repeat_register(Request& request) {
    const auto size = request.word(2);
    auto* target = registers_.find(VideoRegisters::lcd_begin - 0x20'2000U + request.word(1));
    if (target == nullptr || size > largest_register_access || size % 4U != 0) return request.reply(bad_address);
    if (size != 0) *target = little_endian<std::uint32_t>(request.read(request.word(4), size), size - 4U);
    request.reply(result::success);
}

void GraphicsService::read_registers(Request& request) {
    const auto address = VideoRegisters::lcd_begin - 0x20'2000U + request.word(1);
    const auto size = request.word(2);
    if (size > largest_register_access || size % 4U != 0) return request.reply(bad_address);
    std::vector<std::uint8_t> values(size);
    for (std::uint32_t offset = 0; offset < size; offset += 4U) {
        const auto* source = registers_.find(address + offset);
        if (source == nullptr) return request.reply(bad_address);
        std::memcpy(&values[offset], source, 4);
    }
    const auto output = request.reply_buffer(0);
    const auto written = request.write(output, values);
    request.reply(result::success, 1, 2);
    request.set(2, written << 14U | 2U);
    request.set(3, output.address);
}

// --- Tampons d'image ---

void GraphicsService::set_buffer(Screen screen, const Buffer& buffer) {
    namespace reg = display_register;
    const auto begin = reg::begin(screen);
    const bool second = (buffer.active & 1U) != 0;
    const auto left = kernel_.memory.physical_address(buffer.left);
    registers_.gpu(begin + (second ? reg::left_1 : reg::left_0)) = left;
    registers_.gpu(begin + (second ? reg::right_1 : reg::right_0)) =
        buffer.right != 0 ? kernel_.memory.physical_address(buffer.right) : left;
    registers_.gpu(begin + reg::stride) = buffer.stride;
    registers_.gpu(begin + reg::format) = buffer.format;
    registers_.gpu(begin + reg::select) = buffer.select;
}

// Le programme écrit le prochain tampon dans l'une de deux cases, puis lève un
// drapeau ; il est pris au retour du balayage.
void GraphicsService::take_new_buffer(Screen screen) {
    auto* request = shared(buffer_requests + static_cast<std::uint32_t>(screen) * 0x40U, 0x40);
    if (request[1] == 0) return;
    Buffer buffer;
    static_assert(sizeof(Buffer) == 0x18);
    std::memcpy(&buffer, request + 4 + (request[0] & 1U) * 0x1cU, sizeof(Buffer));
    set_buffer(screen, buffer);
    request[1] = 0;
}

void GraphicsService::vertical_blank() {
    take_new_buffer(Screen::top);
    take_new_buffer(Screen::bottom);
    interrupt(Interrupt::top_blank);
    interrupt(Interrupt::bottom_blank);
}

void GraphicsService::interrupt(Interrupt source) {
    if (!relay_) return;
    auto* queue = shared(interrupt_queue, 0x40);
    auto& position = queue[0];
    auto& count = queue[1];
    if (count < interrupt_capacity) {
        queue[interrupt_numbers + (position + count) % interrupt_capacity] = static_cast<std::uint8_t>(source);
        ++count;
    } else queue[2] = 1;  // une interruption perdue
    kernel_.signal(*relay_);
}

// --- Commandes ---

void GraphicsService::run_commands() {
    auto* queue = shared(command_queue, 0x200);
    while (queue[1] != 0) {
        std::array<std::uint32_t, command_size> command{};
        std::memcpy(command.data(), queue + command_bytes * (1U + queue[0] % command_capacity), command_bytes);
        queue[0] = static_cast<std::uint8_t>((queue[0] + 1U) % command_capacity);
        --queue[1];
        run_command(command);
    }
}

void GraphicsService::run_command(std::span<const std::uint32_t, command_size> command) {
    switch (command[0] & 0xffU) {
    case 0: return copy(command[1], command[2], command[3]);
    case 1: return draw(command[1], command[2]);
    case 2:
        fill(command[1], command[2], command[3], command[7] & 0xffffU, Interrupt::fill_0);
        return fill(command[4], command[5], command[6], command[7] >> 16U, Interrupt::fill_1);
    case 3: return transfer(command);
    case 4: return copy_lines(command);
    default: return;  // 5 : vidage de cache, sans effet ici
    }
}

void GraphicsService::copy(std::uint32_t source, std::uint32_t destination, std::uint32_t size) {
    auto& space = kernel_.memory.space();
    if (!space.readable(source, size) || !space.writable(destination, size)) {
        kernel_.log("gsp::Gpu : copie hors de la mémoire du programme");
    } else {
        std::vector<std::uint8_t> bytes(size);
        space.read_bytes(source, bytes);
        space.write_bytes(destination, bytes);
    }
    interrupt(Interrupt::dma);
}

void GraphicsService::draw(std::uint32_t address, std::uint32_t size) {
    if (!processor_.run(kernel_.memory.physical_address(address), size)) kernel_.log("gsp::Gpu : liste de commandes hors de la mémoire");
    interrupt(Interrupt::drawing);
}

void GraphicsService::transfer(std::span<const std::uint32_t, command_size> command) {
    const ImageTransfer request{.source = kernel_.memory.physical_address(command[1]),
                                .destination = kernel_.memory.physical_address(command[2]),
                                .size = command[4],
                                .source_size = command[3],
                                .flags = command[5]};
    if (!transfer_image(kernel_.memory.physical(), request)) kernel_.log("gsp::Gpu : transfert d'image impossible");
    interrupt(Interrupt::transfer);
}

void GraphicsService::copy_lines(std::span<const std::uint32_t, command_size> command) {
    const TextureCopy request{.source = kernel_.memory.physical_address(command[1]),
                              .destination = kernel_.memory.physical_address(command[2]),
                              .size = command[3],
                              .source_line = command[4],
                              .destination_line = command[5]};
    if (!copy_texture(kernel_.memory.physical(), request)) kernel_.log("gsp::Gpu : copie de texture impossible");
    interrupt(Interrupt::transfer);
}

void GraphicsService::fill(std::uint32_t begin, std::uint32_t value, std::uint32_t end, std::uint32_t control, Interrupt done) {
    if (begin == 0) return;
    const auto target = end > begin ? kernel_.memory.physical().range(kernel_.memory.physical_address(begin), end - begin)
                                    : std::span<std::uint8_t>{};
    if (target.empty()) kernel_.log("gsp::Gpu : remplissage hors de la mémoire vidéo");
    fill_memory(target, value, control);
    interrupt(done);
}

} // namespace ravenemu::n3ds
