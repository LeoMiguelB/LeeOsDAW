#pragma once

#include "engine/EngineConstants.h"
#include "engine/SpscQueue.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>
#include <type_traits>

namespace leeos
{

enum class LogLevel : uint8_t
{
    Info,
    Warn,
    Error,
    Crash
};

enum class RtDiagKind : uint8_t
{
    None,
    CommandQueueFull,
    MidiQueueFull,
    TrashQueueFull,
    RecordingOverrun,
    NonFiniteOutput,
    BlockSizeClamped,
    PluginWorkerTimeout,
    PluginWorkerCrashed
};

struct RtDiagEvent
{
    RtDiagKind kind = RtDiagKind::None;
    int32_t code = 0;
    int32_t detail = 0;
};

static_assert(std::is_trivially_copyable_v<RtDiagEvent>);

/**
 * @brief 3-layer real-time-safe logger (pure C++20, zero JUCE dependencies).
 *
 * Layer 1: Lock-guarded file logging on non-RT threads with rotation.
 * Layer 2: Wait-free SPSC diagnostic ring buffer for RT audio threads.
 * Layer 3: Async-signal-safe POSIX crash handlers with backtrace capture.
 */
class Logger
{
public:
    static Logger& instance();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    Logger(Logger&&) = delete;
    Logger& operator=(Logger&&) = delete;

    bool init(const std::filesystem::path& logDir, int maxRotatedFiles = 5);
    void shutdown();

    bool isInitialized() const noexcept;
    std::filesystem::path logFilePath() const;
    std::filesystem::path crashLogFilePath() const;

    void log(LogLevel level, std::string_view category, std::string_view message);
    void logInfo(std::string_view category, std::string_view message);
    void logWarn(std::string_view category, std::string_view message);
    void logError(std::string_view category, std::string_view message);

    bool pushRtEvent(const RtDiagEvent& ev) noexcept LEEOS_NONBLOCKING;
    size_t drainRtEvents();

    void installCrashHandlers(const std::filesystem::path& crashLogPath);
    void uninstallCrashHandlers();

private:
    Logger() = default;
    ~Logger();

    mutable std::mutex mutex_;
    std::atomic<bool> initialized_{false};
    std::ofstream stream_;
    std::filesystem::path logFilePath_;
    std::filesystem::path crashLogFilePath_;
    SpscQueue<RtDiagEvent, 256> rtQueue_;
};

} // namespace leeos
