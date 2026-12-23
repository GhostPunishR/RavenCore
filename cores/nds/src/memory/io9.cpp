#include "memory/bus9.hpp"
#include "memory/gba_slot.hpp"
#include "memory/io_access.hpp"

#include <utility>

// Registres d'E/S de l'ARM9 déjà modélisés (GBATEK, « DS I/O Maps ») ; les
// autres se lisent à 0 et ignorent les écritures.
namespace ravenemu::nds {

namespace {

// VRAM vue par l'ARM9 : fonds et objets des moteurs A et B, puis LCDC.
std::pair<Vram::Area, std::uint32_t> vram_area(std::uint32_t address) noexcept {
    switch ((address >> 21U) & 7U) {
    case 0: return {Vram::bg_a, address & 0x7ffffU};
    case 1: return {Vram::bg_b, address & 0x1ffffU};
    case 2: return {Vram::obj_a, address & 0x3ffffU};
    case 3: return {Vram::obj_b, address & 0x1ffffU};
    default: return {Vram::lcdc, address & 0xfffffU};
    }
}

std::uint32_t vram_read(const Vram& vram, std::uint32_t address, unsigned width) noexcept {
    const auto [area, offset] = vram_area(address);
    return vram.read(area, offset, width);
}

// 0x04000240 + index : VRAMCNT_A à G, puis H et I après WRAMCNT (0x04000247).
constexpr unsigned vram_bank(unsigned index) noexcept { return index < 7 ? index : index - 1; }

} // namespace

std::uint32_t Bus9::other_read(std::uint32_t address, unsigned width, Region region) {
    switch (region) {
    case Region::io: return io_extract(io_word(address & ~3U), address, width);
    case Region::gba_rom:
    case Region::gba_ram: return empty_gba_slot(address, width, region, !hw_.gba_slot_arm7());
    case Region::vram: return vram_read(hw_.vram, address, width);
    default: return 0;  // WRAM absente, zones vides
    }
}

std::uint32_t Bus9::io_word(std::uint32_t address) {
    auto& hw = hw_;
    const auto now = hw.arm9_time();
    if (address == 0x0410'0000U) return hw.ipc.receive(0);
    if (address == 0x0410'0010U) return hw.card_arm7() ? 0U : hw.card.read_data(now, hw.scheduler, hw.irq9);
    if (address >= 0x0400'1000U && address < 0x0400'1070U) return hw.engine_b.read(address & 0xfffU);
    if (address >= 0x0400'1000U) return 0;
    const auto offset = address & 0xfffU;
    if (offset >= 0x100 && offset < 0x110) return hw.timers9.read(offset - 0x100, now);
    if (offset >= 0x0b0 && offset < 0x0e0) return dma_register(hw.dma9, offset);
    if (offset >= 0x0e0 && offset < 0x0f0) return hw.dma_fill[(offset - 0x0e0) / 4];
    if (offset >= 0x280 && offset < 0x2b0) return hw.divider.read(offset, now);
    if (offset >= 0x2b0 && offset < 0x2c0) return hw.square_root.read(offset, now);
    if (offset >= 0x1a0 && offset < 0x1c0) return hw.card_arm7() ? 0U : hw.card.read(offset - 0x1a0, now);
    if (offset == 0x068) return 0;  // DISP_MMEM_FIFO : en écriture seule
    if (offset == 0x064) return hw.display_capture.control();
    if (offset == 0x060) {  // DISP3DCNT : bit 13, RAM des polygones pleine
        return (hw.engine_a.read(offset) & ~0x2000U) | (hw.geometry.overflow() ? 0x2000U : 0U);
    }
    if (offset >= 0x400 && offset < 0x6a4) return hw.geometry.read(offset - 0x400, now);
    if (offset == 0x320) return 46;  // RDLINES_COUNT : jamais à court ; les autres registres du rendu se lisent 0
    if (offset != 0x004 && offset < 0x070) return hw.engine_a.read(offset);
    switch (offset) {
    case 0x004: return hw.lcd.read(0);
    case 0x130: return hw.keys | (hw.key_control[0] << 16U);
    case 0x180: return hw.ipc.read_sync(0);
    case 0x184: return hw.ipc.read_control(0);
    case 0x204: return hw.external_memory[0];
    case 0x208:
    case 0x210:
    case 0x214: return hw.irq9.read(offset);
    case 0x240:
    case 0x244:
    case 0x248: {
        std::uint32_t word = 0;
        for (unsigned byte = 0; byte < 4; ++byte) {
            const auto index = offset - 0x240 + byte;
            const auto value = index == 7 ? hw.memory.wram_control : (index < 10 ? hw.vram.control(vram_bank(index)) : 0U);
            word |= std::uint32_t{value} << (8U * byte);
        }
        return word;
    }
    case 0x300: return hw.post_boot[0];
    case 0x304: return hw.power_control9;
    default: return 0;
    }
}

void Bus9::vram_write(std::uint32_t address, std::uint32_t value, unsigned width) {
    const auto [area, offset] = vram_area(address);
    if (area != Vram::lcdc) hw_.line_thread.finish();  // aucune ligne confiée ne lit une banque au LCDC
    hw_.vram.write(area, offset, value, width);
}

void Bus9::io_write(std::uint32_t address, std::uint32_t value, unsigned width) {
    io_write_word(address & ~3U, io_shift(address, value), io_mask(address, width));
}

// Moteur de géométrie, `offset` depuis 0x04000400. Le CPU attend qu'une place
// se libère dans le FIFO plein (2 cycles de l'ARM9 par cycle système).
void Bus9::write_geometry(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) {
    const auto now = hw_.arm9_time();
    const auto resume = hw_.geometry.write(offset, value, mask, now);
    hw_.arm9_cycles += (resume - now) * 2;
    // Pendant la DMA de géométrie, seule l'IRQ compte : le rendez-vous est pris
    // à la fin (feed_geometry).
    if (feeding_geometry_) hw_.request_geometry_irq();
    else hw_.geometry_changed();
}

void Bus9::io_write_word(std::uint32_t address, std::uint32_t value, std::uint32_t mask) {
    auto& hw = hw_;
    const auto now = hw.arm9_time();
    if (address >= 0x0400'1000U && address < 0x0400'1070U) return hw.engine_b.write(address & 0xfffU, value, mask);
    if (address >= 0x0400'1000U) return;
    const auto offset = address & 0xfffU;
    // DISP_MMEM_FIFO, en mots de 32 bits ; une écriture plus étroite pousse
    // un mot complété de zéros.
    if (offset == 0x068) return hw.main_memory_display.push(value & mask);
    if (offset == 0x064) return hw.display_capture.write(value, mask);
    if (offset == 0x060 && (value & mask & 0x2000U) != 0) hw.geometry.acknowledge_overflow();  // écrire 1 l'acquitte
    if (offset != 0x004 && offset < 0x070) return hw.engine_a.write(offset, value, mask);
    if (offset >= 0x100 && offset < 0x110) return hw.timers9.write(offset - 0x100, value, mask, now);
    if (offset >= 0x320 && offset < 0x3c0) return hw.render_registers.write(offset - 0x320, value, mask);
    if (offset >= 0x400 && offset < 0x6a4) return write_geometry(offset - 0x400, value, mask);
    if (offset >= 0x0b0 && offset < 0x0e0) {
        const auto index = (offset - 0x0b0) / 12;
        const auto was_enabled = hw.dma9[index].enabled();
        if (!was_enabled) hw.main_memory_display.disarm(index);  // attend l'image suivante
        if (write_dma_register(hw.dma9, offset, value, mask, true)) run_dma(*this, hw.dma9[index], index, true, hw.irq9);
        if (!was_enabled && hw.dma9[index].enabled() && dma_timing(hw.dma9[index].control, true, index) == DmaTiming::geometry_fifo)
            feed_geometry();
        return;
    }
    if (offset >= 0x0e0 && offset < 0x0f0) {
        auto& fill = hw.dma_fill[(offset - 0x0e0) / 4];
        fill = merge(fill, value, mask);
        return;
    }
    if (offset >= 0x280 && offset < 0x2b0) return hw.divider.write(offset, value, mask, now);
    if (offset >= 0x2b0 && offset < 0x2c0) return hw.square_root.write(offset, value, mask, now);
    if (offset >= 0x1a0 && offset < 0x1c0) {
        if (!hw.card_arm7()) hw.card.write(offset - 0x1a0, value, mask, now, hw.scheduler, instruction());
        return;
    }
    switch (offset) {
    case 0x004: hw.lcd.write(0, value, mask); break;
    case 0x130:
        hw.key_control[0] = merge(hw.key_control[0], value >> 16U, mask >> 16U) & 0xc3ffU;
        hw.keypad_changed(1);
        break;
    case 0x180: hw.ipc.write_sync(0, value, mask); break;
    case 0x184: hw.ipc.write_control(0, value, mask); break;
    case 0x188: hw.ipc.send(0, value); break;
    case 0x204: hw.external_memory[0] = merge(hw.external_memory[0], value, mask & 0xe8ffU); break;
    case 0x208:
    case 0x210:
    case 0x214:
        hw.irq9.write(offset, value, mask);
        hw.geometry_changed();  // l'IRQ 21 reste levée tant que sa condition tient
        break;
    case 0x240:
    case 0x244:
    case 0x248:
        for (unsigned byte = 0; byte < 4; ++byte) {
            if (((mask >> (8U * byte)) & 0xffU) == 0) continue;
            const auto index = offset - 0x240 + byte;
            const auto data = static_cast<std::uint8_t>(value >> (8U * byte));
            if (index == 7) {
                hw.memory.wram_control = data & 3U;
                hw.wram_moved = true;  // le code de l'ARM7 peut s'y trouver
                code_.close();
            } else if (index < 10) {
                hw.line_thread.finish();    // les lignes confiées
                hw.render_thread.finish();  // les textures du rendu en cours
                hw.vram.set_control(vram_bank(index), data);
            }
        }
        break;
    case 0x300: hw.post_boot[0] = merge(hw.post_boot[0], value, mask & 3U); break;
    case 0x304: hw.power_control9 = merge(hw.power_control9, value, mask & 0x820fU); break;
    default: break;
    }
}

} // namespace ravenemu::nds
