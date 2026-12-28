#include "engine/Logger.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>

#if !defined(_WIN32)
#include <csignal>
#include <cstring>
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace leeos
{
namespace
{

constexpr std::string_view levelTag(LogLevel level) noexcept
{
    switch (level)
    {
        case LogLevel::Info:  return "INFO ";
        case LogLevel::Warn:  return "WARN ";
        case LogLevel::Error: return "ERROR";
        case LogLevel::Crash: return "CRASH";
    }
    return "INFO ";
}

constexpr const char* rtDiagKindName(RtDiagKind kind) noexcept
{
    switch (kind)
    {
        case RtDiagKind::None:             return "None";
        case RtDiagKind::CommandQueueFull: return "CommandQueueFull";
        case RtDiagKind::MidiQueueFull:    return "MidiQueueFull";
        case RtDiagKind::TrashQueueFull:   return "TrashQueueFull";
        case RtDiagKind::RecordingOverrun: return "RecordingOverrun";
        case RtDiagKind::NonFiniteOutput:     return "NonFiniteOutput";
        case RtDiagKind::BlockSizeClamped:    return "BlockSizeClamped";
        case RtDiagKind::PluginWorkerTimeout: return "PluginWorkerTimeout";
        case RtDiagKind::PluginWorkerCrashed: return "PluginWorkerCrashed";
    }
    return "Unknown";
}

#if !defined(_WIN32)
constexpr int kCrashSignals[] = { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL };
constexpr size_t kNumCrashSignals = sizeof(kCrashSignals) / sizeof(kCrashSignals[0]);

char gCrashLogPath[512] = {};
size_t gCrashLogPathLen = 0;
bool gCrashHandlersInstalled = false;
struct sigaction gPrevSigActions[kNumCrashSignals] = {};

const char* signalName(int sig) noexcept
{
    switch (sig)
    {
        case SIGSEGV: return "SIGSEGV";
        case SIGABRT: return "SIGABRT";
        case SIGBUS:  return "SIGBUS";
        case SIGFPE:  return "SIGFPE";
        case SIGILL:  return "SIGILL";
        default:      return "SIGNAL";
    }
}

size_t formatIntToBuffer(int value, char* buf, size_t bufSize) noexcept
{
    if (bufSize == 0)
        return 0;

    char tmp[16];
    size_t tmpLen = 0;
    unsigned int uval = 0;
    bool negative = value < 0;
    if (negative)
        uval = static_cast<unsigned int>(-(value + 1)) + 1u;
    else
        uval = static_cast<unsigned int>(value);

    do
    {
        tmp[tmpLen++] = static_cast<char>('0' + (uval % 10u));
        uval /= 10u;
    } while (uval != 0u && tmpLen < sizeof(tmp));

    size_t outLen = 0;
    if (negative && outLen < bufSize)
        buf[outLen++] = '-';

    while (tmpLen > 0 && outLen < bufSize)
        buf[outLen++] = tmp[--tmpLen];

    return outLen;
}

void writeAll(int fd, const char* data, size_t len) noexcept
{
    size_t written = 0;
    while (written < len)
    {
        const ssize_t n = ::write(fd, data + written, len - written);
        if (n <= 0)
            break;
        written += static_cast<size_t>(n);
    }
}

void crashSignalHandler(int sig) noexcept
{
    if (gCrashLogPathLen > 0)
    {
        const int fd = ::open(gCrashLogPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd >= 0)
        {
            static constexpr const char kBannerPrefix[] = "\n=== CRASH SIGNAL ";
            static constexpr const char kBannerMid[] = " (";
            static constexpr const char kBannerSuffix[] = ") ===\n";

            writeAll(fd, kBannerPrefix, sizeof(kBannerPrefix) - 1);
            const char* name = signalName(sig);
            writeAll(fd, name, ::strlen(name));
            writeAll(fd, kBannerMid, sizeof(kBannerMid) - 1);

            char numBuf[16];
            const size_t numLen = formatIntToBuffer(sig, numBuf, sizeof(numBuf));
            writeAll(fd, numBuf, numLen);
            writeAll(fd, kBannerSuffix, sizeof(kBannerSuffix) - 1);

            void* frames[64];
            const int count = ::backtrace(frames, 64);
            if (count > 0)
                ::backtrace_symbols_fd(frames, count, fd);

            const char newline = '\n';
            writeAll(fd, &newline, 1);
            ::close(fd);
        }
    }

    // SA_RESETHAND restored default disposition, so re-raise to terminate normally.
    std::raise(sig);
}
#endif

} // namespace

Logger& Logger::instance()
{
    static Logger logger;
    return logger;
}

Logger::~Logger()
{
    shutdown();
}

bool Logger::init(const std::filesystem::path& logDir, int maxRotatedFiles)
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (stream_.is_open())
    {
        stream_.flush();
        stream_.close();
    }
    initialized_.store(false, std::memory_order_release);
    logFilePath_.clear();

    std::error_code ec;
    std::filesystem::create_directories(logDir, ec);
    if (ec)
        return false;

    const int keepCount = maxRotatedFiles < 1 ? 1 : maxRotatedFiles;
    const std::filesystem::path basePath = logDir / "leeosdaw.log";

    if (keepCount > 1)
    {
        const std::filesystem::path oldestPath =
            logDir / ("leeosdaw." + std::to_string(keepCount - 1) + ".log");
        std::filesystem::remove(oldestPath, ec);
        ec.clear();

        for (int i = keepCount - 2; i >= 1; --i)
        {
            const std::filesystem::path src =
                logDir / ("leeosdaw." + std::to_string(i) + ".log");
            const std::filesystem::path dst =
                logDir / ("leeosdaw." + std::to_string(i + 1) + ".log");
            if (std::filesystem::exists(src, ec))
            {
                ec.clear();
                std::filesystem::rename(src, dst, ec);
                ec.clear();
            }
        }

        if (std::filesystem::exists(basePath, ec))
        {
            ec.clear();
            const std::filesystem::path firstRotated = logDir / "leeosdaw.1.log";
            std::filesystem::rename(basePath, firstRotated, ec);
            ec.clear();
        }
    }

    stream_.open(basePath, std::ios::out | std::ios::trunc);
    if (!stream_.is_open())
        return false;

    logFilePath_ = basePath;
    initialized_.store(true, std::memory_order_release);
    return true;
}

void Logger::shutdown()
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (stream_.is_open())
    {
        stream_.flush();
        stream_.close();
    }
    initialized_.store(false, std::memory_order_release);
    logFilePath_.clear();
}

bool Logger::isInitialized() const noexcept
{
    return initialized_.load(std::memory_order_acquire);
}

std::filesystem::path Logger::logFilePath() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return logFilePath_;
}

std::filesystem::path Logger::crashLogFilePath() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return crashLogFilePath_;
}

void Logger::log(LogLevel level, std::string_view category, std::string_view message)
{
    if (!initialized_.load(std::memory_order_acquire))
        return;

    const auto now = std::chrono::system_clock::now();
    const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch());
    const auto sec = std::chrono::duration_cast<std::chrono::seconds>(nowMs);
    const auto ms = static_cast<int>((nowMs - sec).count());
    const std::time_t rawTime = std::chrono::system_clock::to_time_t(now);

    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &rawTime);
#else
    localtime_r(&rawTime, &tmBuf);
#endif

    char timestamp[32];
    std::snprintf(timestamp, sizeof(timestamp),
                  "%04d-%02d-%02d %02d:%02d:%02d.%03d",
                  tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec, ms);

    const std::string_view tag = levelTag(level);

    std::lock_guard<std::mutex> lock(mutex_);
    if (!stream_.is_open())
        return;

    stream_ << '[' << timestamp << "] [" << tag << "] [" << category << "] "
            << message << '\n';
    stream_.flush();
}

void Logger::logInfo(std::string_view category, std::string_view message)
{
    log(LogLevel::Info, category, message);
}

void Logger::logWarn(std::string_view category, std::string_view message)
{
    log(LogLevel::Warn, category, message);
}

void Logger::logError(std::string_view category, std::string_view message)
{
    log(LogLevel::Error, category, message);
}

bool Logger::pushRtEvent(const RtDiagEvent& ev) noexcept LEEOS_NONBLOCKING
{
    return rtQueue_.tryPush(ev);
}

size_t Logger::drainRtEvents()
{
    size_t count = 0;
    RtDiagEvent ev{};
    while (rtQueue_.tryPop(ev))
    {
        std::string msg = rtDiagKindName(ev.kind);
        msg += " (code=" + std::to_string(ev.code)
            + ", detail=" + std::to_string(ev.detail) + ")";
        logWarn("rt", msg);
        ++count;
    }
    return count;
}

void Logger::installCrashHandlers(const std::filesystem::path& crashLogPath)
{
    std::lock_guard<std::mutex> lock(mutex_);
    crashLogFilePath_ = crashLogPath;

#if !defined(_WIN32)
    const std::string pathStr = crashLogPath.string();
    const size_t copyLen = pathStr.size() < (sizeof(gCrashLogPath) - 1)
        ? pathStr.size()
        : (sizeof(gCrashLogPath) - 1);
    std::memcpy(gCrashLogPath, pathStr.data(), copyLen);
    gCrashLogPath[copyLen] = '\0';
    gCrashLogPathLen = copyLen;

    if (gCrashHandlersInstalled)
        return;

    struct sigaction sa{};
    sa.sa_handler = crashSignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESETHAND;

    for (size_t i = 0; i < kNumCrashSignals; ++i)
        ::sigaction(kCrashSignals[i], &sa, &gPrevSigActions[i]);

    gCrashHandlersInstalled = true;
#endif
}

void Logger::uninstallCrashHandlers()
{
    std::lock_guard<std::mutex> lock(mutex_);

#if !defined(_WIN32)
    if (gCrashHandlersInstalled)
    {
        for (size_t i = 0; i < kNumCrashSignals; ++i)
            ::sigaction(kCrashSignals[i], &gPrevSigActions[i], nullptr);

        gCrashHandlersInstalled = false;
    }
    gCrashLogPath[0] = '\0';
    gCrashLogPathLen = 0;
#endif
}

} // namespace leeos
