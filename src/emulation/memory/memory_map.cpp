#include "memory_map.hpp"

#include <algorithm>
#include <limits>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace jumbo64::emulation {

void MemoryMap::map_device(std::uint32_t start, std::uint32_t size,
                           std::shared_ptr<BusDevice> device, std::uint32_t device_offset) {
    if (!device || size == 0)
        throw std::invalid_argument("MemoryMap: device and non-zero region size are required");

    const auto end = static_cast<std::uint64_t>(start) + size;
    if (end > (static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()) + 1))
        throw std::invalid_argument("MemoryMap: address region overflows the 32-bit address space");
    const auto device_end = static_cast<std::uint64_t>(device_offset) + size;
    if (device_end > (static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()) + 1))
        throw std::invalid_argument("MemoryMap: device offset range overflows the 32-bit address space");

    for (const auto& region : regions_) {
        const auto other_end = static_cast<std::uint64_t>(region.start) + region.size;
        if (static_cast<std::uint64_t>(start) < other_end &&
            static_cast<std::uint64_t>(region.start) < end)
            throw std::invalid_argument("MemoryMap: overlapping address regions");
    }

    regions_.push_back({start, size, device_offset, std::move(device)});
    std::sort(regions_.begin(), regions_.end(),
              [](const Region& a, const Region& b) { return a.start < b.start; });
}

const MemoryMap::Region* MemoryMap::find_region(std::uint32_t address) const noexcept {
    const auto it = std::upper_bound(regions_.begin(), regions_.end(), address,
        [](std::uint32_t value, const Region& region) { return value < region.start; });
    if (it == regions_.begin())
        return nullptr;
    const auto& candidate = *std::prev(it);
    return static_cast<std::uint64_t>(address) <
        static_cast<std::uint64_t>(candidate.start) + candidate.size ? &candidate : nullptr;
}

MemoryMap::Region* MemoryMap::find_region(std::uint32_t address) noexcept {
    const auto it = std::upper_bound(regions_.begin(), regions_.end(), address,
        [](std::uint32_t value, const Region& region) { return value < region.start; });
    if (it == regions_.begin())
        return nullptr;
    auto& candidate = *std::prev(it);
    return static_cast<std::uint64_t>(address) <
        static_cast<std::uint64_t>(candidate.start) + candidate.size ? &candidate : nullptr;
}

std::uint8_t MemoryMap::read8(std::uint32_t address) {
    const auto* region = find_region(address);
    return region ? region->device->read8(region->device_offset + (address - region->start)) : 0xFF;
}

void MemoryMap::write8(std::uint32_t address, std::uint8_t value) {
    if (auto* region = find_region(address))
        region->device->write8(region->device_offset + (address - region->start), value);
}

bool MemoryMap::is_mapped(std::uint32_t address) const noexcept {
    return find_region(address) != nullptr;
}

} // namespace jumbo64::emulation
