#include "engine/Logger.h"
#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

namespace
{

struct TempLogDirGuard
{
    std::filesystem::path dir;

    explicit TempLogDirGuard(const std::string& tag)
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = std::filesystem::temp_directory_path()
            / ("leeos_logger_test_" + tag + "_" + std::to_string(stamp));
    }

    ~TempLogDirGuard()
    {
        leeos::Logger::instance().uninstallCrashHandlers();
        leeos::Logger::instance().shutdown();
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    TempLogDirGuard(const TempLogDirGuard&) = delete;
    TempLogDirGuard& operator=(const TempLogDirGuard&) = delete;
};

std::string readFileText(const std::filesystem::path& path)
{
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE("Logger init, formatting, uninitialized no-op, and rotation", "[logger]")
{
    TempLogDirGuard guard("basic");
    auto& logger = leeos::Logger::instance();
    logger.shutdown();

    // Uninitialized calls must be safe no-ops.
    REQUIRE_FALSE(logger.isInitialized());
    logger.logInfo("init", "ignored info");
    logger.logWarn("init", "ignored warn");
    logger.logError("init", "ignored error");
    REQUIRE(logger.logFilePath().empty());

    REQUIRE(logger.init(guard.dir, 3));
    REQUIRE(logger.isInitialized());
    REQUIRE(logger.logFilePath() == guard.dir / "leeosdaw.log");

    logger.logInfo("engine", "started");
    logger.logWarn("audio", "xrun detected");
    logger.logError("plugin", "load failed");

    const std::string content = readFileText(guard.dir / "leeosdaw.log");
    REQUIRE(content.find("[INFO ] [engine] started") != std::string::npos);
    REQUIRE(content.find("[WARN ] [audio] xrun detected") != std::string::npos);
    REQUIRE(content.find("[ERROR] [plugin] load failed") != std::string::npos);

    // Rotate 3 more times with maxRotatedFiles = 3 (keeps .log, .1.log, .2.log).
    REQUIRE(logger.init(guard.dir, 3));
    logger.logInfo("rot", "second");
    REQUIRE(logger.init(guard.dir, 3));
    logger.logInfo("rot", "third");
    REQUIRE(logger.init(guard.dir, 3));
    logger.logInfo("rot", "fourth");

    REQUIRE(std::filesystem::exists(guard.dir / "leeosdaw.log"));
    REQUIRE(std::filesystem::exists(guard.dir / "leeosdaw.1.log"));
    REQUIRE(std::filesystem::exists(guard.dir / "leeosdaw.2.log"));
    REQUIRE_FALSE(std::filesystem::exists(guard.dir / "leeosdaw.3.log"));
}

TEST_CASE("Logger RT event queue is allocation-free and thread-safe", "[logger][rt]")
{
    TempLogDirGuard guard("rt");
    auto& logger = leeos::Logger::instance();
    REQUIRE(logger.init(guard.dir, 3));

    // Drain any leftovers from previous tests in the same process.
    (void)logger.drainRtEvents();

    {
        leeos::test::RtAllocGuard allocGuard;
        const bool pushed = logger.pushRtEvent(
            leeos::RtDiagEvent{leeos::RtDiagKind::CommandQueueFull, 7, 42});
        REQUIRE(pushed);
        REQUIRE(allocGuard.allocations() == 0);
    }

    const size_t drained = logger.drainRtEvents();
    REQUIRE(drained == 1);

    const std::string content = readFileText(guard.dir / "leeosdaw.log");
    REQUIRE(content.find("[WARN ] [rt] CommandQueueFull (code=7, detail=42)") != std::string::npos);

    // Multi-threaded producer/consumer hammer.
    constexpr size_t kTotalEvents = 50000;
    std::atomic<bool> producerDone{false};
    std::atomic<size_t> totalDrained{0};

    std::thread producer([&logger, &producerDone]()
    {
        for (size_t i = 0; i < kTotalEvents; ++i)
        {
            const leeos::RtDiagEvent ev{
                leeos::RtDiagKind::MidiQueueFull,
                static_cast<int32_t>(i & 0x7FFF),
                1
            };
            while (!logger.pushRtEvent(ev))
                std::this_thread::yield();
        }
        producerDone.store(true, std::memory_order_release);
    });

    while (true)
    {
        const size_t n = logger.drainRtEvents();
        totalDrained.fetch_add(n, std::memory_order_relaxed);
        if (producerDone.load(std::memory_order_acquire) && n == 0)
            break;
        if (n == 0)
            std::this_thread::yield();
    }

    producer.join();
    REQUIRE(totalDrained.load() == kTotalEvents);
}

TEST_CASE("Logger crash handler install and uninstall are idempotent", "[logger]")
{
    TempLogDirGuard guard("crash");
    auto& logger = leeos::Logger::instance();
    const auto crashPath = guard.dir / "crash.log";

    logger.installCrashHandlers(crashPath);
    REQUIRE(logger.crashLogFilePath() == crashPath);

    // Repeated install and uninstall should be safe no-ops/clean restores.
    logger.installCrashHandlers(crashPath);
    REQUIRE(logger.crashLogFilePath() == crashPath);

    logger.uninstallCrashHandlers();
    logger.uninstallCrashHandlers();
}

TEST_CASE("Logger logs plugin worker timeout and crash RT diagnostics", "[logger][rt]")
{
    TempLogDirGuard guard("plugin_worker_rt");
    auto& logger = leeos::Logger::instance();
    REQUIRE(logger.init(guard.dir, 3));
    (void)logger.drainRtEvents();

    {
        leeos::test::RtAllocGuard allocGuard;
        REQUIRE(logger.pushRtEvent(
            leeos::RtDiagEvent{leeos::RtDiagKind::PluginWorkerTimeout, 1, 2000}));
        REQUIRE(logger.pushRtEvent(
            leeos::RtDiagEvent{leeos::RtDiagKind::PluginWorkerCrashed, 1, 11}));
        REQUIRE(allocGuard.allocations() == 0);
    }

    REQUIRE(logger.drainRtEvents() == 2);

    const std::string content = readFileText(guard.dir / "leeosdaw.log");
    REQUIRE(content.find("PluginWorkerTimeout (code=1, detail=2000)") != std::string::npos);
    REQUIRE(content.find("PluginWorkerCrashed (code=1, detail=11)") != std::string::npos);
}
