#pragma once

#include <cstdint>
#include <functional>
#include <queue>
#include <unordered_set>
#include <vector>

namespace jumbo64::emulation {

// Deterministic master-clock timeline. N64 CPU and RCP clock periods are
// represented as integer master ticks: 2 ticks per VR4300 cycle, 3 per RCP cycle.
class DeviceScheduler {
public:
    using Tick = std::uint64_t;
    using EventId = std::uint64_t;
    using Callback = std::function<void()>;
    using AdvanceCallback = void (*)(void*, Tick) noexcept;

    static constexpr Tick CpuCycleTicks = 2;
    static constexpr Tick RcpCycleTicks = 3;

    [[nodiscard]] Tick now() const noexcept { return now_; }
    void set_advance_observer(void* context, AdvanceCallback callback) noexcept { advance_context_ = context; advance_callback_ = callback; }
    [[nodiscard]] EventId schedule_at(Tick timestamp, Callback callback);
    [[nodiscard]] EventId schedule_after(Tick delay, Callback callback);
    [[nodiscard]] EventId schedule_after_cpu_cycles(Tick cycles, Callback callback);
    [[nodiscard]] EventId schedule_after_rcp_cycles(Tick cycles, Callback callback);
    bool cancel(EventId id);
    void run_until(Tick target);
    void reset() noexcept;
    void advance_to(Tick timestamp) noexcept;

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
    void* advance_context_{nullptr};
    AdvanceCallback advance_callback_{nullptr};
    EventId next_id_{1};
    std::uint64_t next_sequence_{0};
    std::priority_queue<Event, std::vector<Event>, Later> events_;
    std::unordered_set<EventId> pending_;
    std::unordered_set<EventId> cancelled_;
};

} // namespace jumbo64::emulation
