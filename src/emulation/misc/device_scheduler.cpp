#include "device_scheduler.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace jumbo64::emulation {

DeviceScheduler::EventId DeviceScheduler::schedule_at(Tick timestamp, Callback callback) {
    if (!callback) throw std::invalid_argument("Scheduler callback must be valid");
    if (timestamp < now_) throw std::invalid_argument("Cannot schedule an event in the past");
    const auto id = next_id_++;
    events_.push({timestamp, next_sequence_++, id, std::move(callback)});
    return id;
}

DeviceScheduler::EventId DeviceScheduler::schedule_after(Tick delay, Callback callback) {
    if (delay > std::numeric_limits<Tick>::max() - now_)
        throw std::overflow_error("Scheduler timestamp overflow");
    return schedule_at(now_ + delay, std::move(callback));
}

bool DeviceScheduler::cancel(EventId id) {
    if (id == 0) return false;
    if (std::find(cancelled_.begin(), cancelled_.end(), id) != cancelled_.end()) return false;
    cancelled_.push_back(id);
    return true;
}

void DeviceScheduler::run_until(Tick target) {
    if (target < now_) throw std::invalid_argument("Scheduler cannot run backwards");
    while (!events_.empty() && events_.top().timestamp <= target) {
        Event event = events_.top();
        events_.pop();
        now_ = event.timestamp;
        const auto it = std::find(cancelled_.begin(), cancelled_.end(), event.id);
        if (it != cancelled_.end()) {
            cancelled_.erase(it);
            continue;
        }
        event.callback();
    }
    now_ = target;
}

void DeviceScheduler::reset() noexcept {
    now_ = 0;
    next_id_ = 1;
    next_sequence_ = 0;
    events_ = {};
    cancelled_.clear();
}

} // namespace jumbo64::emulation
