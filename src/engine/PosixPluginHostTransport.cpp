#include "engine/PosixPluginHostTransport.h"

#if !defined(_WIN32)

#include <atomic>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <linux/futex.h>
#include <poll.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace leeos
{
namespace
{

constexpr int kSpinIterations = 64;

inline void cpuPause() noexcept
{
#if defined(__x86_64__) || defined(_M_X64)
    asm volatile("pause" ::: "memory");
#elif defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#endif
}

inline int futexWaitBitsetShared(uint32_t* addr,
                                 uint32_t expected,
                                 const struct timespec* absDeadline) noexcept
{
    return static_cast<int>(::syscall(SYS_futex,
                                      addr,
                                      FUTEX_WAIT_BITSET,
                                      expected,
                                      absDeadline,
                                      nullptr,
                                      FUTEX_BITSET_MATCH_ANY));
}

inline int futexWakeShared(uint32_t* addr, int numWaiters) noexcept
{
    return static_cast<int>(::syscall(SYS_futex,
                                      addr,
                                      FUTEX_WAKE,
                                      numWaiters,
                                      nullptr,
                                      nullptr,
                                      0));
}

inline struct timespec computeAbsDeadline(uint64_t timeoutNs) noexcept
{
    struct timespec ts{};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    const uint64_t totalNs = static_cast<uint64_t>(ts.tv_nsec) + timeoutNs;
    ts.tv_sec += static_cast<time_t>(totalNs / 1'000'000'000ull);
    ts.tv_nsec = static_cast<long>(totalNs % 1'000'000'000ull);
    return ts;
}

inline bool isPastDeadline(const struct timespec& deadline) noexcept
{
    struct timespec now{};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec > deadline.tv_sec) ||
           (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec);
}

int remainingMs(const struct timespec& deadline) noexcept
{
    struct timespec now{};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec > deadline.tv_sec ||
        (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec))
    {
        return 0;
    }
    const int64_t secDiff = static_cast<int64_t>(deadline.tv_sec - now.tv_sec);
    const int64_t nsecDiff = static_cast<int64_t>(deadline.tv_nsec - now.tv_nsec);
    const int64_t ms = secDiff * 1000 + (nsecDiff + 999'999) / 1'000'000;
    return ms > 0 ? static_cast<int>(ms) : 0;
}

bool writeAllFd(int fd, const void* data, size_t len) noexcept
{
    const auto* ptr = reinterpret_cast<const uint8_t*>(data);
    size_t written = 0u;
    while (written < len)
    {
        const ssize_t n = ::send(fd, ptr + written, len - written, MSG_NOSIGNAL);
        if (n > 0)
        {
            written += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        return false;
    }
    return true;
}

bool readAllFd(int fd, void* data, size_t len, int timeoutMs) noexcept
{
    auto* ptr = reinterpret_cast<uint8_t*>(data);
    size_t got = 0u;
    const bool infinite = (timeoutMs < 0);
    const struct timespec deadline = infinite
        ? timespec{}
        : computeAbsDeadline(static_cast<uint64_t>(timeoutMs) * 1'000'000ull);

    while (got < len)
    {
        const int waitMs = infinite ? -1 : remainingMs(deadline);
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, waitMs);
        if (pr < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (pr == 0)
            return false;
        if ((pfd.revents & (POLLERR | POLLNVAL)) != 0)
            return false;
        if ((pfd.revents & POLLIN) == 0)
        {
            if ((pfd.revents & POLLHUP) != 0)
                return false;
            continue;
        }

        const ssize_t n = ::recv(fd, ptr + got, len - got, 0);
        if (n > 0)
        {
            got += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        return false; // EOF or error
    }
    return true;
}

bool sendFdOverSocket(int sockFd, int fdToSend) noexcept
{
    char marker = 'M';
    struct iovec iov{};
    iov.iov_base = &marker;
    iov.iov_len = 1u;

    alignas(struct cmsghdr) char cmsgBuf[CMSG_SPACE(sizeof(int))] = {};
    struct msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cmsgBuf;
    msg.msg_controllen = sizeof(cmsgBuf);

    struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(cmsg), &fdToSend, sizeof(int));

    while (true)
    {
        const ssize_t n = ::sendmsg(sockFd, &msg, MSG_NOSIGNAL);
        if (n == 1)
            return true;
        if (n < 0 && errno == EINTR)
            continue;
        return false;
    }
}

} // namespace

PosixPluginHostTransport::~PosixPluginHostTransport()
{
    terminate();
}

void PosixPluginHostTransport::setError(std::string err)
{
    std::lock_guard<std::mutex> lock(errorMutex_);
    lastError_ = std::move(err);
}

std::string PosixPluginHostTransport::lastError() const
{
    std::lock_guard<std::mutex> lock(errorMutex_);
    return lastError_;
}

uint32_t PosixPluginHostTransport::maxSlots() const noexcept
{
    return maxSlots_;
}

ShmWorkerHeader* PosixPluginHostTransport::workerHeader() noexcept
{
    return reinterpret_cast<ShmWorkerHeader*>(shmPtr_);
}

ShmSlotHeader* PosixPluginHostTransport::slot(uint32_t slotIndex) noexcept
{
    return shmSlotAt(workerHeader(), slotIndex);
}

int32_t PosixPluginHostTransport::lastExitStatus() const noexcept
{
    return exitStatus_.load(std::memory_order_acquire);
}

bool PosixPluginHostTransport::spawn(const TransportSpawnConfig& config)
{
    terminate();

    if (config.executablePath.empty())
    {
        setError("Worker executable path is empty");
        return false;
    }
    if (config.maxSlots == 0u || config.maxSlots > kMaxSandboxSlotsPerWorker)
    {
        setError("Worker maxSlots out of range");
        return false;
    }
    if (::access(config.executablePath.c_str(), X_OK) != 0)
    {
        setError("Worker executable not runnable: " + config.executablePath);
        return false;
    }

    const size_t totalBytes = computeShmTotalBytes(config.maxSlots);
    const int shmFd = ::memfd_create("leeos_plugin_shm", MFD_CLOEXEC);
    if (shmFd < 0)
    {
        setError(std::string("memfd_create failed: ") + std::strerror(errno));
        return false;
    }
    if (::ftruncate(shmFd, static_cast<off_t>(totalBytes)) != 0)
    {
        setError(std::string("ftruncate failed: ") + std::strerror(errno));
        ::close(shmFd);
        return false;
    }

    void* shmPtr = ::mmap(nullptr, totalBytes, PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
    if (shmPtr == MAP_FAILED)
    {
        setError(std::string("mmap failed: ") + std::strerror(errno));
        ::close(shmFd);
        return false;
    }
    std::memset(shmPtr, 0, totalBytes);

    auto* hdr = reinterpret_cast<ShmWorkerHeader*>(shmPtr);
    hdr->magic = kPluginHostMagic;
    hdr->protocolVersion = kPluginHostProtocolVersion;
    hdr->maxSlots = config.maxSlots;
    hdr->globalReqSeq = 0u;
    hdr->workerStop = 0u;

    for (uint32_t i = 0; i < config.maxSlots; ++i)
    {
        auto* s = shmSlotAt(hdr, i);
        s->state = static_cast<uint32_t>(ShmSlotState::Idle);
    }

    int sv[2] = {-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0)
    {
        setError(std::string("socketpair failed: ") + std::strerror(errno));
        ::munmap(shmPtr, totalBytes);
        ::close(shmFd);
        return false;
    }

    // Prepare argv before fork() so the child does zero heap allocations after fork().
    std::string fdArg = std::to_string(sv[1]);
    std::string slotsArg = std::to_string(config.maxSlots);
    std::vector<std::string> argStrings;
    argStrings.reserve(5u + config.extraArgs.size());
    argStrings.push_back(config.executablePath);
    argStrings.push_back("--control-fd");
    argStrings.push_back(fdArg);
    argStrings.push_back("--max-slots");
    argStrings.push_back(slotsArg);
    for (const auto& extra : config.extraArgs)
        argStrings.push_back(extra);

    std::vector<char*> argv;
    argv.reserve(argStrings.size() + 1u);
    for (auto& s : argStrings)
        argv.push_back(s.data());
    argv.push_back(nullptr);

    const pid_t parentPid = ::getpid();
    const pid_t pid = ::fork();
    if (pid < 0)
    {
        setError(std::string("fork failed: ") + std::strerror(errno));
        ::close(sv[0]);
        ::close(sv[1]);
        ::munmap(shmPtr, totalBytes);
        ::close(shmFd);
        return false;
    }

    if (pid == 0)
    {
        // Child process: terminate automatically if parent DAW dies unexpectedly.
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != parentPid)
            ::_exit(1);

        ::close(sv[0]);
        ::close(shmFd);

        // Ensure control socket FD stays open across execv.
        const int fdFlags = ::fcntl(sv[1], F_GETFD);
        if (fdFlags >= 0)
            ::fcntl(sv[1], F_SETFD, fdFlags & ~FD_CLOEXEC);

        ::execv(config.executablePath.c_str(), argv.data());
        ::_exit(127);
    }

    // Parent process.
    ::close(sv[1]);

    {
        std::lock_guard<std::mutex> lock(controlMutex_);
        controlFd_ = sv[0];
        shmFd_ = shmFd;
        shmPtr_ = shmPtr;
        shmBytes_ = totalBytes;
        maxSlots_ = config.maxSlots;
        childPid_.store(static_cast<int>(pid), std::memory_order_release);
        exitStatus_.store(0, std::memory_order_release);
        dead_.store(false, std::memory_order_release);
    }

    // Pass memfd handle over SCM_RIGHTS and wait for worker ready marker ('R').
    if (!sendFdOverSocket(sv[0], shmFd))
    {
        setError("Failed to send shared memory FD to plugin worker");
        terminate();
        return false;
    }

    char readyByte = 0;
    if (!readAllFd(sv[0], &readyByte, 1u, 5000) || readyByte != 'R')
    {
        setError("Plugin worker failed to send ready handshake");
        terminate();
        return false;
    }

    setError({});
    return true;
}

bool PosixPluginHostTransport::checkChildExitedLocked() noexcept
{
    const int pid = childPid_.load(std::memory_order_acquire);
    if (pid <= 0)
    {
        dead_.store(true, std::memory_order_release);
        return true;
    }

    int status = 0;
    const pid_t res = ::waitpid(static_cast<pid_t>(pid), &status, WNOHANG);
    if (res == static_cast<pid_t>(pid))
    {
        int32_t code = 0;
        if (WIFSIGNALED(status))
            code = WTERMSIG(status);
        else if (WIFEXITED(status))
            code = WEXITSTATUS(status);
        exitStatus_.store(code, std::memory_order_release);
        childPid_.store(-1, std::memory_order_release);
        dead_.store(true, std::memory_order_release);
        return true;
    }
    if (res < 0 && errno == ECHILD)
    {
        childPid_.store(-1, std::memory_order_release);
        dead_.store(true, std::memory_order_release);
        return true;
    }

    if (controlFd_ >= 0)
    {
        struct pollfd pfd{};
        pfd.fd = controlFd_;
        pfd.events = 0;
        const int pr = ::poll(&pfd, 1, 0);
        if (pr > 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0)
        {
            dead_.store(true, std::memory_order_release);
            // Opportunistically reap if child already exited.
            const pid_t reap = ::waitpid(static_cast<pid_t>(pid), &status, WNOHANG);
            if (reap == static_cast<pid_t>(pid))
            {
                const int32_t code = WIFSIGNALED(status)
                    ? WTERMSIG(status)
                    : (WIFEXITED(status) ? WEXITSTATUS(status) : -1);
                exitStatus_.store(code, std::memory_order_release);
                childPid_.store(-1, std::memory_order_release);
            }
            return true;
        }
    }

    return false;
}

bool PosixPluginHostTransport::isProcessAlive() noexcept
{
    if (dead_.load(std::memory_order_acquire))
    {
        // Still try to reap zombie if childPid_ has not been reaped yet.
        const int pid = childPid_.load(std::memory_order_acquire);
        if (pid > 0)
        {
            int status = 0;
            if (::waitpid(static_cast<pid_t>(pid), &status, WNOHANG) == static_cast<pid_t>(pid))
            {
                const int32_t code = WIFSIGNALED(status)
                    ? WTERMSIG(status)
                    : (WIFEXITED(status) ? WEXITSTATUS(status) : -1);
                exitStatus_.store(code, std::memory_order_release);
                childPid_.store(-1, std::memory_order_release);
            }
        }
        return false;
    }

    const int pid = childPid_.load(std::memory_order_acquire);
    if (pid <= 0)
    {
        dead_.store(true, std::memory_order_release);
        return false;
    }

    int status = 0;
    const pid_t res = ::waitpid(static_cast<pid_t>(pid), &status, WNOHANG);
    if (res == static_cast<pid_t>(pid))
    {
        const int32_t code = WIFSIGNALED(status)
            ? WTERMSIG(status)
            : (WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        exitStatus_.store(code, std::memory_order_release);
        childPid_.store(-1, std::memory_order_release);
        dead_.store(true, std::memory_order_release);
        return false;
    }
    if (res < 0 && errno == ECHILD)
    {
        childPid_.store(-1, std::memory_order_release);
        dead_.store(true, std::memory_order_release);
        return false;
    }

    if (controlFd_ >= 0)
    {
        struct pollfd pfd{};
        pfd.fd = controlFd_;
        pfd.events = 0;
        const int pr = ::poll(&pfd, 1, 0);
        if (pr > 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0)
        {
            dead_.store(true, std::memory_order_release);
            return false;
        }
    }

    return true;
}

void PosixPluginHostTransport::closeResourcesLocked() noexcept
{
    if (controlFd_ >= 0)
    {
        ::close(controlFd_);
        controlFd_ = -1;
    }
    if (shmPtr_ != nullptr && shmBytes_ > 0u)
    {
        ::munmap(shmPtr_, shmBytes_);
        shmPtr_ = nullptr;
        shmBytes_ = 0u;
    }
    if (shmFd_ >= 0)
    {
        ::close(shmFd_);
        shmFd_ = -1;
    }
    maxSlots_ = 0u;
}

void PosixPluginHostTransport::terminate()
{
    int pidToReap = -1;
    {
        std::lock_guard<std::mutex> lock(controlMutex_);
        if (auto* hdr = workerHeader())
        {
            std::atomic_ref<uint32_t>(hdr->workerStop).store(1u, std::memory_order_release);
            const uint32_t nextGlobal =
                std::atomic_ref<uint32_t>(hdr->globalReqSeq).fetch_add(1u, std::memory_order_acq_rel) + 1u;
            (void)nextGlobal;
            futexWakeShared(&hdr->globalReqSeq, 1);
        }

        if (controlFd_ >= 0 && !dead_.load(std::memory_order_acquire))
        {
            ControlMsgHeader hdr{};
            hdr.kind = ControlMsgKind::Shutdown;
            (void)writeAllFd(controlFd_, &hdr, sizeof(hdr));
        }

        pidToReap = childPid_.exchange(-1, std::memory_order_acq_rel);
        dead_.store(true, std::memory_order_release);
        closeResourcesLocked();
    }

    if (pidToReap > 0)
    {
        int status = 0;
        const struct timespec termDeadline = computeAbsDeadline(250'000'000ull); // 250 ms
        bool reaped = false;
        while (!isPastDeadline(termDeadline))
        {
            const pid_t r = ::waitpid(static_cast<pid_t>(pidToReap), &status, WNOHANG);
            if (r == static_cast<pid_t>(pidToReap) || (r < 0 && errno == ECHILD))
            {
                reaped = true;
                break;
            }
            struct timespec sleepTs{0, 5'000'000L}; // 5 ms
            ::nanosleep(&sleepTs, nullptr);
        }

        if (!reaped)
        {
            ::kill(static_cast<pid_t>(pidToReap), SIGTERM);
            const struct timespec killDeadline = computeAbsDeadline(250'000'000ull);
            while (!isPastDeadline(killDeadline))
            {
                const pid_t r = ::waitpid(static_cast<pid_t>(pidToReap), &status, WNOHANG);
                if (r == static_cast<pid_t>(pidToReap) || (r < 0 && errno == ECHILD))
                {
                    reaped = true;
                    break;
                }
                struct timespec sleepTs{0, 5'000'000L};
                ::nanosleep(&sleepTs, nullptr);
            }
        }

        if (!reaped)
        {
            ::kill(static_cast<pid_t>(pidToReap), SIGKILL);
            while (::waitpid(static_cast<pid_t>(pidToReap), &status, 0) < 0 && errno == EINTR)
            {
            }
        }
    }
}

RtWaitStatus PosixPluginHostTransport::signalAndWaitRt(uint32_t slotIndex,
                                                       uint32_t reqSeq,
                                                       uint64_t timeoutNs) noexcept
{
    if (dead_.load(std::memory_order_acquire))
        return RtWaitStatus::Crashed;

    ShmWorkerHeader* hdr = workerHeader();
    ShmSlotHeader* s = slot(slotIndex);
    if (hdr == nullptr || s == nullptr)
        return RtWaitStatus::Crashed;

    std::atomic_ref<uint32_t> slotReq(s->reqSeq);
    std::atomic_ref<uint32_t> slotAck(s->ackSeq);
    std::atomic_ref<uint32_t> slotState(s->state);
    std::atomic_ref<uint32_t> globalReq(hdr->globalReqSeq);
    std::atomic_ref<uint32_t> workerStop(hdr->workerStop);

    slotReq.store(reqSeq, std::memory_order_release);
    globalReq.fetch_add(1u, std::memory_order_release);
    futexWakeShared(&hdr->globalReqSeq, 1);

    for (int i = 0; i < kSpinIterations; ++i)
    {
        if (slotAck.load(std::memory_order_acquire) == reqSeq)
            return RtWaitStatus::Ok;
        if (dead_.load(std::memory_order_acquire) ||
            workerStop.load(std::memory_order_acquire) != 0u ||
            slotState.load(std::memory_order_acquire) == static_cast<uint32_t>(ShmSlotState::Crashed))
        {
            return RtWaitStatus::Crashed;
        }
        cpuPause();
    }

    const struct timespec deadline = computeAbsDeadline(timeoutNs);
    while (true)
    {
        const uint32_t observedAck = slotAck.load(std::memory_order_acquire);
        if (observedAck == reqSeq)
            return RtWaitStatus::Ok;

        if (dead_.load(std::memory_order_acquire) ||
            workerStop.load(std::memory_order_acquire) != 0u ||
            slotState.load(std::memory_order_acquire) == static_cast<uint32_t>(ShmSlotState::Crashed))
        {
            return RtWaitStatus::Crashed;
        }

        if (isPastDeadline(deadline))
            return RtWaitStatus::Timeout;

        const int rc = futexWaitBitsetShared(&s->ackSeq, observedAck, &deadline);
        if (rc < 0)
        {
            if (errno == ETIMEDOUT)
            {
                if (dead_.load(std::memory_order_acquire) ||
                    workerStop.load(std::memory_order_acquire) != 0u ||
                    slotState.load(std::memory_order_acquire) == static_cast<uint32_t>(ShmSlotState::Crashed))
                {
                    return RtWaitStatus::Crashed;
                }
                return RtWaitStatus::Timeout;
            }
            if (errno == EAGAIN || errno == EINTR)
                continue;
            return RtWaitStatus::Timeout;
        }
    }
}

bool PosixPluginHostTransport::sendControl(const ControlMessage& msg)
{
    std::lock_guard<std::mutex> lock(controlMutex_);
    if (controlFd_ < 0 || checkChildExitedLocked())
        return false;

    if (msg.payload.size() > kMaxControlPayloadBytes)
    {
        setError("Control payload exceeds maximum size");
        return false;
    }

    ControlMsgHeader hdr = msg.header;
    hdr.magic = kPluginHostMagic;
    hdr.protocolVersion = kPluginHostProtocolVersion;
    hdr.payloadBytes = static_cast<uint32_t>(msg.payload.size());

    if (!writeAllFd(controlFd_, &hdr, sizeof(hdr)))
    {
        dead_.store(true, std::memory_order_release);
        setError("Failed to write control message header");
        return false;
    }
    if (!msg.payload.empty() && !writeAllFd(controlFd_, msg.payload.data(), msg.payload.size()))
    {
        dead_.store(true, std::memory_order_release);
        setError("Failed to write control message payload");
        return false;
    }
    return true;
}

bool PosixPluginHostTransport::recvControl(ControlMessage& out, int timeoutMs)
{
    std::lock_guard<std::mutex> lock(controlMutex_);
    if (controlFd_ < 0)
        return false;

    ControlMsgHeader hdr{};
    if (!readAllFd(controlFd_, &hdr, sizeof(hdr), timeoutMs))
    {
        (void)checkChildExitedLocked();
        return false;
    }

    if (hdr.magic != kPluginHostMagic ||
        hdr.protocolVersion != kPluginHostProtocolVersion ||
        hdr.payloadBytes > kMaxControlPayloadBytes)
    {
        setError("Invalid control message header from worker");
        dead_.store(true, std::memory_order_release);
        return false;
    }

    out.header = hdr;
    out.payload.resize(hdr.payloadBytes);
    if (hdr.payloadBytes > 0u && !readAllFd(controlFd_, out.payload.data(), hdr.payloadBytes, timeoutMs))
    {
        (void)checkChildExitedLocked();
        return false;
    }
    return true;
}

bool PosixPluginHostTransport::pollControl(ControlMessage& out)
{
    std::lock_guard<std::mutex> lock(controlMutex_);
    if (controlFd_ < 0)
        return false;

    struct pollfd pfd{};
    pfd.fd = controlFd_;
    pfd.events = POLLIN;
    const int pr = ::poll(&pfd, 1, 0);
    if (pr <= 0)
    {
        (void)checkChildExitedLocked();
        return false;
    }
    if ((pfd.revents & POLLIN) == 0)
    {
        if ((pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0)
            (void)checkChildExitedLocked();
        return false;
    }

    ControlMsgHeader hdr{};
    if (!readAllFd(controlFd_, &hdr, sizeof(hdr), 100))
    {
        (void)checkChildExitedLocked();
        return false;
    }
    if (hdr.magic != kPluginHostMagic ||
        hdr.protocolVersion != kPluginHostProtocolVersion ||
        hdr.payloadBytes > kMaxControlPayloadBytes)
    {
        setError("Invalid control message header from worker");
        dead_.store(true, std::memory_order_release);
        return false;
    }

    out.header = hdr;
    out.payload.resize(hdr.payloadBytes);
    if (hdr.payloadBytes > 0u && !readAllFd(controlFd_, out.payload.data(), hdr.payloadBytes, 500))
    {
        (void)checkChildExitedLocked();
        return false;
    }
    return true;
}

} // namespace leeos

#endif // !defined(_WIN32)
