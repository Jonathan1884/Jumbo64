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

void CpuCache::writeback(Line& item) noexcept {
    if (!item.valid || !item.dirty) return;
    for (std::size_t i = 0; i < LineSize; ++i)
        bus_.write8(item.tag + static_cast<std::uint32_t>(i), item.bytes[i]);
    item.dirty = false;
}

template<std::size_t N>
CpuCache::Line& CpuCache::line(std::array<Line, N>& cache, std::uint32_t address, bool fill) {
    const auto base = address & ~static_cast<std::uint32_t>(LineSize - 1);
    static_assert((N & (N - 1)) == 0, "Cache line count must be a power of two");
    const auto index = (base >> 4) & (N - 1);
    auto& item = cache[index];
    if (isolated_ && ((N == InstructionLines) == isolate_instruction_))
        return item; // Isolation accesses the data array without changing tag/state.
    if (!item.valid || item.tag != base) {
        if constexpr (N == DataLines) writeback(item);
        if (fill) {
            for (std::size_t i = 0; i < LineSize; ++i)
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
    auto& item = line(instruction_, address, true);
    return item.bytes[address & (LineSize - 1)];
}

std::uint32_t CpuCache::fetch32(std::uint32_t address) {
    const auto offset = address & (LineSize - 1);
    if (offset + 4 > LineSize) {
        return (static_cast<std::uint32_t>(read_instruction_byte(address)) << 24) |
               (static_cast<std::uint32_t>(read_instruction_byte(address + 1)) << 16) |
               (static_cast<std::uint32_t>(read_instruction_byte(address + 2)) << 8) |
               read_instruction_byte(address + 3);
    }
    auto& item = line(instruction_, address, true);
    return (static_cast<std::uint32_t>(item.bytes[offset]) << 24) |
           (static_cast<std::uint32_t>(item.bytes[offset + 1]) << 16) |
           (static_cast<std::uint32_t>(item.bytes[offset + 2]) << 8) |
           item.bytes[offset + 3];
}

std::uint8_t CpuCache::read8(std::uint32_t address) {
    if (isolated_ && isolate_instruction_) {
        auto& item = line(instruction_, address, false);
        return item.bytes[address & (LineSize - 1)];
    }
    auto& item = line(data_, address, true);
    return item.bytes[address & (LineSize - 1)];
}
std::uint16_t CpuCache::read16(std::uint32_t address) {
    const auto offset = address & (LineSize - 1);
    if (offset + 2 > LineSize)
        return static_cast<std::uint16_t>((static_cast<std::uint16_t>(read8(address)) << 8) | read8(address + 1));
    auto& item = isolated_ && isolate_instruction_
        ? line(instruction_, address, false) : line(data_, address, true);
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(item.bytes[offset]) << 8) |
                                      item.bytes[offset + 1]);
}
std::uint32_t CpuCache::read32(std::uint32_t address) {
    const auto offset = address & (LineSize - 1);
    if (offset + 4 > LineSize)
        return (static_cast<std::uint32_t>(read16(address)) << 16) | read16(address + 2);
    auto& item = isolated_ && isolate_instruction_
        ? line(instruction_, address, false) : line(data_, address, true);
    return (static_cast<std::uint32_t>(item.bytes[offset]) << 24) |
           (static_cast<std::uint32_t>(item.bytes[offset + 1]) << 16) |
           (static_cast<std::uint32_t>(item.bytes[offset + 2]) << 8) |
           item.bytes[offset + 3];
}
std::uint64_t CpuCache::read64(std::uint32_t address) {
    const auto offset = address & (LineSize - 1);
    if (offset + 8 > LineSize)
        return (static_cast<std::uint64_t>(read32(address)) << 32) | read32(address + 4);
    auto& item = isolated_ && isolate_instruction_
        ? line(instruction_, address, false) : line(data_, address, true);
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < 8; ++i)
        value = (value << 8) | item.bytes[offset + i];
    return value;
}

void CpuCache::write8(std::uint32_t address, std::uint8_t value) {
    auto& item = isolated_ && isolate_instruction_
        ? line(instruction_, address, false)
        : line(data_, address, true);
    item.bytes[address & (LineSize - 1)] = value;
    if (!isolated_) item.dirty = true;
}
void CpuCache::write16(std::uint32_t address, std::uint16_t value) {
    const auto offset = address & (LineSize - 1);
    if (offset + 2 > LineSize) {
        write8(address, static_cast<std::uint8_t>(value >> 8));
        write8(address + 1, static_cast<std::uint8_t>(value));
        return;
    }
    auto& item = isolated_ && isolate_instruction_
        ? line(instruction_, address, false) : line(data_, address, true);
    item.bytes[offset] = static_cast<std::uint8_t>(value >> 8);
    item.bytes[offset + 1] = static_cast<std::uint8_t>(value);
    if (!isolated_) item.dirty = true;
}
void CpuCache::write32(std::uint32_t address, std::uint32_t value) {
    const auto offset = address & (LineSize - 1);
    if (offset + 4 > LineSize) {
        write16(address, static_cast<std::uint16_t>(value >> 16));
        write16(address + 2, static_cast<std::uint16_t>(value));
        return;
    }
    auto& item = isolated_ && isolate_instruction_
        ? line(instruction_, address, false) : line(data_, address, true);
    for (unsigned i = 0; i < 4; ++i)
        item.bytes[offset + i] = static_cast<std::uint8_t>(value >> (24u - i * 8u));
    if (!isolated_) item.dirty = true;
}
void CpuCache::write64(std::uint32_t address, std::uint64_t value) {
    const auto offset = address & (LineSize - 1);
    if (offset + 8 > LineSize) {
        write32(address, static_cast<std::uint32_t>(value >> 32));
        write32(address + 4, static_cast<std::uint32_t>(value));
        return;
    }
    auto& item = isolated_ && isolate_instruction_
        ? line(instruction_, address, false) : line(data_, address, true);
    for (unsigned i = 0; i < 8; ++i)
        item.bytes[offset + i] = static_cast<std::uint8_t>(value >> (56u - i * 8u));
    if (!isolated_) item.dirty = true;
}

template<std::size_t N>
void CpuCache::invalidate(std::array<Line, N>& cache, std::uint32_t address, bool writeback_first) noexcept {
    const auto base = address & ~static_cast<std::uint32_t>(LineSize - 1);
    static_assert((N & (N - 1)) == 0, "Cache line count must be a power of two");
    const auto index = (base >> 4) & (N - 1);
    auto& item = cache[index];
    if (item.valid && item.tag == base) {
        if (writeback_first) {
            if constexpr (N == DataLines) writeback(item);
        }
        item.valid = false;
        item.dirty = false;
    }
}

template<std::size_t N>
void CpuCache::index_invalidate(std::array<Line, N>& cache, std::uint32_t address, bool writeback_first) noexcept {
    static_assert((N & (N - 1)) == 0, "Cache line count must be a power of two");
    const auto index = (address >> 4) & (N - 1);
    auto& item = cache[index];
    if (writeback_first) {
        if constexpr (N == DataLines) writeback(item);
    }
    item.valid = false;
    item.dirty = false;
}

std::uint32_t CpuCache::load_tag(bool instruction_cache, std::uint32_t address) const noexcept {
    const auto index = instruction_cache
        ? ((address >> 4) & (InstructionLines - 1))
        : ((address >> 4) & (DataLines - 1));
    const auto& item = instruction_cache ? instruction_[index] : data_[index];
    const std::uint32_t state = !item.valid ? 0u : (instruction_cache ? 2u : 3u);
    return ((item.tag >> 4) & 0x0FFFFF00u) | (state << 6);
}

void CpuCache::store_tag(bool instruction_cache, std::uint32_t address, std::uint32_t tag_lo) noexcept {
    const auto index = instruction_cache
        ? ((address >> 4) & (InstructionLines - 1))
        : ((address >> 4) & (DataLines - 1));
    auto& item = instruction_cache ? instruction_[index] : data_[index];
    const auto state = (tag_lo >> 6) & 3u;
    const auto index_mask = static_cast<std::uint32_t>(
        ((instruction_cache ? InstructionLines : DataLines) - 1) << 4);
    item.tag = ((tag_lo & 0x0FFFFF00u) << 4) | (address & index_mask);
    item.valid = instruction_cache ? state == 2u : (state == 2u || state == 3u);
    item.dirty = !instruction_cache && state == 3u;
    if (!item.valid) item.dirty = false;
}

void CpuCache::operate(std::uint8_t operation, std::uint32_t address, std::uint32_t* tag_lo) noexcept {
    switch (operation & 0x1Fu) {
    // Primary instruction-cache operations.
    case 0x00: index_invalidate(instruction_, address, false); break; // Index invalidate
    case 0x04: if (tag_lo) *tag_lo = load_tag(true, address); break; // Index load tag
    case 0x08: if (tag_lo) store_tag(true, address, *tag_lo); break; // Index store tag
    case 0x10: invalidate(instruction_, address, false); break;       // Hit invalidate
    case 0x14: { // Hit invalidate/fill
        invalidate(instruction_, address, false);
        auto& item = line(instruction_, address, true);
        (void)item;
        break;
    }
    // Primary data-cache operations.
    case 0x01: index_invalidate(data_, address, true); break; // Index writeback invalidate
    case 0x05: if (tag_lo) *tag_lo = load_tag(false, address); break; // Index load tag
    case 0x09: if (tag_lo) store_tag(false, address, *tag_lo); break; // Index store tag
    case 0x11: invalidate(data_, address, false); break; // Hit invalidate
    case 0x15: invalidate(data_, address, true); break;  // Hit writeback invalidate
    case 0x19: { // Hit writeback (does not allocate on a miss)
        const auto base = address & ~static_cast<std::uint32_t>(LineSize - 1);
        const auto index = (base >> 4) & (DataLines - 1);
        auto& item = data_[index];
        if (item.valid && item.tag == base)
            writeback(item);
        break;
    }
    default: break;
    }
}

} // namespace jumbo64::emulation
