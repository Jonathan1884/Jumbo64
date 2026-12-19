#include "cpu_cache.hpp"

namespace jumbo64::emulation {

CpuCache::CpuCache(SystemBus& bus) noexcept : bus_(bus) { reset(); }

void CpuCache::reset() noexcept {
    for (auto& item : instruction_) item.valid = false;
    for (auto& item : data_) item.valid = false;
}

CpuCache::Line& CpuCache::line(std::array<Line, InstructionLines>& cache, std::uint32_t address) {
    const auto base = address & ~static_cast<std::uint32_t>(LineSize - 1);
    const auto index = (base / LineSize) % cache.size();
    auto& item = cache[index];
    if (!item.valid || item.tag != base) {
        for (std::size_t i = 0; i < LineSize; ++i)
            item.bytes[i] = bus_.read8(base + static_cast<std::uint32_t>(i));
        item.tag = base;
        item.valid = true;
    }
    return item;
}

CpuCache::Line& CpuCache::data_line(std::uint32_t address) {
    const auto base = address & ~static_cast<std::uint32_t>(LineSize - 1);
    const auto index = (base / LineSize) % data_.size();
    auto& item = data_[index];
    if (!item.valid || item.tag != base) {
        for (std::size_t i = 0; i < LineSize; ++i)
            item.bytes[i] = bus_.read8(base + static_cast<std::uint32_t>(i));
        item.tag = base;
        item.valid = true;
    }
    return item;
}

std::uint8_t CpuCache::read_cached(std::array<Line, InstructionLines>& cache, std::uint32_t address) {
    auto& item = line(cache, address);
    return item.bytes[address & (LineSize - 1)];
}

std::uint32_t CpuCache::fetch32(std::uint32_t address) {
    return (static_cast<std::uint32_t>(read_cached(instruction_, address)) << 24) |
           (static_cast<std::uint32_t>(read_cached(instruction_, address + 1)) << 16) |
           (static_cast<std::uint32_t>(read_cached(instruction_, address + 2)) << 8) |
           read_cached(instruction_, address + 3);
}

std::uint8_t CpuCache::read8(std::uint32_t address) {
    auto& item = data_line(address);
    return item.bytes[address & (LineSize - 1)];
}
std::uint16_t CpuCache::read16(std::uint32_t address) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(read8(address)) << 8) | read8(address + 1));
}
std::uint32_t CpuCache::read32(std::uint32_t address) {
    return (static_cast<std::uint32_t>(read16(address)) << 16) | read16(address + 2);
}
std::uint64_t CpuCache::read64(std::uint32_t address) {
    return (static_cast<std::uint64_t>(read32(address)) << 32) | read32(address + 4);
}

void CpuCache::invalidate(std::array<Line, InstructionLines>& cache, std::uint32_t address) noexcept {
    const auto base = address & ~static_cast<std::uint32_t>(LineSize - 1);
    const auto index = (base / LineSize) % cache.size();
    if (cache[index].valid && cache[index].tag == base) cache[index].valid = false;
}

void CpuCache::write8(std::uint32_t address, std::uint8_t value) {
    bus_.write8(address, value);
    invalidate(data_, address);
    invalidate(instruction_, address);
}
void CpuCache::write16(std::uint32_t address, std::uint16_t value) {
    write8(address, static_cast<std::uint8_t>(value >> 8));
    write8(address + 1, static_cast<std::uint8_t>(value));
}
void CpuCache::write32(std::uint32_t address, std::uint32_t value) {
    write16(address, static_cast<std::uint16_t>(value >> 16));
    write16(address + 2, static_cast<std::uint16_t>(value));
}
void CpuCache::write64(std::uint32_t address, std::uint64_t value) {
    write32(address, static_cast<std::uint32_t>(value >> 32));
    write32(address + 4, static_cast<std::uint32_t>(value));
}

void CpuCache::operate(std::uint8_t operation, std::uint32_t address) noexcept {
    // R4300 CACHE operation field: I-index invalidate, D-index writeback/invalidate,
    // and hit invalidate variants. This write-through model has no dirty lines.
    switch (operation & 0x1Fu) {
    case 0x00: case 0x04: invalidate(instruction_, address); break;
    case 0x01: case 0x05: invalidate(data_, address); break;
    case 0x08: case 0x10: invalidate(instruction_, address); break;
    case 0x09: case 0x11: invalidate(data_, address); break;
    default: break;
    }
}

} // namespace jumbo64::emulation
