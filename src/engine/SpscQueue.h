#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace leeos
{

/**
 * @brief Wait-free single-producer single-consumer ring buffer.
 *
 * Enforces trivially copyable elements so no non-trivial destructors or
 * heap deallocations can ever execute on the real-time audio thread.
 */
template <typename T, size_t Capacity>
class SpscQueue
{
    static_assert(std::is_trivially_copyable_v<T>, "SpscQueue elements must be trivially copyable");
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two >= 2");

public:
    bool tryPush(const T& item) noexcept
    {
        const size_t writeIdx = writeIndex_.load(std::memory_order_relaxed);
        const size_t nextWriteIdx = (writeIdx + 1) & kMask;
        if (nextWriteIdx == readIndex_.load(std::memory_order_acquire))
            return false;

        buffer_[writeIdx] = item;
        writeIndex_.store(nextWriteIdx, std::memory_order_release);
        return true;
    }

    bool tryPop(T& outItem) noexcept
    {
        const size_t readIdx = readIndex_.load(std::memory_order_relaxed);
        if (readIdx == writeIndex_.load(std::memory_order_acquire))
            return false;

        outItem = buffer_[readIdx];
        readIndex_.store((readIdx + 1) & kMask, std::memory_order_release);
        return true;
    }

    bool empty() const noexcept
    {
        return readIndex_.load(std::memory_order_acquire) == writeIndex_.load(std::memory_order_acquire);
    }

    size_t sizeApprox() const noexcept
    {
        const size_t w = writeIndex_.load(std::memory_order_acquire);
        const size_t r = readIndex_.load(std::memory_order_acquire);
        return (w - r) & kMask;
    }

private:
    static constexpr size_t kMask = Capacity - 1;

    std::array<T, Capacity> buffer_{};
    alignas(64) std::atomic<size_t> writeIndex_{0};
    alignas(64) std::atomic<size_t> readIndex_{0};
};

} // namespace leeos
