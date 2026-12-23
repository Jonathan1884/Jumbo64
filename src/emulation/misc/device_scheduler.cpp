#include "device_scheduler.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace jumbo64::emulation {

DeviceScheduler::EventId DeviceScheduler::schedule_at(Tick timestamp, Callback callback) {
    if (!callback) throw std::invalid_argument("Scheduler callback must be valid");
    // Nested device callbacks can discover an event after the shared clock has
    // advanced. Such an event is due immediately; never move time backwards.
    timestamp = std::max(timestamp, now_);
    if (next_id_ == 0) throw std::overflow_error("Scheduler event ID overflow");

    const auto id = next_id_++;
    events_.push({timestamp, next_sequence_++, id, std::move(callback)});
    pending_.insert(id);
    return id;
}

DeviceScheduler::EventId DeviceScheduler::schedule_after(Tick delay, Callback callback) {
    if (delay > std::numeric_limits<Tick>::max() - now_)
        throw std::overflow_error("Scheduler timestamp overflow");
    return schedule_at(now_ + delay, std::move(callback));
}

DeviceScheduler::EventId DeviceScheduler::schedule_after_cpu_cycles(Tick cycles, Callback callback) {
    if (cycles > std::numeric_limits<Tick>::max() / CpuCycleTicks)
        throw std::overflow_error("CPU cycle delay overflow");
    return schedule_after(cycles * CpuCycleTicks, std::move(callback));
}

DeviceScheduler::EventId DeviceScheduler::schedule_after_rcp_cycles(Tick cycles, Callback callback) {
    if (cycles > std::numeric_limits<Tick>::max() / RcpCycleTicks)
        throw std::overflow_error("RCP cycle delay overflow");
    return schedule_after(cycles * RcpCycleTicks, std::move(callback));
}

bool DeviceScheduler::cancel(EventId id) {
    if (pending_.erase(id) == 0) return false;
    cancelled_.insert(id);
    return true;
}

void DeviceScheduler::advance_to(Tick timestamp) noexcept {
    if (timestamp <= now_) return;
    const auto elapsed = timestamp - now_;
    now_ = timestamp;
    if (advance_callback_) advance_callback_(advance_context_, elapsed);
}

void DeviceScheduler::run_until(Tick target) {
    // Device callbacks may synchronously advance another device (for example,
    // an RSP step advancing the shared RCP clock). Keep the timeline monotonic
    // across nested run_until calls instead of rewinding to an outer target.
    target = std::max(target, now_);
    while (!events_.empty() && events_.top().timestamp <= target) {
        Event event = events_.top();
        events_.pop();
        advance_to(std::max(now_, event.timestamp));
        pending_.erase(event.id);
        if (cancelled_.erase(event.id) != 0) continue;
        event.callback();
        target = std::max(target, now_);
    }
    advance_to(std::max(now_, target));
}

void DeviceScheduler::reset() noexcept {
    now_ = 0;
    next_id_ = 1;
    next_sequence_ = 0;
    events_ = {};
    pending_.clear();
    cancelled_.clear();
}

} // namespace jumbo64::emulation
