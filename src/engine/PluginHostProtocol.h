#pragma once

#include "engine/EngineConstants.h"
#include "engine/PluginNode.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace leeos
{

inline constexpr uint32_t kPluginHostMagic = 0x4C4F5048u; // "LOPH"
inline constexpr uint32_t kPluginHostProtocolVersion = 1u;
inline constexpr uint32_t kMaxSandboxSlotsPerWorker = 32u;
inline constexpr uint32_t kMaxSandboxParams = 256u;
inline constexpr uint32_t kMaxSandboxEvents = 128u;
inline constexpr uint64_t kLiveRtTimeoutNs = 2'000'000ull;       // 2 ms (default floor)
inline constexpr uint64_t kMinLiveRtTimeoutNs = 2'000'000ull;    // 2 ms
inline constexpr uint64_t kMaxLiveRtTimeoutNs = 18'000'000ull;   // 18 ms
inline constexpr uint64_t kOfflineRtTimeoutNs = 500'000'000ull;  // 500 ms
inline constexpr int kMaxConsecutiveRtTimeouts = 5;
inline constexpr uint32_t kMaxControlPayloadBytes = 64u * 1024u * 1024u; // 64 MiB safety cap

inline uint64_t computeLiveRtTimeoutNs(double sampleRate, int maxBlockSize) noexcept
{
    const double sr = (sampleRate > 0.0) ? sampleRate : 48000.0;
    const int bs = (maxBlockSize > 0) ? maxBlockSize : 128;
    const double budgetNs = (static_cast<double>(bs) / sr) * 1'000'000'000.0;
    const uint64_t scaled = static_cast<uint64_t>(budgetNs * 0.75);
    if (scaled < kMinLiveRtTimeoutNs)
        return kMinLiveRtTimeoutNs;
    if (scaled > kMaxLiveRtTimeoutNs)
        return kMaxLiveRtTimeoutNs;
    return scaled;
}

enum class ShmSlotState : uint32_t
{
    Idle = 0,
    Ready = 1,
    Processing = 2,
    Crashed = 3
};

/**
 * @brief Worker-level shared memory header placed at byte offset 0 of the mapping.
 *
 * A single globalReqSeq word lets one worker RT thread sleep via futex/WaitOnAddress
 * and wake immediately for any pending slot in both per-plugin (1 slot) and shared
 * (up to kMaxSandboxSlotsPerWorker slots) modes with zero polling overhead.
 * Plain uint32_t fields accessed via std::atomic_ref keep this struct trivially copyable
 * and standard-layout for cross-process shared memory.
 */
struct alignas(64) ShmWorkerHeader
{
    uint32_t magic = kPluginHostMagic;
    uint32_t protocolVersion = kPluginHostProtocolVersion;
    uint32_t maxSlots = 1u;
    uint32_t reserved = 0u;

    alignas(64) uint32_t globalReqSeq = 0u;
    alignas(64) uint32_t workerStop = 0u;
};

/**
 * @brief Per-plugin fixed-size shared-memory slot exchanged on the RT audio path.
 *
 * All synchronization words are cache-line aligned uint32_t values manipulated via
 * std::atomic_ref<uint32_t> and OS futex/WaitOnAddress primitives.
 */
struct alignas(64) ShmSlotHeader
{
    alignas(64) uint32_t reqSeq = 0u;
    alignas(64) uint32_t ackSeq = 0u;
    alignas(64) uint32_t state = static_cast<uint32_t>(ShmSlotState::Idle);

    double sampleRate = 48000.0;
    int32_t maxBlockSize = 128;
    int32_t numSamples = 0;
    int32_t eventCount = 0;
    uint32_t hasSidechain = 0u;
    uint32_t bypassed = 0u;
    int32_t reportedLatencySamples = 0;
    uint32_t paramCount = 0u;
    uint32_t needsReset = 0u;
    uint32_t reserved = 0u;

    uint32_t paramIds[kMaxSandboxParams]{};
    float paramValues[kMaxSandboxParams]{};
    uint8_t paramDirty[kMaxSandboxParams]{};
    PluginEvent events[kMaxSandboxEvents]{};

    float audioL[kDefaultMaxBlockSize]{};
    float audioR[kDefaultMaxBlockSize]{};
    float sidechainL[kDefaultMaxBlockSize]{};
    float sidechainR[kDefaultMaxBlockSize]{};
};

static_assert(std::atomic_ref<uint32_t>::is_always_lock_free);
static_assert(std::is_standard_layout_v<ShmWorkerHeader>);
static_assert(std::is_trivially_copyable_v<ShmWorkerHeader>);
static_assert(std::is_standard_layout_v<PluginEvent>);
static_assert(std::is_trivially_copyable_v<PluginEvent>);
static_assert(std::is_standard_layout_v<ShmSlotHeader>);
static_assert(std::is_trivially_copyable_v<ShmSlotHeader>);
static_assert((sizeof(ShmWorkerHeader) % 64u) == 0u);
static_assert((sizeof(ShmSlotHeader) % 64u) == 0u);

inline constexpr size_t computeShmTotalBytes(uint32_t maxSlots) noexcept
{
    return sizeof(ShmWorkerHeader) + static_cast<size_t>(maxSlots) * sizeof(ShmSlotHeader);
}

inline ShmSlotHeader* shmSlotAt(ShmWorkerHeader* header, uint32_t slotIndex) noexcept
{
    if (header == nullptr || slotIndex >= header->maxSlots)
        return nullptr;
    auto* base = reinterpret_cast<uint8_t*>(header) + sizeof(ShmWorkerHeader);
    return reinterpret_cast<ShmSlotHeader*>(base) + slotIndex;
}

enum class ControlMsgKind : uint32_t
{
    None = 0,
    Ready = 1,
    LoadPlugin = 2,
    LoadPluginReply = 3,
    UnloadPlugin = 4,
    Prepare = 5,
    Reset = 6,
    SaveState = 7,
    SaveStateReply = 8,
    LoadState = 9,
    GetParamInfos = 10,
    GetParamInfosReply = 11,
    OpenEditor = 12,
    CloseEditor = 13,
    SetParam = 14,
    Ping = 15,
    Pong = 16,
    Ack = 17,
    Shutdown = 18,
    EditorClosed = 19,
    WorkerError = 20,
    LatencyChanged = 21,
    SetEditorBounds = 22,
    SetEditorAttached = 23,
    EditorAttachedChanged = 24
};

struct ControlMsgHeader
{
    uint32_t magic = kPluginHostMagic;
    uint32_t protocolVersion = kPluginHostProtocolVersion;
    ControlMsgKind kind = ControlMsgKind::None;
    uint32_t slotIndex = 0u;
    int32_t statusCode = 0; // 0 = OK, non-zero = error code
    uint32_t payloadBytes = 0u;
};

static_assert(std::is_standard_layout_v<ControlMsgHeader>);
static_assert(std::is_trivially_copyable_v<ControlMsgHeader>);

struct ControlMessage
{
    ControlMsgHeader header{};
    std::vector<uint8_t> payload;
};

struct PrepareMsgPayload
{
    double sampleRate = 48000.0;
    int32_t maxBlockSize = 128;
    int32_t reserved = 0;
};

struct SetParamMsgPayload
{
    uint32_t paramId = 0u;
    float normalizedValue = 0.0f;
};

struct LoadPluginReplyPayload
{
    int32_t latencySamples = 0;
    uint32_t paramCount = 0u;
    uint32_t hasEditor = 0u;
    uint32_t reserved = 0u;
};

struct LatencyChangedPayload
{
    int32_t latencySamples = 0;
};

struct SetEditorAttachedPayload
{
    EditorHostBounds hostBounds{};
    uint64_t parentWindowHandle = 0u;
    uint8_t attached = 1u;
    uint8_t reserved[7]{};
};

struct EditorAttachedChangedPayload
{
    uint8_t attached = 1u;
    uint8_t reserved[3]{};
};

struct OpenEditorRequest
{
    std::string title;
    EditorHostBounds hostBounds{};
    uint64_t parentWindowHandle = 0u;
    bool attached = true;
};

struct OverlayWindowPos
{
    int32_t x = 0;
    int32_t y = 0;
};

inline OverlayWindowPos computeCenteredOverlayPosition(const EditorHostBounds& hostBounds,
                                                       int32_t windowWidth,
                                                       int32_t windowHeight) noexcept
{
    OverlayWindowPos pos{};
    pos.x = hostBounds.x + (hostBounds.width - windowWidth) / 2;
    pos.y = hostBounds.y + (hostBounds.height - windowHeight) / 2;
    return pos;
}

static_assert(std::is_trivially_copyable_v<PrepareMsgPayload>);
static_assert(std::is_trivially_copyable_v<SetParamMsgPayload>);
static_assert(std::is_trivially_copyable_v<LoadPluginReplyPayload>);
static_assert(std::is_trivially_copyable_v<LatencyChangedPayload>);
static_assert(std::is_trivially_copyable_v<EditorHostBounds>);
static_assert(std::is_trivially_copyable_v<SetEditorAttachedPayload>);
static_assert(std::is_trivially_copyable_v<EditorAttachedChangedPayload>);

inline void appendPod(std::vector<uint8_t>& dst, const void* src, size_t size)
{
    const auto* bytes = reinterpret_cast<const uint8_t*>(src);
    dst.insert(dst.end(), bytes, bytes + size);
}

inline void appendString(std::vector<uint8_t>& dst, std::string_view str)
{
    const uint32_t len = static_cast<uint32_t>(str.size());
    appendPod(dst, &len, sizeof(len));
    if (len > 0)
        appendPod(dst, str.data(), len);
}

inline bool readPod(const std::vector<uint8_t>& src, size_t& offset, void* dst, size_t size) noexcept
{
    if (offset + size > src.size() || offset + size < offset)
        return false;
    std::memcpy(dst, src.data() + offset, size);
    offset += size;
    return true;
}

inline bool readString(const std::vector<uint8_t>& src, size_t& offset, std::string& out)
{
    uint32_t len = 0u;
    if (!readPod(src, offset, &len, sizeof(len)))
        return false;
    if (offset + len > src.size() || offset + len < offset)
        return false;
    out.assign(reinterpret_cast<const char*>(src.data() + offset), len);
    offset += len;
    return true;
}

inline std::vector<uint8_t> encodeLoadPluginPayload(const PluginDescriptor& desc)
{
    std::vector<uint8_t> out;
    out.reserve(128);
    const uint8_t fmt = static_cast<uint8_t>(desc.format);
    const uint8_t isInst = desc.isInstrument ? 1u : 0u;
    const int32_t numIn = desc.numInputs;
    const int32_t numOut = desc.numOutputs;
    const int64_t mtime = desc.fileMtime;
    appendPod(out, &fmt, sizeof(fmt));
    appendPod(out, &isInst, sizeof(isInst));
    appendPod(out, &numIn, sizeof(numIn));
    appendPod(out, &numOut, sizeof(numOut));
    appendPod(out, &mtime, sizeof(mtime));
    appendString(out, desc.id);
    appendString(out, desc.name);
    appendString(out, desc.vendor);
    appendString(out, desc.path);
    return out;
}

inline bool decodeLoadPluginPayload(const std::vector<uint8_t>& data, PluginDescriptor& out)
{
    size_t offset = 0;
    uint8_t fmt = 0u;
    uint8_t isInst = 0u;
    int32_t numIn = 2;
    int32_t numOut = 2;
    int64_t mtime = 0;
    if (!readPod(data, offset, &fmt, sizeof(fmt)) ||
        !readPod(data, offset, &isInst, sizeof(isInst)) ||
        !readPod(data, offset, &numIn, sizeof(numIn)) ||
        !readPod(data, offset, &numOut, sizeof(numOut)) ||
        !readPod(data, offset, &mtime, sizeof(mtime)))
    {
        return false;
    }

    out.format = static_cast<PluginFormat>(fmt);
    out.isInstrument = (isInst != 0u);
    out.numInputs = numIn;
    out.numOutputs = numOut;
    out.fileMtime = mtime;

    return readString(data, offset, out.id) &&
           readString(data, offset, out.name) &&
           readString(data, offset, out.vendor) &&
           readString(data, offset, out.path);
}

inline std::vector<uint8_t> encodeParamInfosPayload(const std::vector<PluginParamInfo>& params)
{
    std::vector<uint8_t> out;
    const uint32_t count = static_cast<uint32_t>(params.size());
    appendPod(out, &count, sizeof(count));
    for (const auto& p : params)
    {
        appendPod(out, &p.id, sizeof(p.id));
        appendPod(out, &p.defaultNormalized, sizeof(p.defaultNormalized));
        appendPod(out, &p.currentNormalized, sizeof(p.currentNormalized));
        appendString(out, p.name);
        appendString(out, p.formattedValue);
    }
    return out;
}

inline bool decodeParamInfosPayload(const std::vector<uint8_t>& data,
                                    std::vector<PluginParamInfo>& out)
{
    out.clear();
    size_t offset = 0;
    uint32_t count = 0u;
    if (!readPod(data, offset, &count, sizeof(count)) || count > kMaxSandboxParams)
        return false;
    out.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        PluginParamInfo info{};
        if (!readPod(data, offset, &info.id, sizeof(info.id)) ||
            !readPod(data, offset, &info.defaultNormalized, sizeof(info.defaultNormalized)) ||
            !readPod(data, offset, &info.currentNormalized, sizeof(info.currentNormalized)) ||
            !readString(data, offset, info.name) ||
            !readString(data, offset, info.formattedValue))
        {
            return false;
        }
        out.push_back(std::move(info));
    }
    return true;
}

inline std::vector<uint8_t> encodeOpenEditorPayload(const OpenEditorRequest& req)
{
    std::vector<uint8_t> out;
    out.reserve(64 + req.title.size());
    appendString(out, req.title);
    appendPod(out, &req.hostBounds, sizeof(EditorHostBounds));
    appendPod(out, &req.parentWindowHandle, sizeof(uint64_t));
    const uint8_t att = req.attached ? 1u : 0u;
    appendPod(out, &att, sizeof(att));
    return out;
}

inline bool decodeOpenEditorPayload(const std::vector<uint8_t>& data, OpenEditorRequest& out)
{
    out = OpenEditorRequest{};
    if (data.empty())
        return true;

    size_t offset = 0;
    if (!readString(data, offset, out.title))
        return false;

    // Backwards-compatible with legacy title-only payloads
    if (offset == data.size())
        return true;

    uint8_t att = 1u;
    if (!readPod(data, offset, &out.hostBounds, sizeof(EditorHostBounds)) ||
        !readPod(data, offset, &out.parentWindowHandle, sizeof(uint64_t)) ||
        !readPod(data, offset, &att, sizeof(att)))
    {
        return false;
    }
    out.attached = (att != 0u);
    return true;
}

inline std::vector<uint8_t> encodeSetEditorBoundsPayload(const EditorHostBounds& bounds)
{
    std::vector<uint8_t> out;
    out.reserve(sizeof(EditorHostBounds));
    appendPod(out, &bounds, sizeof(EditorHostBounds));
    return out;
}

inline bool decodeSetEditorBoundsPayload(const std::vector<uint8_t>& data, EditorHostBounds& out) noexcept
{
    size_t offset = 0;
    return readPod(data, offset, &out, sizeof(EditorHostBounds));
}

inline std::vector<uint8_t> encodeSetEditorAttachedPayload(const SetEditorAttachedPayload& p)
{
    std::vector<uint8_t> out;
    out.reserve(sizeof(SetEditorAttachedPayload));
    appendPod(out, &p, sizeof(SetEditorAttachedPayload));
    return out;
}

inline bool decodeSetEditorAttachedPayload(const std::vector<uint8_t>& data,
                                           SetEditorAttachedPayload& out) noexcept
{
    size_t offset = 0;
    return readPod(data, offset, &out, sizeof(SetEditorAttachedPayload));
}

} // namespace leeos
