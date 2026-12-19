#pragma once

#include <cstdint>
#include <functional>
#include <queue>
#include <vector>

namespace jumbo64::emulation {

// Deterministic master-clock timeline. Callbacks execute in timestamp order;
// equal-time events retain insertion order.
class DeviceScheduler {
public:
    using Tick = std::uint64_t;
    using EventId = std::uint64_t;
    using Callback = std::function<void()>;

    [[nodiscard]] Tick now() const noexcept { return now_; }
    [[nodiscard]] EventId schedule_at(Tick timestamp, Callback callback);
    [[nodiscard]] EventId schedule_after(Tick delay, Callback callback);
    bool cancel(EventId id);
    void run_until(Tick target);
    void reset() noexcept;

private:
    struct Event {
        Tick timestamp;
        std::uint64_t sequence;
        EventId id;
        Callback callback;
    };
    struct Later {
        bool operator()(const Event& a, const Event& b) const noexcept {
            if (a.timestamp != b.timestamp) return a.timestamp > b.timestamp;
            return a.sequence > b.sequence;
        }
    };

    Tick now_{0};
    EventId next_id_{1};
    std::uint64_t next_sequence_{0};
    std::priority_queue<Event, std::vector<Event>, Later> events_;
    std::vector<EventId> cancelled_;
};

} // namespace jumbo64::emulation
