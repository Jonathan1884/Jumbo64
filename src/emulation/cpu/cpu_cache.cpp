#include "cpu_cache.hpp"

namespace jumbo64::emulation {

CpuCache::CpuCache(SystemBus& bus) noexcept : bus_(bus) { reset(); }

void CpuCache::reset() noexcept {
    for (auto& item : instruction_) item = {};
    for (auto& item : data_) item = {};
    isolated_ = false;
    isolate_instruction_ = false;
}

void CpuCache::set_isolation(bool enabled, bool instruction_cache) noexcept {
    if (isolated_ == enabled && isolate_instruction_ == instruction_cache) return;
    isolated_ = enabled;
    isolate_instruction_ = instruction_cache;
}

void CpuCache::writeback(Line& item, std::size_t line_size) noexcept {
    if (!item.valid || !item.dirty) return;
    for (std::size_t i = 0; i < line_size; ++i)
        bus_.write8(item.tag + static_cast<std::uint32_t>(i), item.bytes[i]);
    item.dirty = false;
}

template<std::size_t N>
CpuCache::Line& CpuCache::line(std::array<Line, N>& cache, std::uint32_t address,
                               bool fill, bool instruction_cache) {
    const auto line_size = instruction_cache ? InstructionLineSize : DataLineSize;
    const auto base = address & ~static_cast<std::uint32_t>(line_size - 1u);
    static_assert((N & (N - 1)) == 0, "Cache line count must be a power of two");
    const auto index = (base / static_cast<std::uint32_t>(line_size)) & (N - 1u);
    auto& item = cache[index];
    if (isolated_ && instruction_cache == isolate_instruction_)
        return item; // Isolated accesses expose array bytes without changing tag/state.
    if (!item.valid || item.tag != base) {
        if (!instruction_cache) writeback(item, DataLineSize);
        if (fill) {
            for (std::size_t i = 0; i < line_size; ++i)
                item.bytes[i] = bus_.read8(base + static_cast<std::uint32_t>(i));
        } else {
            item.bytes.fill(0);
        }
        item.tag = base;
        item.valid = true;
        item.dirty = false;
    }
    return item;
}

std::uint8_t CpuCache::read_instruction_byte(std::uint32_t address) {
    auto& item = line(instruction_, address, true, true);
    return item.bytes[address & (InstructionLineSize - 1u)];
}

std::uint32_t CpuCache::fetch32(std::uint32_t address) {
    const auto offset = address & (InstructionLineSize - 1u);
    if (offset + 4u > InstructionLineSize) {
        return (static_cast<std::uint32_t>(read_instruction_byte(address)) << 24) |
               (static_cast<std::uint32_t>(read_instruction_byte(address + 1u)) << 16) |
               (static_cast<std::uint32_t>(read_instruction_byte(address + 2u)) << 8) |
               read_instruction_byte(address + 3u);
    }
    auto& item = line(instruction_, address, true, true);
    return (static_cast<std::uint32_t>(item.bytes[offset]) << 24) |
           (static_cast<std::uint32_t>(item.bytes[offset + 1u]) << 16) |
           (static_cast<std::uint32_t>(item.bytes[offset + 2u]) << 8) |
           item.bytes[offset + 3u];
}

std::uint8_t CpuCache::read8(std::uint32_t address) {
    if (isolated_ && isolate_instruction_) {
        auto& item = line(instruction_, address, false, true);
        return item.bytes[address & (InstructionLineSize - 1u)];
    }
    auto& item = line(data_, address, true, false);
    return item.bytes[address & (DataLineSize - 1u)];
}

std::uint16_t CpuCache::read16(std::uint32_t address) {
    const bool instruction = isolated_ && isolate_instruction_;
    const auto line_size = instruction ? InstructionLineSize : DataLineSize;
    const auto offset = address & (line_size - 1u);
    if (offset + 2u > line_size)
        return static_cast<std::uint16_t>((static_cast<std::uint16_t>(read8(address)) << 8) |
                                          read8(address + 1u));
    auto& item = instruction ? line(instruction_, address, false, true)
                             : line(data_, address, true, false);
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(item.bytes[offset]) << 8) |
                                      item.bytes[offset + 1u]);
}

std::uint32_t CpuCache::read32(std::uint32_t address) {
    const bool instruction = isolated_ && isolate_instruction_;
    const auto line_size = instruction ? InstructionLineSize : DataLineSize;
    const auto offset = address & (line_size - 1u);
    if (offset + 4u > line_size)
        return (static_cast<std::uint32_t>(read16(address)) << 16) | read16(address + 2u);
    auto& item = instruction ? line(instruction_, address, false, true)
                             : line(data_, address, true, false);
    return (static_cast<std::uint32_t>(item.bytes[offset]) << 24) |
           (static_cast<std::uint32_t>(item.bytes[offset + 1u]) << 16) |
           (static_cast<std::uint32_t>(item.bytes[offset + 2u]) << 8) |
           item.bytes[offset + 3u];
}

std::uint64_t CpuCache::read64(std::uint32_t address) {
    const bool instruction = isolated_ && isolate_instruction_;
    const auto line_size = instruction ? InstructionLineSize : DataLineSize;
    const auto offset = address & (line_size - 1u);
    if (offset + 8u > line_size)
        return (static_cast<std::uint64_t>(read32(address)) << 32) | read32(address + 4u);
    auto& item = instruction ? line(instruction_, address, false, true)
                             : line(data_, address, true, false);
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < 8u; ++i)
        value = (value << 8) | item.bytes[offset + i];
    return value;
}

void CpuCache::write8(std::uint32_t address, std::uint8_t value) {
    const bool instruction = isolated_ && isolate_instruction_;
    auto& item = instruction ? line(instruction_, address, false, true)
                             : line(data_, address, true, false);
    const auto offset = address & ((instruction ? InstructionLineSize : DataLineSize) - 1u);
    item.bytes[offset] = value;
    if (!isolated_) item.dirty = true;
}

void CpuCache::write16(std::uint32_t address, std::uint16_t value) {
    const bool instruction = isolated_ && isolate_instruction_;
    const auto line_size = instruction ? InstructionLineSize : DataLineSize;
    const auto offset = address & (line_size - 1u);
    if (offset + 2u > line_size) {
        write8(address, static_cast<std::uint8_t>(value >> 8));
        write8(address + 1u, static_cast<std::uint8_t>(value));
        return;
    }
    auto& item = instruction ? line(instruction_, address, false, true)
                             : line(data_, address, true, false);
    item.bytes[offset] = static_cast<std::uint8_t>(value >> 8);
    item.bytes[offset + 1u] = static_cast<std::uint8_t>(value);
    if (!isolated_) item.dirty = true;
}

void CpuCache::write32(std::uint32_t address, std::uint32_t value) {
    const bool instruction = isolated_ && isolate_instruction_;
    const auto line_size = instruction ? InstructionLineSize : DataLineSize;
    const auto offset = address & (line_size - 1u);
    if (offset + 4u > line_size) {
        write16(address, static_cast<std::uint16_t>(value >> 16));
        write16(address + 2u, static_cast<std::uint16_t>(value));
        return;
    }
    auto& item = instruction ? line(instruction_, address, false, true)
                             : line(data_, address, true, false);
    for (unsigned i = 0; i < 4u; ++i)
        item.bytes[offset + i] = static_cast<std::uint8_t>(value >> (24u - i * 8u));
    if (!isolated_) item.dirty = true;
}

void CpuCache::write64(std::uint32_t address, std::uint64_t value) {
    const bool instruction = isolated_ && isolate_instruction_;
    const auto line_size = instruction ? InstructionLineSize : DataLineSize;
    const auto offset = address & (line_size - 1u);
    if (offset + 8u > line_size) {
        write32(address, static_cast<std::uint32_t>(value >> 32));
        write32(address + 4u, static_cast<std::uint32_t>(value));
        return;
    }
    auto& item = instruction ? line(instruction_, address, false, true)
                             : line(data_, address, true, false);
    for (unsigned i = 0; i < 8u; ++i)
        item.bytes[offset + i] = static_cast<std::uint8_t>(value >> (56u - i * 8u));
    if (!isolated_) item.dirty = true;
}

template<std::size_t N>
void CpuCache::invalidate(std::array<Line, N>& cache, std::uint32_t address,
                          bool writeback_first, bool instruction_cache) noexcept {
    const auto line_size = instruction_cache ? InstructionLineSize : DataLineSize;
    const auto base = address & ~static_cast<std::uint32_t>(line_size - 1u);
    static_assert((N & (N - 1)) == 0, "Cache line count must be a power of two");
    const auto index = (base / static_cast<std::uint32_t>(line_size)) & (N - 1u);
    auto& item = cache[index];
    if (item.valid && item.tag == base) {
        if (writeback_first && !instruction_cache) writeback(item, DataLineSize);
        item.valid = false;
        item.dirty = false;
    }
}

template<std::size_t N>
void CpuCache::index_invalidate(std::array<Line, N>& cache, std::uint32_t address,
                                bool writeback_first, bool instruction_cache) noexcept {
    const auto line_size = instruction_cache ? InstructionLineSize : DataLineSize;
    static_assert((N & (N - 1)) == 0, "Cache line count must be a power of two");
    const auto index = (address / static_cast<std::uint32_t>(line_size)) & (N - 1u);
    auto& item = cache[index];
    if (writeback_first && !instruction_cache) writeback(item, DataLineSize);
    item.valid = false;
    item.dirty = false;
}

std::uint32_t CpuCache::load_tag(bool instruction_cache, std::uint32_t address) const noexcept {
    const auto line_size = instruction_cache ? InstructionLineSize : DataLineSize;
    const auto index = (address / static_cast<std::uint32_t>(line_size)) &
                       ((instruction_cache ? InstructionLines : DataLines) - 1u);
    const auto& item = instruction_cache ? instruction_[index] : data_[index];
    const std::uint32_t state = !item.valid ? 0u : (instruction_cache ? 2u : 3u);
    return ((item.tag >> 4) & 0x0FFFFF00u) | (state << 6);
}

void CpuCache::store_tag(bool instruction_cache, std::uint32_t address, std::uint32_t tag_lo) noexcept {
    const auto line_size = instruction_cache ? InstructionLineSize : DataLineSize;
    const auto lines = instruction_cache ? InstructionLines : DataLines;
    const auto index = (address / static_cast<std::uint32_t>(line_size)) & (lines - 1u);
    auto& item = instruction_cache ? instruction_[index] : data_[index];
    const auto state = (tag_lo >> 6) & 3u;
    const auto index_mask = static_cast<std::uint32_t>((lines - 1u) * line_size);
    item.tag = ((tag_lo & 0x0FFFFF00u) << 4) | (address & index_mask);
    item.valid = instruction_cache ? state == 2u : (state == 2u || state == 3u);
    item.dirty = !instruction_cache && state == 3u;
    if (!item.valid) item.dirty = false;
}

void CpuCache::operate(std::uint8_t operation, std::uint32_t address, std::uint32_t* tag_lo) noexcept {
    switch (operation & 0x1Fu) {
    case 0x00: index_invalidate(instruction_, address, false, true); break;
    case 0x04: if (tag_lo) *tag_lo = load_tag(true, address); break;
    case 0x08: if (tag_lo) store_tag(true, address, *tag_lo); break;
    case 0x10: invalidate(instruction_, address, false, true); break;
    case 0x14:
        invalidate(instruction_, address, false, true);
        (void)line(instruction_, address, true, true);
        break;
    case 0x01: index_invalidate(data_, address, true, false); break;
    case 0x05: if (tag_lo) *tag_lo = load_tag(false, address); break;
    case 0x09: if (tag_lo) store_tag(false, address, *tag_lo); break;
    case 0x11: invalidate(data_, address, false, false); break;
    case 0x15: invalidate(data_, address, true, false); break;
    case 0x19: {
        const auto base = address & ~static_cast<std::uint32_t>(DataLineSize - 1u);
        const auto index = (base / DataLineSize) & (DataLines - 1u);
        auto& item = data_[index];
        if (item.valid && item.tag == base) writeback(item, DataLineSize);
        break;
    }
    default: break;
    }
}

} // namespace jumbo64::emulation
