#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
namespace jumbo64::emulation {
class CpuCallStack {
public:
    struct Frame { std::uint64_t call_pc{}; std::uint64_t return_pc{}; std::uint64_t target_pc{}; };
    static constexpr std::size_t MaximumDepth = 256;
    void clear() noexcept;
    void on_call(std::uint64_t call_pc, std::uint64_t return_pc, std::uint64_t target_pc);
    void on_return(std::uint64_t target_pc) noexcept;
    [[nodiscard]] const std::vector<Frame>& frames() const noexcept { return frames_; }
    [[nodiscard]] std::size_t depth() const noexcept { return frames_.size(); }
private:
    std::vector<Frame> frames_;
};
}
