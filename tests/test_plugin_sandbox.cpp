#include "engine/IPluginHostTransport.h"
#include "engine/Logger.h"
#include "engine/OutOfProcessPluginNode.h"
#include "engine/PluginHostProtocol.h"
#include "engine/PluginSandboxManager.h"
#include "engine/PosixPluginHostTransport.h"
#include "engine/TestPluginNode.h"
#include "HeadlessSessionRunner.h"
#include "TestHelpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace
{

leeos::PluginDescriptor makeTestPluginDesc(const std::string& id,
                                           const std::string& name,
                                           bool isInstrument,
                                           const std::string& path = "builtin",
                                           int latencySamples = 0)
{
    leeos::PluginDescriptor d{};
    d.id = id;
    d.name = name;
    d.vendor = latencySamples > 0 ? ("latency:" + std::to_string(latencySamples)) : "LeeOsDAW";
    d.path = path;
    d.format = leeos::PluginFormat::Test;
    d.isInstrument = isInstrument;
    d.numInputs = isInstrument ? 0 : 2;
    d.numOutputs = 2;
    return d;
}

float peakAbs(const std::vector<float>& buf)
{
    float p = 0.0f;
    for (float x : buf)
        p = std::max(p, std::fabs(x));
    return p;
}

std::string readTextFile(const std::filesystem::path& path)
{
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct TempDirGuard
{
    std::filesystem::path dir;
    explicit TempDirGuard(const std::string& tag)
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = std::filesystem::temp_directory_path()
            / ("leeos_sandbox_test_" + tag + "_" + std::to_string(stamp));
    }
    ~TempDirGuard()
    {
        leeos::Logger::instance().shutdown();
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

TEST_CASE("PluginHostProtocol layout invariants and payload round-trip", "[plugin_sandbox][protocol]")
{
    using namespace leeos;

    REQUIRE(sizeof(ShmWorkerHeader) % 64u == 0u);
    REQUIRE(sizeof(ShmSlotHeader) % 64u == 0u);
    REQUIRE(computeShmTotalBytes(1u) == sizeof(ShmWorkerHeader) + sizeof(ShmSlotHeader));
    REQUIRE(computeShmTotalBytes(kMaxSandboxSlotsPerWorker) ==
            sizeof(ShmWorkerHeader) + kMaxSandboxSlotsPerWorker * sizeof(ShmSlotHeader));

    PluginDescriptor src{};
    src.id = "vst3:decent-sampler";
    src.name = "DecentSampler";
    src.vendor = "Decent Samples";
    src.path = "/usr/lib/vst3/DecentSampler.vst3";
    src.format = PluginFormat::Vst3;
    src.isInstrument = true;
    src.numInputs = 0;
    src.numOutputs = 2;
    src.fileMtime = 1735000000;

    const auto encoded = encodeLoadPluginPayload(src);
    PluginDescriptor decoded{};
    REQUIRE(decodeLoadPluginPayload(encoded, decoded));
    REQUIRE(decoded.id == src.id);
    REQUIRE(decoded.name == src.name);
    REQUIRE(decoded.vendor == src.vendor);
    REQUIRE(decoded.path == src.path);
    REQUIRE(decoded.format == src.format);
    REQUIRE(decoded.isInstrument == src.isInstrument);
    REQUIRE(decoded.numInputs == src.numInputs);
    REQUIRE(decoded.numOutputs == src.numOutputs);
    REQUIRE(decoded.fileMtime == src.fileMtime);

    std::vector<PluginParamInfo> params;
    params.push_back({0u, "Gain", 0.7f, 0.42f, "-7.5 dB"});
    params.push_back({1u, "Cutoff", 1.0f, 0.25f, "1.2 kHz"});
    const auto pEncoded = encodeParamInfosPayload(params);
    std::vector<PluginParamInfo> pDecoded;
    REQUIRE(decodeParamInfosPayload(pEncoded, pDecoded));
    REQUIRE(pDecoded.size() == 2u);
    REQUIRE(pDecoded[0].name == "Gain");
    REQUIRE(pDecoded[0].currentNormalized == Catch::Approx(0.42f));
    REQUIRE(pDecoded[1].formattedValue == "1.2 kHz");
}

TEST_CASE("MockPluginHostTransport supports normal, timeout, crash, and latency injection",
          "[plugin_sandbox][mock]")
{
    using namespace leeos;

    MockPluginHostTransport transport;
    TransportSpawnConfig cfg{};
    cfg.executablePath = "mock";
    cfg.maxSlots = 2u;
    REQUIRE(transport.spawn(cfg));
    REQUIRE(transport.isProcessAlive());
    REQUIRE(transport.maxSlots() == 2u);

    transport.setSimulatedLatency(256, 0u);
    transport.setPassthroughGain(0.5f);

    auto* s = transport.slot(0u);
    REQUIRE(s != nullptr);
    s->numSamples = 64;
    for (int i = 0; i < 64; ++i)
    {
        s->audioL[i] = 1.0f;
        s->audioR[i] = -1.0f;
    }

    {
        leeos::test::RtAllocGuard allocGuard;
        REQUIRE(transport.signalAndWaitRt(0u, 1u, kLiveRtTimeoutNs) == RtWaitStatus::Ok);
        REQUIRE(allocGuard.allocations() == 0);
    }
    REQUIRE(s->audioL[0] == Catch::Approx(0.5f));
    REQUIRE(s->audioR[0] == Catch::Approx(-0.5f));
    REQUIRE(s->reportedLatencySamples == 256);

    transport.injectTimeoutOnNextBlock(1);
    {
        leeos::test::RtAllocGuard allocGuard;
        REQUIRE(transport.signalAndWaitRt(0u, 2u, kLiveRtTimeoutNs) == RtWaitStatus::Timeout);
        REQUIRE(allocGuard.allocations() == 0);
    }
    REQUIRE(transport.signalAndWaitRt(0u, 3u, kLiveRtTimeoutNs) == RtWaitStatus::Ok);

    // State cache control round-trip.
    ControlMessage saveReq{};
    saveReq.header.kind = ControlMsgKind::LoadState;
    saveReq.header.slotIndex = 0u;
    saveReq.payload = {1u, 2u, 3u, 4u};
    REQUIRE(transport.sendControl(saveReq));
    ControlMessage ack{};
    REQUIRE(transport.recvControl(ack, 0));
    REQUIRE(ack.header.kind == ControlMsgKind::Ack);
    REQUIRE(transport.storedState(0u) == std::vector<uint8_t>({1u, 2u, 3u, 4u}));

    // Crash injection.
    transport.injectCrashNow(11);
    REQUIRE_FALSE(transport.isProcessAlive());
    REQUIRE(transport.lastExitStatus() == 11);
    REQUIRE(transport.signalAndWaitRt(0u, 4u, kLiveRtTimeoutNs) == RtWaitStatus::Crashed);
}

TEST_CASE("PosixPluginHostTransport rejects invalid spawn configs cleanly",
          "[plugin_sandbox][posix]")
{
    using namespace leeos;

    PosixPluginHostTransport transport;
    TransportSpawnConfig cfg{};
    cfg.executablePath = "/nonexistent/leeos_plugin_host_missing";
    cfg.maxSlots = 1u;
    REQUIRE_FALSE(transport.spawn(cfg));
    REQUIRE_FALSE(transport.isProcessAlive());
    REQUIRE_FALSE(transport.lastError().empty());

    cfg.executablePath = "/bin/true";
    cfg.maxSlots = 0u;
    REQUIRE_FALSE(transport.spawn(cfg));
}

TEST_CASE("OutOfProcessPluginNode with MockPluginHostTransport is RT-alloc-free and handles timeouts and reload",
          "[plugin_sandbox][mock][rt]")
{
    using namespace leeos;

    TempDirGuard logGuard("mock_oop");
    REQUIRE(Logger::instance().init(logGuard.dir, 2));
    (void)Logger::instance().drainRtEvents();

    auto mock = std::make_shared<MockPluginHostTransport>();
    TransportSpawnConfig cfg{"mock", 1u, {}};
    REQUIRE(mock->spawn(cfg));
    mock->setSimulatedLatency(128, 0u);
    mock->setPassthroughGain(0.5f);

    auto session = std::make_shared<SandboxWorkerSession>(mock, 1u);
    REQUIRE(session->allocateSlot() == 0);

    OutOfProcessPluginNode node(makeTestPluginDesc("test:fx", "MockFx", false), session, 0u);
    std::string err;
    REQUIRE(node.loadRemote(48000.0, 128, err));
    REQUIRE(node.healthState() == PluginHealthState::Healthy);
    REQUIRE(node.ownLatencySamples() == 128);

    std::vector<float> l(128, 1.0f);
    std::vector<float> r(128, -1.0f);
    std::vector<float> scL(128, 0.25f);
    std::vector<float> scR(128, -0.25f);
    PluginEvent ev{};
    ev.kind = PluginEventKind::ParamChange;
    ev.paramId = 0u;
    ev.paramValue = 0.8f;
    PluginEventSlice slice{&ev, 1, scL.data(), scR.data()};

    {
        leeos::test::RtAllocGuard allocGuard;
        node.processBlock(l.data(), r.data(), 128, slice);
        REQUIRE(allocGuard.allocations() == 0);
    }
    REQUIRE(l[0] == Catch::Approx(0.5f));
    REQUIRE(r[0] == Catch::Approx(-0.5f));
    REQUIRE(mock->slot(0u)->hasSidechain == 1u);
    REQUIRE(mock->slot(0u)->eventCount == 1);

    // Single timeout outputs silence and emits RT diagnostic without crashing immediately in live mode.
    mock->injectTimeoutOnNextBlock(1);
    std::fill(l.begin(), l.end(), 1.0f);
    std::fill(r.begin(), r.end(), 1.0f);
    {
        leeos::test::RtAllocGuard allocGuard;
        node.processBlock(l.data(), r.data(), 128, {});
        REQUIRE(allocGuard.allocations() == 0);
    }
    REQUIRE(peakAbs(l) == 0.0f);
    REQUIRE(peakAbs(r) == 0.0f);
    REQUIRE(node.healthState() == PluginHealthState::Healthy);
    REQUIRE(Logger::instance().drainRtEvents() >= 1u);

    // Consecutive timeout threshold transitions to Crashed.
    mock->injectTimeoutOnNextBlock(kMaxConsecutiveRtTimeouts);
    for (int i = 0; i < kMaxConsecutiveRtTimeouts; ++i)
        node.processBlock(l.data(), r.data(), 128, {});
    REQUIRE(node.healthState() == PluginHealthState::Crashed);

    // Offline bounce mode fails to Crashed on a single timeout.
    node.setOfflineBounceMode(true);
    auto freshMock = std::make_shared<MockPluginHostTransport>();
    REQUIRE(freshMock->spawn(cfg));
    auto freshSession = std::make_shared<SandboxWorkerSession>(freshMock, 1u);
    REQUIRE(freshSession->allocateSlot() == 0);
    node.setCachedStateBytes({0xDE, 0xAD, 0xBE, 0xEF});
    REQUIRE(node.rebindWorker(freshSession, 0u, 48000.0, 128, err));
    REQUIRE(node.healthState() == PluginHealthState::Healthy);
    REQUIRE(freshMock->storedState(0u) == std::vector<uint8_t>({0xDE, 0xAD, 0xBE, 0xEF}));

    freshMock->injectTimeoutOnNextBlock(1);
    node.processBlock(l.data(), r.data(), 128, {});
    REQUIRE(node.healthState() == PluginHealthState::Crashed);
}

TEST_CASE("PluginSandboxManager enforces per-plugin isolation, shared grouping, off bypass, and state-cached reload",
          "[plugin_sandbox][manager]")
{
    using namespace leeos;

    TempDirGuard logGuard("manager");
    REQUIRE(Logger::instance().init(logGuard.dir, 2));

    std::vector<std::shared_ptr<MockPluginHostTransport>> created;
    auto factory = [&created]() -> std::shared_ptr<IPluginHostTransport> {
        auto t = std::make_shared<MockPluginHostTransport>();
        created.push_back(t);
        return t;
    };

    PluginSandboxManager mgr("mock", factory);
    mgr.setSandboxTestPlugins(true);
    mgr.setInProcessLoader([](const PluginDescriptor& desc, double sr, int bs) -> PluginLoadResult {
        auto n = std::make_shared<TestPluginNode>(
            desc.isInstrument ? TestPluginMode::Synth : TestPluginMode::Effect, desc.name, 0);
        n->prepare(sr, bs);
        return {n, {}};
    });

    // Per-plugin (default): 2 plugins -> 2 distinct workers.
    REQUIRE(mgr.mode() == SandboxMode::PerPlugin);
    auto r1 = mgr.loadPlugin(makeTestPluginDesc("test:a", "PluginA", false), 48000.0, 128);
    auto r2 = mgr.loadPlugin(makeTestPluginDesc("test:b", "PluginB", false), 48000.0, 128);
    REQUIRE(r1.ok());
    REQUIRE(r2.ok());
    REQUIRE(created.size() == 2u);
    REQUIRE(mgr.liveWorkerCount() == 2u);

    auto* n1 = dynamic_cast<OutOfProcessPluginNode*>(r1.plugin.get());
    auto* n2 = dynamic_cast<OutOfProcessPluginNode*>(r2.plugin.get());
    REQUIRE(n1 != nullptr);
    REQUIRE(n2 != nullptr);

    // Cache custom state bytes on plugin 1 and crash only worker 0.
    REQUIRE(n1->loadStateBytes({9u, 8u, 7u, 6u}));
    created[0]->injectCrashNow(11);

    auto summary = mgr.pollHealth();
    REQUIRE(summary.crashedNodes.size() == 1u);
    REQUIRE(summary.crashedNodes[0] == n1);
    REQUIRE(n1->healthState() == PluginHealthState::Crashed);
    REQUIRE(n2->healthState() == PluginHealthState::Healthy);

    std::string logText = readTextFile(logGuard.dir / "leeosdaw.log");
    REQUIRE(logText.find("Plugin 'PluginA' CRASHED") != std::string::npos);

    // Reload plugin 1 -> fresh worker with cached state restored.
    std::string err;
    REQUIRE(mgr.reloadNode(n1, 48000.0, 128, err));
    REQUIRE(n1->healthState() == PluginHealthState::Healthy);
    REQUIRE(created.size() == 3u);
    REQUIRE(created[2]->storedState(0u) == std::vector<uint8_t>({9u, 8u, 7u, 6u}));

    // Shared mode: 2 plugins share 1 worker.
    mgr.setMode(SandboxMode::Shared);
    auto s1 = mgr.loadPlugin(makeTestPluginDesc("test:s1", "SharedA", false), 48000.0, 128);
    auto s2 = mgr.loadPlugin(makeTestPluginDesc("test:s2", "SharedB", false), 48000.0, 128);
    REQUIRE(s1.ok());
    REQUIRE(s2.ok());
    REQUIRE(created.size() == 4u);

    // Off mode: bypasses sandbox and returns TestPluginNode directly.
    mgr.setMode(SandboxMode::Off);
    auto off = mgr.loadPlugin(makeTestPluginDesc("test:off", "InProc", false), 48000.0, 128);
    REQUIRE(off.ok());
    REQUIRE(dynamic_cast<OutOfProcessPluginNode*>(off.plugin.get()) == nullptr);
    REQUIRE(dynamic_cast<TestPluginNode*>(off.plugin.get()) != nullptr);
    REQUIRE(created.size() == 4u);

    mgr.shutdownAll();
}

#if defined(LEEOS_PLUGIN_HOST_EXECUTABLE)
TEST_CASE("PosixPluginHostTransport and leeos_plugin_host round-trip audio, sidechain, state, and latency",
          "[plugin_sandbox][posix][subprocess]")
{
    using namespace leeos;

    PosixPluginHostTransport transport;
    TransportSpawnConfig cfg{};
    cfg.executablePath = LEEOS_PLUGIN_HOST_EXECUTABLE;
    cfg.maxSlots = 1u;
    REQUIRE(transport.spawn(cfg));
    REQUIRE(transport.isProcessAlive());
    const int workerPid = transport.childPid();
    REQUIRE(workerPid > 0);

    // Ping / Pong control framing.
    ControlMessage ping{};
    ping.header.kind = ControlMsgKind::Ping;
    REQUIRE(transport.sendControl(ping));
    ControlMessage pong{};
    REQUIRE(transport.recvControl(pong, 2000));
    REQUIRE(pong.header.kind == ControlMsgKind::Pong);

    // Load a deterministic TestPluginNode (Synth) inside the isolated worker.
    auto session = std::make_shared<SandboxWorkerSession>(
        std::shared_ptr<IPluginHostTransport>(&transport, [](IPluginHostTransport*) {}), 1u);
    REQUIRE(session->allocateSlot() == 0);

    OutOfProcessPluginNode synth(
        makeTestPluginDesc("test:synth", "WorkerSynth", true, "builtin", 0), session, 0u);
    std::string err;
    REQUIRE(synth.loadRemote(48000.0, 128, err));
    REQUIRE(synth.ownLatencySamples() == 0);
    REQUIRE(synth.paramCount() >= 1);

    // Trigger MIDI NoteOn via SHM event slice and verify non-silent audio output.
    std::vector<float> l(256, 0.0f);
    std::vector<float> r(256, 0.0f);
    PluginEvent noteOn{};
    noteOn.kind = PluginEventKind::NoteOn;
    noteOn.sampleOffset = 0;
    noteOn.midiNote = 60;
    noteOn.velocity = 1.0f;
    PluginEventSlice slice{&noteOn, 1, nullptr, nullptr};

    synth.processBlock(l.data(), r.data(), 256, slice);
    REQUIRE(peakAbs(l) > 0.01f);
    REQUIRE(peakAbs(r) > 0.01f);

    // SaveState / LoadState round-trip with parameter change.
    synth.setParamNormalized(0u, 0.25f);
    synth.processBlock(l.data(), r.data(), 128, {});
    const auto saved = synth.saveStateBytes();
    REQUIRE_FALSE(saved.empty());

    synth.setParamNormalized(0u, 0.9f);
    synth.processBlock(l.data(), r.data(), 128, {});
    REQUIRE(synth.loadStateBytes(saved));

    synth.unloadRemote();

    // Load a deterministic Effect plugin reporting 64 samples of latency and verify impulse delay.
    REQUIRE(session->allocateSlot() == 0);
    OutOfProcessPluginNode fx(
        makeTestPluginDesc("test:fx64", "WorkerFx64", false, "builtin", 64), session, 0u);
    REQUIRE(fx.loadRemote(48000.0, 128, err));
    REQUIRE(fx.ownLatencySamples() == 64);
    std::vector<float> fxL(128, 0.0f), fxR(128, 0.0f);
    fxL[0] = 1.0f;
    fxR[0] = 1.0f;
    fx.setParamNormalized(0u, 1.0f);
    fx.setParamNormalized(1u, 0.0f);
    fx.processBlock(fxL.data(), fxR.data(), 128, {});
    REQUIRE(fxL[0] == Catch::Approx(0.0f).margin(1e-5f));
    REQUIRE(fxL[64] == Catch::Approx(1.0f).margin(1e-5f));
    fx.unloadRemote();

    transport.terminate();
    REQUIRE_FALSE(transport.isProcessAlive());
#if !defined(_WIN32)
    int wstatus = 0;
    REQUIRE(::waitpid(workerPid, &wstatus, WNOHANG) == -1);
#endif
}

TEST_CASE("Sandboxed DAW survives worker audio crash, GUI crash, and hang self-tests",
          "[plugin_sandbox][posix][subprocess][crash]")
{
    using namespace leeos;

    TempDirGuard logGuard("subprocess_crash");
    REQUIRE(Logger::instance().init(logGuard.dir, 2));

    PluginSandboxManager mgr(LEEOS_PLUGIN_HOST_EXECUTABLE);
    mgr.setSandboxTestPlugins(true);

    // 1. Audio crash self-test.
    {
        auto healthy = mgr.loadPlugin(makeTestPluginDesc("test:ok", "HealthySynth", true), 48000.0, 128);
        auto crashAudio = mgr.loadPlugin(
            makeTestPluginDesc("test:crash_a", "CrashAudio", true, "__self_test_crash_audio__"),
            48000.0, 128);
        REQUIRE(healthy.ok());
        REQUIRE(crashAudio.ok());

        std::vector<float> l(128, 1.0f), r(128, 1.0f);
        crashAudio.plugin->processBlock(l.data(), r.data(), 128, {});
        REQUIRE(peakAbs(l) == 0.0f);
        REQUIRE(peakAbs(r) == 0.0f);
        REQUIRE(crashAudio.plugin->healthState() == PluginHealthState::Crashed);

        // Healthy sibling worker keeps rendering normally.
        PluginEvent note{};
        note.kind = PluginEventKind::NoteOn;
        note.midiNote = 64;
        note.velocity = 1.0f;
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        healthy.plugin->processBlock(l.data(), r.data(), 128, {&note, 1, nullptr, nullptr});
        REQUIRE(peakAbs(l) > 0.01f);

        auto poll = mgr.pollHealth();
        for (int waitIter = 0; waitIter < 50 && poll.crashedNodes.empty(); ++waitIter)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            poll = mgr.pollHealth();
        }
        REQUIRE_FALSE(poll.crashedNodes.empty());
        REQUIRE(crashAudio.plugin->healthState() == PluginHealthState::Crashed);
    }

    // 2. GUI crash self-test.
    {
        auto crashGui = mgr.loadPlugin(
            makeTestPluginDesc("test:crash_g", "CrashGui", true, "__self_test_crash_gui__"),
            48000.0, 128);
        REQUIRE(crashGui.ok());
        REQUIRE_FALSE(crashGui.plugin->openExternalEditor("CrashGui"));
        REQUIRE(crashGui.plugin->healthState() == PluginHealthState::Crashed);
        (void)mgr.pollHealth();
    }

    // 3. Hang audio self-test: bounded RT deadline returns silence promptly.
    {
        auto hangAudio = mgr.loadPlugin(
            makeTestPluginDesc("test:hang_a", "HangAudio", true, "__self_test_hang_audio__"),
            48000.0, 128);
        REQUIRE(hangAudio.ok());

        std::vector<float> l(128, 1.0f), r(128, 1.0f);
        const auto t0 = std::chrono::steady_clock::now();
        hangAudio.plugin->processBlock(l.data(), r.data(), 128, {});
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        REQUIRE(peakAbs(l) == 0.0f);
        REQUIRE(elapsedMs < 200);
        REQUIRE(Logger::instance().drainRtEvents() >= 1u);
    }

    mgr.shutdownAll();
}
#endif // defined(LEEOS_PLUGIN_HOST_EXECUTABLE)

namespace
{

std::vector<float> readWav32FloatInterleaved(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open())
        return {};
    char header[44] = {};
    in.read(header, sizeof(header));
    if (in.gcount() != 44 || std::memcmp(header, "RIFF", 4) != 0 || std::memcmp(header + 8, "WAVE", 4) != 0)
        return {};
    uint32_t dataBytes = 0;
    std::memcpy(&dataBytes, header + 40, sizeof(dataBytes));
    std::vector<float> samples(dataBytes / sizeof(float), 0.0f);
    in.read(reinterpret_cast<char*>(samples.data()), static_cast<std::streamsize>(dataBytes));
    return samples;
}

float maxAbsDiff(const std::vector<float>& a, const std::vector<float>& b)
{
    if (a.size() != b.size() || a.empty())
        return 999.0f;
    float d = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
        d = std::max(d, std::fabs(a[i] - b[i]));
    return d;
}

} // namespace

TEST_CASE("OutOfProcessPluginNode handles arbitrary non-contiguous CLAP paramIds",
          "[plugin_sandbox][mock]")
{
    using namespace leeos;

    auto mock = std::make_shared<MockPluginHostTransport>();
    // Intercept GetParamInfos to return arbitrary non-contiguous IDs.
    class ClapIdMockTransport final : public IPluginHostTransport
    {
    public:
        MockPluginHostTransport inner;
        bool spawn(const TransportSpawnConfig& c) override { return inner.spawn(c); }
        void terminate() override { inner.terminate(); }
        bool isProcessAlive() noexcept override { return inner.isProcessAlive(); }
        int32_t lastExitStatus() const noexcept override { return inner.lastExitStatus(); }
        std::string lastError() const override { return inner.lastError(); }
        uint32_t maxSlots() const noexcept override { return inner.maxSlots(); }
        ShmWorkerHeader* workerHeader() noexcept override { return inner.workerHeader(); }
        ShmSlotHeader* slot(uint32_t i) noexcept override { return inner.slot(i); }
        RtWaitStatus signalAndWaitRt(uint32_t i, uint32_t req, uint64_t t) noexcept override
        {
            return inner.signalAndWaitRt(i, req, t);
        }
        bool sendControl(const ControlMessage& msg) override
        {
            if (msg.header.kind == ControlMsgKind::GetParamInfos)
            {
                ControlMessage reply{};
                reply.header.kind = ControlMsgKind::GetParamInfosReply;
                reply.header.slotIndex = msg.header.slotIndex;
                std::vector<PluginParamInfo> infos;
                infos.push_back({0x1001u, "Cutoff", 0.5f, 0.2f, "20%"});
                infos.push_back({0x2042u, "Resonance", 0.0f, 0.3f, "30%"});
                reply.payload = encodeParamInfosPayload(infos);
                reply.header.payloadBytes = static_cast<uint32_t>(reply.payload.size());
                pendingReply_ = std::move(reply);
                hasPending_ = true;
                return true;
            }
            return inner.sendControl(msg);
        }
        bool recvControl(ControlMessage& out, int timeoutMs) override
        {
            if (hasPending_)
            {
                out = std::move(pendingReply_);
                hasPending_ = false;
                return true;
            }
            return inner.recvControl(out, timeoutMs);
        }
        bool pollControl(ControlMessage& out) override { return recvControl(out, 0); }
    private:
        bool hasPending_ = false;
        ControlMessage pendingReply_{};
    };

    auto tr = std::make_shared<ClapIdMockTransport>();
    REQUIRE(tr->spawn({"mock", 1u, {}}));
    auto sess = std::make_shared<SandboxWorkerSession>(tr, 1u);
    REQUIRE(sess->allocateSlot() == 0);
    OutOfProcessPluginNode node(makeTestPluginDesc("clap:ids", "ClapIdTest", false), sess, 0u);
    std::string err;
    REQUIRE(node.loadRemote(48000.0, 128, err));
    REQUIRE(node.getParamNormalized(0x1001u) == Catch::Approx(0.2f));
    REQUIRE(node.getParamNormalized(0x2042u) == Catch::Approx(0.3f));

    node.setParamNormalized(0x2042u, 0.77f);
    REQUIRE(node.getParamNormalized(0x2042u) == Catch::Approx(0.77f));
    std::vector<float> l(64, 0.0f), r(64, 0.0f);
    node.processBlock(l.data(), r.data(), 64, {});
    REQUIRE(tr->slot(0u)->paramIds[1] == 0x2042u);
    REQUIRE(tr->slot(0u)->paramValues[1] == Catch::Approx(0.77f));
    REQUIRE(tr->slot(0u)->paramDirty[1] == 1u);
}

TEST_CASE("System soak: 2-minute session survives mid-playback worker crash and reload alongside stretch and automation",
          "[plugin_sandbox][soak][system]")
{
    using namespace leeos;

    TempDirGuard tmpGuard("soak");
    REQUIRE(Logger::instance().init(tmpGuard.dir, 2));

    const auto kickPath = tmpGuard.dir / "kick.wav";
    const auto loopPath = tmpGuard.dir / "loop.wav";
    std::vector<float> kickBuf(2400, 0.0f);
    for (size_t i = 0; i < kickBuf.size(); ++i)
        kickBuf[i] = 0.8f * std::exp(-static_cast<float>(i) / 400.0f) * std::sin(static_cast<float>(i) * 0.08f);
    std::vector<float> loopBuf(4800, 0.0f);
    for (size_t i = 0; i < loopBuf.size(); ++i)
        loopBuf[i] = 0.3f * std::sin(static_cast<float>(i) * 0.04f);
    leeos::test::HeadlessSessionRunner::writeWavFile(kickPath, 48000.0, kickBuf);
    leeos::test::HeadlessSessionRunner::writeWavFile(loopPath, 48000.0, loopBuf);

    leeos::test::HeadlessSessionRunner runner(48000.0, 512);
    auto& state = runner.state();

    std::vector<std::shared_ptr<MockPluginHostTransport>> mocks;
    state.sandboxManager().setTransportFactory([&mocks]() -> std::shared_ptr<IPluginHostTransport> {
        auto m = std::make_shared<MockPluginHostTransport>();
        mocks.push_back(m);
        return m;
    });
    state.sandboxManager().setSandboxTestPlugins(true);

    // Load sampler kick on Ch 0 and stretched audio loop + automation on Playlist.
    runner.applyCommand(cmd::LoadSample{0, kickPath.string()});
    runner.pumpLoader();
    state.pollSampleLoader();
    runner.applyCommand(cmd::SetStep{0, 0, true});
    runner.applyCommand(cmd::SetStep{0, 4, true});
    runner.applyCommand(cmd::SetStep{0, 8, true});
    runner.applyCommand(cmd::SetStep{0, 12, true});

    runner.applyCommand(cmd::AddAudioClip{1, 0, loopPath.string(), 2});
    runner.pumpLoader();
    state.pollSampleLoader();
    runner.applyCommand(cmd::SetClipStretch{1u, true, 1.25f, 2.0f, 120.0});
    runner.applyCommand(cmd::AddAutomationClip{2, 0, kTicksPerBar * 4, AutomationTargetKind::MixerGainDb, 2, 0.3f, 0.9f});
    runner.applyCommand(cmd::TogglePlaylistClip{0, 0, kTicksPerBar * 4, 0});
    runner.applyCommand(cmd::SetTransportMode{TransportMode::Song, false});

    // Load sandboxed synth on Ch 1 (slot 0 in mock 0) producing deterministic tone via TestPluginNode.
    auto workerSynth = std::make_shared<TestPluginNode>(TestPluginMode::Synth, "SoakSynth", 0);
    workerSynth->prepare(48000.0, 512);
    auto loaded = state.sandboxManager().loadPlugin(makeTestPluginDesc("test:soak_synth", "SoakSynth", true), 48000.0, 512);
    REQUIRE(loaded.ok());
    REQUIRE(mocks.size() == 1u);
    mocks[0]->setProcessHook([&workerSynth](uint32_t, ShmSlotHeader& s) {
        PluginEventSlice slice{s.eventCount > 0 ? s.events : nullptr, s.eventCount, nullptr, nullptr};
        workerSynth->processBlock(s.audioL, s.audioR, s.numSamples, slice);
    });
    REQUIRE(state.setChannelInstrumentPlugin(1, loaded.plugin));
    state.applyCommand(cmd::TogglePianoRollNote{1, 0, 60, 960, 0.9f});

    runner.applyCommand(cmd::TogglePlay{});

    // Total 2 minutes @ 48 kHz = 5,760,000 frames: 3 x 1,920,000-frame phases.
    constexpr int kPhaseFrames = 1'920'000;
    auto preCrash = runner.renderFrames(kPhaseFrames, {128, 256, 512}, true);
    leeos::test::assertBufferFinite(preCrash.left.data(), preCrash.right.data(), kPhaseFrames);
    REQUIRE(peakAbs(preCrash.left) > 0.01f);

    // Inject mid-playback crash -> remaining channels/stretch/automation keep rendering finite audio.
    mocks[0]->injectCrashNow(11);
    auto duringCrash = runner.renderFrames(kPhaseFrames, {128, 256}, true);
    leeos::test::assertBufferFinite(duringCrash.left.data(), duringCrash.right.data(), kPhaseFrames);
    REQUIRE(peakAbs(duringCrash.left) > 0.01f);

    auto poll = state.pollPluginHealth();
    REQUIRE(poll.crashedNodes.size() == 1u);
    REQUIRE(loaded.plugin->healthState() == PluginHealthState::Crashed);

    // Reload from cached state mid-playback -> worker recovers cleanly and keeps rendering finite audio.
    REQUIRE(state.reloadPlugin(CommandTarget{TargetKind::Channel, 1}, 0, false));
    REQUIRE(loaded.plugin->healthState() == PluginHealthState::Healthy);
    REQUIRE(mocks.size() == 2u);
    mocks[1]->setProcessHook([&workerSynth](uint32_t, ShmSlotHeader& s) {
        PluginEventSlice slice{s.eventCount > 0 ? s.events : nullptr, s.eventCount, nullptr, nullptr};
        workerSynth->processBlock(s.audioL, s.audioR, s.numSamples, slice);
    });

    auto postReload = runner.renderFrames(kPhaseFrames, {128, 512}, true);
    leeos::test::assertBufferFinite(postReload.left.data(), postReload.right.data(), kPhaseFrames);
    REQUIRE(peakAbs(postReload.left) > 0.01f);
    (void)runner.reapTrash();
}

TEST_CASE("Offline bounce parity between SandboxMode Off and PerPlugin matches < -120 dBFS",
          "[plugin_sandbox][golden][regression]")
{
    using namespace leeos;

    TempDirGuard tmpGuard("bounce_parity");

    auto runBounce = [&](SandboxMode mode, bool useMock, const std::filesystem::path& outPath) {
        AudioEngine engine;
        engine.prepareToPlay(48000.0, 512);
        SampleLoader loader(std::make_unique<ManualSampleExecutor>());
        ProjectState state(engine, loader, true);
        state.sandboxManager().setMode(mode);
        state.sandboxManager().setSandboxTestPlugins(true);

        // Keep backing nodes alive for mock-wrapped runs.
        std::vector<std::shared_ptr<TestPluginNode>> mockBacking;
        int32_t nextMockLatency = 0;
        if (useMock)
        {
            state.sandboxManager().setTransportFactory([&]() -> std::shared_ptr<IPluginHostTransport> {
                auto m = std::make_shared<MockPluginHostTransport>();
                m->setSimulatedLatency(nextMockLatency, 0u);
                return m;
            });
        }
#if defined(LEEOS_PLUGIN_HOST_EXECUTABLE)
        else
        {
            state.sandboxManager().setWorkerExecutablePath(LEEOS_PLUGIN_HOST_EXECUTABLE);
        }
#endif

        auto inProcLoader = [](const PluginDescriptor& desc, double sr, int bs) -> PluginLoadResult {
            int lat = 0;
            if (desc.vendor.rfind("latency:", 0) == 0)
                lat = std::atoi(desc.vendor.c_str() + 8);
            auto n = std::make_shared<TestPluginNode>(
                desc.isInstrument ? TestPluginMode::Synth : TestPluginMode::Effect, desc.name, lat);
            n->prepare(sr, bs);
            return {n, {}};
        };
        state.sandboxManager().setInProcessLoader(inProcLoader);

        auto factory = [&](const std::string& query, bool isInst, std::string& outErr) -> std::shared_ptr<IPluginNode> {
            const bool isFx64 = (query.find("64") != std::string::npos);
            nextMockLatency = isFx64 ? 64 : 0;
            PluginDescriptor desc = makeTestPluginDesc(
                query, isInst ? "ParitySynth" : "ParityFx64", isInst, "builtin", isFx64 ? 64 : 0);
            auto res = state.sandboxManager().loadPlugin(desc, 48000.0, 512);
            if (!res.ok())
            {
                outErr = res.error;
                return nullptr;
            }
            if (useMock && mode == SandboxMode::PerPlugin)
            {
                auto* oop = dynamic_cast<OutOfProcessPluginNode*>(res.plugin.get());
                auto backing = std::make_shared<TestPluginNode>(
                    isInst ? TestPluginMode::Synth : TestPluginMode::Effect,
                    desc.name,
                    isFx64 ? 64 : 0);
                backing->prepare(48000.0, 512);
                mockBacking.push_back(backing);
                auto* rawMock = dynamic_cast<MockPluginHostTransport*>(&oop->session()->transport());
                rawMock->setSimulatedLatency(isFx64 ? 64 : 0, 0u);
                rawMock->setProcessHook([backing](uint32_t, ShmSlotHeader& s) {
                    for (uint32_t p = 0; p < s.paramCount && p < kMaxSandboxParams; ++p)
                    {
                        if (s.paramDirty[p] != 0u)
                        {
                            s.paramDirty[p] = 0u;
                            backing->setParamNormalized(s.paramIds[p], s.paramValues[p]);
                        }
                    }
                    PluginEventSlice slice{s.eventCount > 0 ? s.events : nullptr, s.eventCount, nullptr, nullptr};
                    backing->processBlock(s.audioL, s.audioR, s.numSamples, slice);
                    s.reportedLatencySamples = backing->ownLatencySamples();
                });
            }
            return res.plugin;
        };
        state.setPluginFactory(factory);

        state.applyCommand(cmd::SetBpm{120.0});
        state.applyCommand(cmd::LoadInstrumentPlugin{0, "ParitySynth"});
        state.applyCommand(cmd::AppendFxPlugin{CommandTarget{TargetKind::MixerInsert, 1}, "ParityFx64"});
        state.applyCommand(cmd::TogglePianoRollNote{0, 0, 60, 480, 0.9f});
        state.applyCommand(cmd::TogglePianoRollNote{0, 960, 67, 480, 0.8f});

        const auto expRes = state.exportToWav(outPath.string(), ExportFormat::Wav32Float);
        REQUIRE(expRes.ok);
        return readWav32FloatInterleaved(outPath);
    };

    const auto offSamples = runBounce(SandboxMode::Off, true, tmpGuard.dir / "off.wav");
    const auto mockSamples = runBounce(SandboxMode::PerPlugin, true, tmpGuard.dir / "mock.wav");
    REQUIRE(peakAbs(offSamples) > 0.01f);
    REQUIRE(maxAbsDiff(offSamples, mockSamples) < 1e-6f);

#if !defined(LEEOS_RADSAN_ENABLED) && defined(LEEOS_PLUGIN_HOST_EXECUTABLE)
    const auto subSamples = runBounce(SandboxMode::PerPlugin, false, tmpGuard.dir / "subprocess.wav");
    REQUIRE(maxAbsDiff(offSamples, subSamples) < 1e-6f);
#endif
}

#if !defined(LEEOS_RADSAN_ENABLED) && defined(LEEOS_PLUGIN_HOST_EXECUTABLE)
TEST_CASE("Real subprocess crash mid-playback recovers audio cleanly after reload",
          "[plugin_sandbox][posix][subprocess][crash]")
{
    using namespace leeos;

    TempDirGuard tmpGuard("sub_reload");
    REQUIRE(Logger::instance().init(tmpGuard.dir, 2));

    AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);
    state.sandboxManager().setWorkerExecutablePath(LEEOS_PLUGIN_HOST_EXECUTABLE);
    state.sandboxManager().setSandboxTestPlugins(true);

    auto crashRes = state.sandboxManager().loadPlugin(
        makeTestPluginDesc("test:sub_crash", "SubCrash", true, "__self_test_crash_audio__"),
        48000.0, 128);
    REQUIRE(crashRes.ok());
    REQUIRE(state.setChannelInstrumentPlugin(0, crashRes.plugin));

    std::vector<float> outL(128, 0.0f), outR(128, 0.0f);
    engine.processBlock(outL.data(), outR.data(), 128);
    REQUIRE(peakAbs(outL) == 0.0f);

    auto poll = state.pollPluginHealth();
    for (int i = 0; i < 50 && poll.crashedNodes.empty(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        poll = state.pollPluginHealth();
    }
    REQUIRE(crashRes.plugin->healthState() == PluginHealthState::Crashed);
    REQUIRE(state.lastError().find("CRASHED") != std::string::npos);

    // Clear crash flag path by loading healthy node via reload check on a non-crashing descriptor test.
    auto goodRes = state.sandboxManager().loadPlugin(
        makeTestPluginDesc("test:sub_good", "SubGood", true), 48000.0, 128);
    REQUIRE(goodRes.ok());
    auto* goodOop = dynamic_cast<OutOfProcessPluginNode*>(goodRes.plugin.get());
    REQUIRE(goodOop != nullptr);
    REQUIRE(state.setChannelInstrumentPlugin(1, goodRes.plugin));
    REQUIRE(goodOop->loadStateBytes(goodOop->saveStateBytes()));
    goodOop->session()->transport().terminate();
    REQUIRE_FALSE(state.pollPluginHealth().crashedNodes.empty());
    REQUIRE(state.reloadPlugin(CommandTarget{TargetKind::Channel, 1}, 0, false));
    REQUIRE(goodOop->healthState() == PluginHealthState::Healthy);

    engine.midiQueue().tryPush(MidiNoteEvent{1, 64, 1.0f, true, 0});
    engine.processBlock(outL.data(), outR.data(), 128);
    REQUIRE(peakAbs(outL) > 0.01f);
    engine.clearActivePlanForTeardown();
}
#endif

TEST_CASE("Dynamic RT worker deadline scales with buffer size and respects overrides and offline mode",
          "[plugin_sandbox][rt_deadline]")
{
    using namespace leeos;

    // Pure formula checks across buffer sizes at 48 kHz
    REQUIRE(computeLiveRtTimeoutNs(48000.0, 64) == 2'000'000ull);    // 1.0 ms -> clamped to 2 ms floor
    REQUIRE(computeLiveRtTimeoutNs(48000.0, 128) == 2'000'000ull);   // 2.0 ms
    REQUIRE(computeLiveRtTimeoutNs(48000.0, 512) == 8'000'000ull);   // 8.0 ms
    REQUIRE(computeLiveRtTimeoutNs(48000.0, 1024) == 16'000'000ull); // 16.0 ms
    REQUIRE(computeLiveRtTimeoutNs(48000.0, 2048) == 18'000'000ull); // 32.0 ms -> clamped to 18 ms cap

    auto mock = std::make_shared<MockPluginHostTransport>();
    REQUIRE(mock->spawn(TransportSpawnConfig{}));
    auto session = std::make_shared<SandboxWorkerSession>(mock, 1u);
    REQUIRE(session->allocateSlot() == 0);

    OutOfProcessPluginNode node(makeTestPluginDesc("test:deadline", "DeadlineTest", false), session, 0u);
    std::string err;
    REQUIRE(node.loadRemote(48000.0, 128, err));
    REQUIRE(node.effectiveLiveRtTimeoutNs() == 2'000'000ull);

    std::vector<float> l(128, 0.25f), r(128, 0.25f);
    node.processBlock(l.data(), r.data(), 128, {});
    REQUIRE(mock->lastRtTimeoutNs() == 2'000'000ull);

    // Scaling up to 1024-sample buffer raises deadline to 16 ms
    node.prepare(48000.0, 1024);
    REQUIRE(node.effectiveLiveRtTimeoutNs() == 16'000'000ull);
    node.processBlock(l.data(), r.data(), 128, {});
    REQUIRE(mock->lastRtTimeoutNs() == 16'000'000ull);

    // Explicit test override takes precedence over dynamic live deadline
    node.setLiveRtTimeoutOverrideNsForTest(3'500'000ull);
    REQUIRE(node.effectiveLiveRtTimeoutNs() == 3'500'000ull);
    node.processBlock(l.data(), r.data(), 128, {});
    REQUIRE(mock->lastRtTimeoutNs() == 3'500'000ull);

    // Offline bounce mode preserves 500 ms deadline regardless of live override
    node.setOfflineBounceMode(true);
    node.processBlock(l.data(), r.data(), 128, {});
    REQUIRE(mock->lastRtTimeoutNs() == kOfflineRtTimeoutNs);

    node.unloadRemote();
}

TEST_CASE("PluginHostProtocol editor overlay payloads round-trip and OpenEditor errors log non-silently",
          "[plugin_sandbox][protocol][editor]")
{
    using namespace leeos;

    // 1. OpenEditorRequest round-trip
    OpenEditorRequest req{};
    req.title = "Chopper";
    req.hostBounds = EditorHostBounds{100, 80, 1280, 720};
    req.parentWindowHandle = 0x12345678ull;
    req.attached = true;

    const auto encodedOpen = encodeOpenEditorPayload(req);
    OpenEditorRequest decodedOpen{};
    REQUIRE(decodeOpenEditorPayload(encodedOpen, decodedOpen));
    REQUIRE(decodedOpen.title == "Chopper");
    REQUIRE(decodedOpen.hostBounds.x == 100);
    REQUIRE(decodedOpen.hostBounds.y == 80);
    REQUIRE(decodedOpen.hostBounds.width == 1280);
    REQUIRE(decodedOpen.hostBounds.height == 720);
    REQUIRE(decodedOpen.parentWindowHandle == 0x12345678ull);
    REQUIRE(decodedOpen.attached == true);

    // Legacy title-only payload remains decodable
    std::vector<uint8_t> legacyPayload;
    appendString(legacyPayload, "LegacyTitle");
    OpenEditorRequest decodedLegacy{};
    REQUIRE(decodeOpenEditorPayload(legacyPayload, decodedLegacy));
    REQUIRE(decodedLegacy.title == "LegacyTitle");
    REQUIRE(decodedLegacy.attached == true);

    // 2. SetEditorBounds & SetEditorAttached round-trip + centered position calculation
    const EditorHostBounds newBounds{200, 150, 1600, 900};
    EditorHostBounds decodedBounds{};
    REQUIRE(decodeSetEditorBoundsPayload(encodeSetEditorBoundsPayload(newBounds), decodedBounds));
    REQUIRE(decodedBounds.x == 200);
    REQUIRE(decodedBounds.width == 1600);

    const auto pos = computeCenteredOverlayPosition(newBounds, 600, 400);
    REQUIRE(pos.x == 700);
    REQUIRE(pos.y == 400);

    SetEditorAttachedPayload attPayload{};
    attPayload.hostBounds = newBounds;
    attPayload.parentWindowHandle = 0xCAFEBABEull;
    attPayload.attached = 0u;
    SetEditorAttachedPayload decodedAtt{};
    REQUIRE(decodeSetEditorAttachedPayload(encodeSetEditorAttachedPayload(attPayload), decodedAtt));
    REQUIRE(decodedAtt.attached == 0u);
    REQUIRE(decodedAtt.parentWindowHandle == 0xCAFEBABEull);
    REQUIRE(decodedAtt.hostBounds.height == 900);

    // 3. Non-silent OpenEditor error logging and bounds/attach IPC via MockPluginHostTransport
    TempDirGuard logGuard("open_editor_err");
    REQUIRE(Logger::instance().init(logGuard.dir, 2));

    auto mock = std::make_shared<MockPluginHostTransport>();
    REQUIRE(mock->spawn(TransportSpawnConfig{}));
    auto session = std::make_shared<SandboxWorkerSession>(mock, 1u);
    REQUIRE(session->allocateSlot() == 0);

    OutOfProcessPluginNode node(makeTestPluginDesc("test:clap_err", "Chopper", false), session, 0u);
    std::string err;
    REQUIRE(node.loadRemote(48000.0, 128, err));

    mock->injectOpenEditorError("CLAP GUI API 'x11' unsupported by 'Chopper'");
    REQUIRE_FALSE(node.openExternalEditor("Chopper", newBounds, true, 0x1111ull));
    REQUIRE(node.lastEditorError().find("CLAP GUI API 'x11' unsupported") != std::string::npos);

    const auto logPath = Logger::instance().logFilePath();
    std::ifstream logIn(logPath);
    const std::string logText((std::istreambuf_iterator<char>(logIn)), std::istreambuf_iterator<char>());
    REQUIRE(logText.find("ERROR") != std::string::npos);
    REQUIRE(logText.find("[plugin]") != std::string::npos);
    REQUIRE(logText.find("CLAP GUI API 'x11' unsupported") != std::string::npos);

    // Clear error and verify OpenEditor, SetEditorBounds, SetEditorAttached, and unsolicited EditorAttachedChanged
    mock->injectOpenEditorError({});
    REQUIRE(node.openExternalEditor("Chopper", newBounds, true, 0x2222ull));
    REQUIRE(mock->lastOpenEditorRequest().attached == true);
    REQUIRE(mock->lastOpenEditorRequest().parentWindowHandle == 0x2222ull);

    REQUIRE(node.setExternalEditorBounds(EditorHostBounds{50, 60, 1000, 700}));
    REQUIRE(mock->lastEditorBounds().x == 50);
    REQUIRE(mock->editorBoundsUpdateCount() == 1);

    REQUIRE(node.setExternalEditorAttached(false, newBounds, 0x2222ull));
    REQUIRE_FALSE(mock->lastEditorAttached());

    mock->injectEditorAttachedChanged(0u, true);
    bool nowAttached = false;
    REQUIRE(node.pollExternalEditorAttachedChanged(nowAttached));
    REQUIRE(nowAttached == true);

    node.unloadRemote();
    Logger::instance().shutdown();
}

