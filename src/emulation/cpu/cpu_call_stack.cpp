#include "cpu_call_stack.hpp"
namespace jumbo64::emulation {
void CpuCallStack::clear() noexcept { frames_.clear(); }
void CpuCallStack::on_call(std::uint64_t call_pc, std::uint64_t return_pc, std::uint64_t target_pc) {
    if (frames_.size() == MaximumDepth) frames_.erase(frames_.begin());
    frames_.push_back({call_pc, return_pc, target_pc});
}
void CpuCallStack::on_return(std::uint64_t target_pc) noexcept {
    for (std::size_t i = frames_.size(); i > 0; --i) {
        if (frames_[i - 1].return_pc == target_pc) {
            frames_.resize(i - 1);
            return;
        }
    }
}
}
