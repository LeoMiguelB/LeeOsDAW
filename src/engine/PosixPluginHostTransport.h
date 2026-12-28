#pragma once

#include "engine/IPluginHostTransport.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace leeos
{

/**
 * @brief Linux/POSIX out-of-process transport implementing IPluginHostTransport.
 *
 * Uses memfd_create + mmap shared memory passed via SCM_RIGHTS over an anonymous
 * AF_UNIX SOCK_STREAM socketpair (supporting arbitrary multi-MB plugin state blobs),
 * cross-process SYS_futex (FUTEX_WAIT_BITSET with CLOCK_MONOTONIC deadline), and
 * fork/execv with PR_SET_PDEATHSIG(SIGTERM) so workers terminate if the DAW dies.
 *
 * Future Windows port implements the same IPluginHostTransport interface in
 * Win32PluginHostTransport.cpp using CreateFileMappingW, WaitOnAddress, Named Pipes,
 * CreateProcessW, and AvSetMmThreadCharacteristicsW("Pro Audio").
 */
class PosixPluginHostTransport final : public IPluginHostTransport
{
public:
    PosixPluginHostTransport() = default;
    ~PosixPluginHostTransport() override;

    PosixPluginHostTransport(const PosixPluginHostTransport&) = delete;
    PosixPluginHostTransport& operator=(const PosixPluginHostTransport&) = delete;

    bool spawn(const TransportSpawnConfig& config) override;
    void terminate() override;
    bool isProcessAlive() noexcept override;
    int32_t lastExitStatus() const noexcept override;
    std::string lastError() const override;

    uint32_t maxSlots() const noexcept override;
    ShmWorkerHeader* workerHeader() noexcept override;
    ShmSlotHeader* slot(uint32_t slotIndex) noexcept override;

    RtWaitStatus signalAndWaitRt(uint32_t slotIndex,
                                 uint32_t reqSeq,
                                 uint64_t timeoutNs) noexcept override;

    bool sendControl(const ControlMessage& msg) override;
    bool recvControl(ControlMessage& out, int timeoutMs) override;
    bool pollControl(ControlMessage& out) override;

    int childPid() const noexcept { return static_cast<int>(childPid_.load(std::memory_order_acquire)); }

private:
    bool checkChildExitedLocked() noexcept;
    void closeResourcesLocked() noexcept;
    void setError(std::string err);

    std::atomic<int> childPid_{-1};
    std::atomic<bool> dead_{true};
    std::atomic<int32_t> exitStatus_{0};

    int controlFd_ = -1;
    int shmFd_ = -1;
    void* shmPtr_ = nullptr;
    size_t shmBytes_ = 0u;
    uint32_t maxSlots_ = 0u;

    mutable std::mutex controlMutex_;
    mutable std::mutex errorMutex_;
    std::string lastError_;
};

} // namespace leeos
