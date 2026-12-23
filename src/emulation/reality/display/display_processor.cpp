#include "display_processor.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace jumbo64::emulation {

DisplayProcessor::DisplayProcessor(SystemBus& bus, DmemRead dmem_read,
                                   FullSyncCallback full_sync)
    : bus_(bus), dmem_read_(std::move(dmem_read)), full_sync_(std::move(full_sync)) {
    reset();
}

void DisplayProcessor::reset() noexcept {
    registers_.fill(0);
    status_ = 0;
    current_ = 0;
    color_image_address_ = 0;
    color_image_width_ = 320;
    color_image_size_ = 2;
    fill_color_ = 0;
    scissor_x0_ = scissor_y0_ = 0;
    scissor_x1_ = scissor_y1_ = 1024;
    commands_executed_ = 0;
}

std::uint32_t DisplayProcessor::read_register(std::uint8_t index) const noexcept {
    switch (index) {
    case 2: return current_;
    case 3: return status_;
    case 4: return 0; // Clock count is not cycle-accurate yet.
    case 5: return 0; // Command buffer is drained synchronously.
    case 6: return 0; // Pipeline is synchronous in this first implementation.
    case 7: return 0;
    default: return registers_[index & 7u];
    }
}

std::uint8_t DisplayProcessor::read8(std::uint32_t offset) {
    if (offset >= RegisterSize) return 0xFF;
    const auto index = static_cast<std::uint8_t>(offset >> 2);
    const auto lane = offset & 3u;
    return static_cast<std::uint8_t>(read_register(index) >> ((3u - lane) * 8u));
}

void DisplayProcessor::write8(std::uint32_t offset, std::uint8_t value) {
    if (offset >= RegisterSize) return;
    const auto index = static_cast<std::uint8_t>(offset >> 2);
    const auto lane = offset & 3u;
    const auto shift = (3u - lane) * 8u;
    const auto mask = 0xFFu << shift;
    const auto merged = (registers_[index] & ~mask) | (static_cast<std::uint32_t>(value) << shift);
    registers_[index] = merged;
    if (lane == 3u) write_register(index, merged);
}

void DisplayProcessor::write_register(std::uint8_t index, std::uint32_t value) {
    switch (index) {
    case 0: // DP_START
        registers_[0] = value & 0x00FFFFF8u;
        current_ = registers_[0];
        break;
    case 1: // DP_END starts processing through the command FIFO.
        registers_[1] = value & 0x00FFFFF8u;
        process_commands();
        break;
    case 3: { // DP_STATUS write-one command bits.
        auto status = status_;
        if (value & (1u << 0)) status &= ~(1u << 0); // clear XBUS_DMEM
        if (value & (1u << 1)) status |=  (1u << 0); // set XBUS_DMEM
        if (value & (1u << 2)) status &= ~(1u << 1); // clear FREEZE
        if (value & (1u << 3)) status |=  (1u << 1); // set FREEZE
        if (value & (1u << 4)) status &= ~(1u << 2); // clear FLUSH
        if (value & (1u << 5)) status |=  (1u << 2); // set FLUSH
        status_ = status;
        registers_[3] = 0;
        if (value & (1u << 5)) current_ = registers_[1];
        break;
    }
    default: break;
    }
}

std::uint64_t DisplayProcessor::read_command(std::uint32_t address) const {
    if (status_ & (1u << 0)) {
        if (!dmem_read_) return 0;
        const auto a = static_cast<std::uint16_t>(address & 0x0FF8u);
        std::uint64_t value = 0;
        for (unsigned i = 0; i < 8; ++i)
            value = (value << 8) | dmem_read_(static_cast<std::uint16_t>(a + i));
        return value;
    }
    return bus_.read64(address & 0x00FFFFFFu);
}

void DisplayProcessor::process_commands() {
    if (status_ & (1u << 1)) return; // FREEZE
    const auto end = registers_[1];
    std::uint32_t safety = 0;
    while (current_ < end && (end - current_) >= 8u && safety++ < 1'000'000u) {
        const auto command = read_command(current_);
        const auto opcode = static_cast<std::uint8_t>(command >> 56);
        // Triangle commands contain additional edge/shade/texture words.
        // Skip their complete encoded payload until their rasterizer lands.
        std::uint32_t bytes = 8;
        if (opcode >= 0x08u && opcode <= 0x0Fu) {
            const bool shade = (opcode & 4u) != 0;
            const bool texture = (opcode & 2u) != 0;
            bytes = 32u + (shade ? 64u : 0u) + (texture ? 64u : 0u) + ((opcode & 1u) ? 16u : 0u);
        } else if (opcode == 0x24u || opcode == 0x25u) {
            // Texture rectangles carry a second 64-bit word containing S/T
            // and their derivatives. Consuming only the first word would
            // desynchronize every command that follows the rectangle.
            bytes = 16u;
        }
        // END is an exclusive FIFO boundary. Never execute or consume a
        // command whose full encoded packet has not arrived yet.
        if (bytes > end - current_)
            break;
        execute_command(command);
        current_ += bytes;
    }
    registers_[2] = current_;
}

void DisplayProcessor::execute_command(std::uint64_t command) {
    const auto opcode = static_cast<std::uint8_t>(command >> 56);
    const auto w0 = static_cast<std::uint32_t>(command >> 32);
    const auto w1 = static_cast<std::uint32_t>(command);

    switch (opcode) {
    case 0x27: // PipeSync
    case 0x26: // LoadSync
    case 0x28: // TileSync
    case 0x00: // NoOp
        break;
    case 0x29: // FullSync
        if (full_sync_) full_sync_();
        break;
    case 0x37: // SetFillColor
        fill_color_ = w1;
        break;
    case 0x3F: // SetColorImage
        color_image_size_ = static_cast<std::uint8_t>((w0 >> 19) & 3u);
        color_image_width_ = (w0 & 0x3FFu) + 1u;
        color_image_address_ = w1 & 0x00FFFFFFu;
        break;
    case 0x2D: // SetScissor, 10.2 fixed-point coordinates.
        scissor_x0_ = (w0 >> 12) & 0xFFFu;
        scissor_y0_ = w0 & 0xFFFu;
        scissor_x1_ = (w1 >> 12) & 0xFFFu;
        scissor_y1_ = w1 & 0xFFFu;
        break;
    case 0x36: // FillRectangle
        fill_rectangle((w0 >> 12) & 0xFFFu, w0 & 0xFFFu,
                       (w1 >> 12) & 0xFFFu, w1 & 0xFFFu);
        break;
    default:
        break; // Unsupported opcodes are consumed but do not corrupt the FIFO.
    }
    ++commands_executed_;
}

void DisplayProcessor::fill_rectangle(std::uint32_t xh, std::uint32_t yh,
                                      std::uint32_t xl, std::uint32_t yl) {
    if (color_image_size_ != 2u && color_image_size_ != 3u) return;
    const auto left = std::max({xh >> 2, scissor_x0_ >> 2, 0u});
    const auto top = std::max({yh >> 2, scissor_y0_ >> 2, 0u});
    const auto right = std::min({xl >> 2, scissor_x1_ >> 2, color_image_width_});
    const auto bottom = std::min(yl >> 2, scissor_y1_ >> 2);
    if (right <= left || bottom <= top) return;

    const std::uint32_t bytes_per_pixel = color_image_size_ == 2u ? 2u : 4u;
    const auto max_pixels = (0x01000000u - color_image_address_) / bytes_per_pixel;
    for (auto y = top; y < bottom; ++y) {
        for (auto x = left; x < right; ++x) {
            const auto pixel = y * color_image_width_ + x;
            if (pixel >= max_pixels) continue;
            const auto address = color_image_address_ + pixel * bytes_per_pixel;
            if (bytes_per_pixel == 2u) {
                const auto half = static_cast<std::uint16_t>((pixel & 1u) ? fill_color_ : (fill_color_ >> 16));
                bus_.write16(address, half);
            } else {
                bus_.write32(address, fill_color_);
            }
        }
    }
}

} // namespace jumbo64::emulation