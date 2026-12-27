#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHelpers.h"
#include "engine/AudioTypes.h"
#include "engine/EngineConstants.h"
#include "engine/EngineTelemetry.h"
#include "engine/OnePoleSmoother.h"
#include "engine/SpscQueue.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <thread>
#include <vector>

namespace
{

int nonblockingSmokeFunction(int x) noexcept LEEOS_NONBLOCKING
{
    return x * 2 + 1;
}

} // namespace

TEST_CASE("RtAllocGuard detects heap allocations and passes clean nonblocking code", "[foundation][rt]")
{
    std::size_t cleanAllocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        volatile int result = nonblockingSmokeFunction(21);
        (void)result;
        cleanAllocs = guard.allocations();
    }
    REQUIRE(cleanAllocs == 0);

    if constexpr (leeos::test::kAllocTrapActive)
    {
        std::size_t dirtyAllocs = 0;
        {
            leeos::test::RtAllocGuard guard;
            int* volatile ptr = new int[64];
            ptr[0] = 42;
            delete[] ptr;
            dirtyAllocs = guard.allocations();
        }
        REQUIRE(dirtyAllocs > 0);
    }
}

TEST_CASE("isBufferFinite and assertBufferFinite validate finite audio buffers", "[foundation][rt]")
{
    std::array<float, 4> left{0.0f, 0.5f, -0.5f, 1.0f};
    std::array<float, 4> right{0.0f, -0.25f, 0.25f, -1.0f};
    leeos::test::assertBufferFinite(left.data(), right.data(), 4);

    std::array<float, 2> nanBuf{0.0f, std::numeric_limits<float>::quiet_NaN()};
    std::array<float, 2> infBuf{0.0f, std::numeric_limits<float>::infinity()};
    REQUIRE_FALSE(leeos::test::isBufferFinite(nanBuf.data(), 2));
    REQUIRE_FALSE(leeos::test::isBufferFinite(infBuf.data(), 2));
}

TEST_CASE("SpscQueue single-threaded FIFO, wraparound, full, and empty behavior", "[foundation][spsc]")
{
    leeos::SpscQueue<leeos::AudioCommand, 4> queue;
    REQUIRE(queue.empty());
    REQUIRE(queue.sizeApprox() == 0);

    // Capacity 4 ring buffer holds 3 items (1 slot distinguishes full vs empty).
    for (int i = 0; i < 3; ++i)
    {
        leeos::AudioCommand cmd;
        cmd.intValue = i;
        REQUIRE(queue.tryPush(cmd));
    }

    leeos::AudioCommand extra;
    extra.intValue = 99;
    REQUIRE_FALSE(queue.tryPush(extra));
    REQUIRE(queue.sizeApprox() == 3);

    for (int i = 0; i < 3; ++i)
    {
        leeos::AudioCommand out;
        REQUIRE(queue.tryPop(out));
        REQUIRE(out.intValue == i);
    }

    REQUIRE(queue.empty());
    leeos::AudioCommand dummy;
    REQUIRE_FALSE(queue.tryPop(dummy));

    // Wraparound check
    for (int round = 0; round < 10; ++round)
    {
        leeos::AudioCommand in;
        in.intValue = round;
        REQUIRE(queue.tryPush(in));

        leeos::AudioCommand out;
        REQUIRE(queue.tryPop(out));
        REQUIRE(out.intValue == round);
    }
}

TEST_CASE("SpscQueue multi-threaded producer/consumer hammer test", "[foundation][spsc]")
{
    constexpr int kNumItems = 200000;
    leeos::SpscQueue<leeos::AudioCommand, leeos::kCommandQueueCapacity> queue;

    std::thread producer([&]() {
        for (int i = 0; i < kNumItems; ++i)
        {
            leeos::AudioCommand cmd;
            cmd.type = leeos::AudioCommandType::SetChannelSteps;
            cmd.intValue = i;
            while (!queue.tryPush(cmd))
                std::this_thread::yield();
        }
    });

    int expected = 0;
    std::thread consumer([&]() {
        leeos::AudioCommand cmd;
        while (expected < kNumItems)
        {
            if (queue.tryPop(cmd))
            {
                REQUIRE(cmd.intValue == expected);
                ++expected;
            }
            else
            {
                std::this_thread::yield();
            }
        }
    });

    producer.join();
    consumer.join();
    REQUIRE(expected == kNumItems);
    REQUIRE(queue.empty());
}

TEST_CASE("OnePoleSmoother monotonic step response reaches >99% after 5*tau", "[foundation][dsp]")
{
    constexpr double kSampleRate = 48000.0;
    constexpr double kTauMs = 7.0;
    leeos::OnePoleSmoother smoother;
    smoother.prepare(kSampleRate, kTauMs);
    smoother.reset(0.0f);
    smoother.setTarget(1.0f);

    REQUIRE(smoother.isSmoothing());

    const int fiveTauSamples = static_cast<int>(std::ceil(5.0 * kSampleRate * (kTauMs * 0.001)));
    float prev = smoother.current();
    for (int i = 0; i < fiveTauSamples; ++i)
    {
        const float nextVal = smoother.next();
        REQUIRE(nextVal >= prev);
        REQUIRE(nextVal <= 1.0f);
        prev = nextVal;
    }

    REQUIRE(smoother.current() > 0.99f);
}

TEST_CASE("EngineTelemetry atomics are lock-free and reset/readback works", "[foundation][telemetry]")
{
    leeos::EngineTelemetry telemetry;
    REQUIRE(telemetry.playheadTick.is_lock_free());
    REQUIRE(telemetry.currentStep.is_lock_free());
    REQUIRE(telemetry.currentBar.is_lock_free());
    REQUIRE(telemetry.currentBeat.is_lock_free());
    REQUIRE(telemetry.isPlaying.is_lock_free());
    REQUIRE(telemetry.cpuLoad.is_lock_free());

    telemetry.playheadTick.store(480.0, std::memory_order_relaxed);
    telemetry.currentStep.store(2, std::memory_order_relaxed);
    telemetry.currentBar.store(3, std::memory_order_relaxed);
    telemetry.currentBeat.store(4, std::memory_order_relaxed);
    telemetry.isPlaying.store(true, std::memory_order_relaxed);
    telemetry.cpuLoad.store(0.25f, std::memory_order_relaxed);
    telemetry.peakLeft[0].store(0.75f, std::memory_order_relaxed);
    telemetry.peakRight[0].store(0.5f, std::memory_order_relaxed);

    REQUIRE(telemetry.playheadTick.load(std::memory_order_relaxed) == Catch::Approx(480.0));
    REQUIRE(telemetry.currentStep.load(std::memory_order_relaxed) == 2);
    REQUIRE(telemetry.currentBar.load(std::memory_order_relaxed) == 3);
    REQUIRE(telemetry.currentBeat.load(std::memory_order_relaxed) == 4);
    REQUIRE(telemetry.isPlaying.load(std::memory_order_relaxed));
    REQUIRE(telemetry.cpuLoad.load(std::memory_order_relaxed) == Catch::Approx(0.25f));
    REQUIRE(telemetry.peakLeft[0].load(std::memory_order_relaxed) == Catch::Approx(0.75f));
    REQUIRE(telemetry.peakRight[0].load(std::memory_order_relaxed) == Catch::Approx(0.5f));

    telemetry.reset();
    REQUIRE(telemetry.playheadTick.load(std::memory_order_relaxed) == Catch::Approx(0.0));
    REQUIRE(telemetry.currentStep.load(std::memory_order_relaxed) == 0);
    REQUIRE(telemetry.currentBar.load(std::memory_order_relaxed) == 1);
    REQUIRE(telemetry.currentBeat.load(std::memory_order_relaxed) == 1);
    REQUIRE_FALSE(telemetry.isPlaying.load(std::memory_order_relaxed));
    REQUIRE(telemetry.cpuLoad.load(std::memory_order_relaxed) == Catch::Approx(0.0f));
    REQUIRE(telemetry.peakLeft[0].load(std::memory_order_relaxed) == Catch::Approx(0.0f));
    REQUIRE(telemetry.peakRight[0].load(std::memory_order_relaxed) == Catch::Approx(0.0f));
}
