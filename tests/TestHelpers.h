#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <new>

#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#if defined(__has_feature)
#if !__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer)
#define LEEOS_ENABLE_ALLOC_TRAP 1
#endif
#else
#define LEEOS_ENABLE_ALLOC_TRAP 1
#endif
#endif

namespace leeos::test
{

#if defined(LEEOS_ENABLE_ALLOC_TRAP)
inline constexpr bool kAllocTrapActive = true;

inline thread_local bool g_allocTrapEnabled = false;
inline thread_local std::size_t g_allocCount = 0;

class RtAllocGuard
{
public:
    RtAllocGuard() noexcept
        : prevEnabled_(g_allocTrapEnabled)
        , prevCount_(g_allocCount)
    {
        g_allocTrapEnabled = true;
        g_allocCount = 0;
    }

    ~RtAllocGuard() noexcept
    {
        g_allocTrapEnabled = prevEnabled_;
        g_allocCount = prevCount_;
    }

    RtAllocGuard(const RtAllocGuard&) = delete;
    RtAllocGuard& operator=(const RtAllocGuard&) = delete;

    std::size_t allocations() const noexcept
    {
        return g_allocCount;
    }

private:
    bool prevEnabled_ = false;
    std::size_t prevCount_ = 0;
};
#else
inline constexpr bool kAllocTrapActive = false;

class RtAllocGuard
{
public:
    RtAllocGuard() noexcept = default;
    ~RtAllocGuard() noexcept = default;
    RtAllocGuard(const RtAllocGuard&) = delete;
    RtAllocGuard& operator=(const RtAllocGuard&) = delete;

    std::size_t allocations() const noexcept
    {
        return 0;
    }
};
#endif

inline bool isBufferFinite(const float* data, int numSamples) noexcept
{
    if (data == nullptr || numSamples < 0)
        return false;

    for (int i = 0; i < numSamples; ++i)
    {
        if (!std::isfinite(data[i]))
            return false;
    }
    return true;
}

inline void assertBufferFinite(const float* left, const float* right, int numSamples)
{
    REQUIRE(isBufferFinite(left, numSamples));
    REQUIRE(isBufferFinite(right, numSamples));
}

} // namespace leeos::test

