#include "TestHelpers.h"
#include "engine/ClapPluginHost.h"
#include "engine/JucePluginHost.h"
#include "engine/OutOfProcessPluginNode.h"
#include "engine/PluginSandboxManager.h"
#include "engine/TestPluginNode.h"
#include "model/PluginCatalog.h"
#include "ui/PluginEditorWindow.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

using namespace leeos;

TEST_CASE("TestPluginNode Synth renders finite audio, slides pitch, saves state, zero RT allocs", "[plugins][rt]")
{
    TestPluginNode synth(TestPluginMode::Synth, "TestSynth", 0);
    synth.prepare(48000.0, 512);
    REQUIRE(synth.descriptor().isInstrument);
    REQUIRE(synth.ownLatencySamples() == 0);
    REQUIRE(synth.paramCount() == 2);

    synth.setParamNormalized(TestPluginNode::kParamGain, 0.8f);
    synth.setParamNormalized(TestPluginNode::kParamSecondary, 0.35f);
    const auto saved = synth.saveStateBytes();
    REQUIRE_FALSE(saved.empty());

    TestPluginNode restored(TestPluginMode::Synth, "TestSynth", 0);
    restored.prepare(48000.0, 512);
    REQUIRE(restored.loadStateBytes(saved));
    REQUIRE(restored.getParamNormalized(TestPluginNode::kParamGain) == Catch::Approx(0.8f).margin(1e-5f));
    REQUIRE(restored.getParamNormalized(TestPluginNode::kParamSecondary) == Catch::Approx(0.35f).margin(1e-5f));

    std::vector<float> left(512, 0.0f);
    std::vector<float> right(512, 0.0f);
    std::array<PluginEvent, 2> events{
        PluginEvent{PluginEventKind::NoteOn, 0, 60, 0.9f, 0, 0.0f, 0},
        PluginEvent{PluginEventKind::PitchSlide, 64, 72, 1.0f, 0, 0.0f, 256}
    };
    PluginEventSlice slice{events.data(), static_cast<int>(events.size())};

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        synth.processBlock(left.data(), right.data(), 512, slice);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(left.data(), right.data(), 512);

    float peak = 0.0f;
    for (float s : left)
        peak = std::max(peak, std::abs(s));
    REQUIRE(peak > 0.05f);
}

TEST_CASE("TestPluginNode Effect delays impulse by exact latency and bypasses cleanly", "[plugins][rt]")
{
    TestPluginNode fx(TestPluginMode::Effect, "LookaheadFX", 512);
    fx.prepare(48000.0, 1024);
    REQUIRE_FALSE(fx.descriptor().isInstrument);
    REQUIRE(fx.ownLatencySamples() == 512);

    fx.setParamNormalized(TestPluginNode::kParamGain, 1.0f);
    fx.setParamNormalized(TestPluginNode::kParamSecondary, 0.0f);

    std::vector<float> left(1024, 0.0f);
    std::vector<float> right(1024, 0.0f);
    left[0] = 1.0f;
    right[0] = 1.0f;

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        fx.processBlock(left.data(), right.data(), 1024, PluginEventSlice{});
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(left.data(), right.data(), 1024);
    REQUIRE(left[0] == Catch::Approx(0.0f).margin(1e-6f));
    REQUIRE(left[512] == Catch::Approx(1.0f).margin(1e-5f));

    // Bypass returns 0 latency and passes impulse through at sample 0
    fx.setBypassed(true);
    REQUIRE(fx.ownLatencySamples() == 0);
    std::fill(left.begin(), left.end(), 0.0f);
    std::fill(right.begin(), right.end(), 0.0f);
    left[0] = 0.75f;
    right[0] = 0.75f;
    fx.processBlock(left.data(), right.data(), 1024, PluginEventSlice{});
    REQUIRE(left[0] == Catch::Approx(0.75f).margin(1e-6f));
}

TEST_CASE("ClapPluginHost and JucePluginHost report errors gracefully for missing binaries", "[plugins]")
{
    std::string err;
    const auto clapProbed = ClapPluginHost::probeBinary("/nonexistent/missing.clap", err);
    REQUIRE(clapProbed.empty());
    REQUIRE_FALSE(err.empty());

    PluginDescriptor badClap;
    badClap.id = "bad.clap";
    badClap.name = "MissingClap";
    badClap.path = "/nonexistent/missing.clap";
    badClap.format = PluginFormat::Clap;
    const auto clapLoaded = ClapPluginHost::loadPlugin(badClap, 48000.0, 512);
    REQUIRE_FALSE(clapLoaded.ok());
    REQUIRE_FALSE(clapLoaded.error.empty());

    std::string vstErr;
    const auto vstProbed = JucePluginHost::probeBinary("/nonexistent/missing.vst3", PluginFormat::Vst3, vstErr);
    REQUIRE(vstProbed.empty());
    REQUIRE_FALSE(vstErr.empty());

    PluginDescriptor badVst;
    badVst.id = "bad.vst3";
    badVst.name = "MissingVst3";
    badVst.path = "/nonexistent/missing.vst3";
    badVst.format = PluginFormat::Vst3;
    const auto vstLoaded = JucePluginHost::loadPlugin(badVst, 48000.0, 512);
    REQUIRE_FALSE(vstLoaded.ok());
    REQUIRE_FALSE(vstLoaded.error.empty());
}

TEST_CASE("PluginCatalog caches valid scans and blacklists crashing plugins via MockPluginScanner", "[plugins][scanner]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_test_plugin_scan";
    std::filesystem::remove_all(tempDir);
    std::filesystem::create_directories(tempDir / "plugins");

    const auto goodPath = tempDir / "plugins" / "good_synth.clap";
    const auto crashPath = tempDir / "plugins" / "bad_crash.clap";
    {
        std::ofstream(goodPath) << "dummy";
        std::ofstream(crashPath) << "dummy";
    }

    const auto cachePath = tempDir / "cache.json";
    const auto blacklistPath = tempDir / "blacklist.json";

    auto mock = std::make_unique<MockPluginScanner>();
    auto* mockPtr = mock.get();

    PluginDescriptor goodDesc;
    goodDesc.id = "com.test.goodsynth";
    goodDesc.name = "GoodSynth";
    goodDesc.vendor = "LeeOsTest";
    goodDesc.path = goodPath.string();
    goodDesc.format = PluginFormat::Clap;
    goodDesc.isInstrument = true;

    mockPtr->setProbeResult(goodPath.string(), ScanProbeResult{true, false, {goodDesc}, {}});
    mockPtr->setProbeResult(crashPath.string(), ScanProbeResult{false, true, {}, "SIGABRT"});

    PluginCatalog catalog(cachePath, blacklistPath, std::move(mock));
    const int found = catalog.scanDirectory(tempDir / "plugins");
    REQUIRE(found == 1);
    REQUIRE(catalog.isBlacklisted(crashPath.string()));
    REQUIRE(catalog.findByQuery("goodsynth", true).has_value());
    REQUIRE(mockPtr->probeCallCount() == 2);

    // Second scan on unchanged directory must hit cache & skip blacklist -> 0 probes!
    mockPtr->resetCallCount();
    const int foundSecond = catalog.scanDirectory(tempDir / "plugins");
    REQUIRE(foundSecond == 1);
    REQUIRE(mockPtr->probeCallCount() == 0);

    // Reload from disk cache in a fresh catalog
    auto mock2 = std::make_unique<MockPluginScanner>();
    auto* mock2Ptr = mock2.get();
    PluginCatalog reloaded(cachePath, blacklistPath, std::move(mock2));
    REQUIRE(reloaded.isBlacklisted(crashPath.string()));
    REQUIRE(reloaded.findByQuery("GoodSynth").has_value());
    REQUIRE(reloaded.scanDirectory(tempDir / "plugins") == 1);
    REQUIRE(mock2Ptr->probeCallCount() == 0);

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("SubprocessPluginScanner quarantines crashing scanner subprocess without crashing DAW", "[plugins][scanner]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_test_subprocess_crash";
    std::filesystem::remove_all(tempDir);
    std::filesystem::create_directories(tempDir);

    const auto cachePath = tempDir / "cache.json";
    const auto blacklistPath = tempDir / "blacklist.json";

    auto subScanner = std::make_unique<SubprocessPluginScanner>(LEEOS_SCANNER_EXECUTABLE);
    PluginCatalog catalog(cachePath, blacklistPath, std::move(subScanner));

    const auto res = catalog.probeSingle("__self_test_crash__", PluginFormat::Clap);
    REQUIRE_FALSE(res.ok);
    REQUIRE(res.crashed);
    REQUIRE(catalog.isBlacklisted("__self_test_crash__"));
    REQUIRE(std::filesystem::exists(blacklistPath));

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("Host smoke: DecentSampler VST3 loads, runs RunLoop, processes audio, and survives GUI inside per-plugin sandbox", "[.host_decent]")
{
    const std::string path = "/usr/lib/vst3/DecentSampler.vst3";
    if (!std::filesystem::exists(path))
        SKIP("DecentSampler.vst3 not installed");

#if defined(__linux__)
    if (std::getenv("FONTCONFIG_FILE") == nullptr && std::filesystem::exists("/etc/fonts/fonts.conf"))
        ::setenv("FONTCONFIG_FILE", "/etc/fonts/fonts.conf", 0);
#endif

    juce::ScopedJuceInitialiser_GUI juceGui;

    std::string err;
    auto probed = JucePluginHost::probeBinary(path, PluginFormat::Vst3, err);
    REQUIRE(err.empty());
    REQUIRE(!probed.empty());

#if defined(LEEOS_PLUGIN_HOST_EXECUTABLE)
    PluginSandboxManager mgr(LEEOS_PLUGIN_HOST_EXECUTABLE);
    mgr.setMode(SandboxMode::PerPlugin);

    auto loaded = mgr.loadPlugin(probed.front(), 48000.0, 128);
    REQUIRE(loaded.ok());
    REQUIRE(loaded.plugin != nullptr);

    std::vector<float> outL(128, 0.0f), outR(128, 0.0f);
    PluginEvent noteOn{PluginEventKind::NoteOn, 0, 60, 0.8f, 0, 0.0f, 0};
    loaded.plugin->processBlock(outL.data(), outR.data(), 128, PluginEventSlice{&noteOn, 1});
    loaded.plugin->processBlock(outL.data(), outR.data(), 128, PluginEventSlice{});
    leeos::test::assertBufferFinite(outL.data(), outR.data(), 128);

    // Open worker-owned floating GUI and wait for either normal operation or isolated crash.
    (void)loaded.plugin->openExternalEditor("DecentSampler");
    for (int i = 0; i < 25; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        (void)mgr.pollHealth();
    }

    std::fill(outL.begin(), outL.end(), 0.25f);
    std::fill(outR.begin(), outR.end(), 0.25f);
    loaded.plugin->processBlock(outL.data(), outR.data(), 128, PluginEventSlice{});
    leeos::test::assertBufferFinite(outL.data(), outR.data(), 128);

    if (loaded.plugin->healthState() == PluginHealthState::Crashed)
    {
        // Crashed worker must output silence and reload cleanly from cached state.
        float peak = 0.0f;
        for (float s : outL)
            peak = std::max(peak, std::abs(s));
        REQUIRE(peak == 0.0f);
        auto* oop = dynamic_cast<OutOfProcessPluginNode*>(loaded.plugin.get());
        REQUIRE(oop != nullptr);
        std::string reloadErr;
        REQUIRE(mgr.reloadNode(oop, 48000.0, 128, reloadErr));
        REQUIRE(oop->healthState() == PluginHealthState::Healthy);
    }
    else
    {
        loaded.plugin->closeExternalEditor();
    }

    mgr.shutdownAll();
#else
    SKIP("LEEOS_PLUGIN_HOST_EXECUTABLE not defined");
#endif
}

TEST_CASE("PluginCatalog::scanDirectory traverses recursively, prunes bundles, guards symlink cycles, and skips hidden subdirs", "[plugins][scanner]")
{
    const auto tempRoot = std::filesystem::temp_directory_path() / "leeos_test_recursive_scan";
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);

    // Hidden scan root (e.g. ~/.vst3 style) must still be traversed.
    const auto hiddenRoot = tempRoot / ".vst3";
    const auto nestedClap = hiddenRoot / "EssentialSounds" / "CLAP" / "NestedSynth.clap";
    const auto nestedVst3Bundle = hiddenRoot / "EssentialSounds" / "VST3" / "NestedComp.vst3";
    const auto nestedVst3Inner = nestedVst3Bundle / "Contents" / "x86_64-linux" / "NestedComp.so";
    const auto nestedLv2Bundle = hiddenRoot / "EssentialSounds" / "LV2" / "NestedEq.lv2";
    const auto nestedLv2Inner = nestedLv2Bundle / "NestedEq.so";
    const auto hiddenSubdirPlugin = hiddenRoot / ".cache" / "Ignored.clap";

    std::filesystem::create_directories(nestedClap.parent_path());
    std::filesystem::create_directories(nestedVst3Inner.parent_path());
    std::filesystem::create_directories(nestedLv2Inner.parent_path());
    std::filesystem::create_directories(hiddenSubdirPlugin.parent_path());

    auto touch = [](const std::filesystem::path& p) {
        std::ofstream ofs(p);
        ofs << "dummy";
    };
    touch(nestedClap);
    touch(nestedVst3Inner);
    touch(nestedLv2Inner);
    touch(hiddenSubdirPlugin);

    // Symlink cycle back to hiddenRoot
    std::filesystem::create_directory_symlink(hiddenRoot, hiddenRoot / "loop_back", ec);

    auto mock = std::make_unique<MockPluginScanner>();
    auto* mockPtr = mock.get();

    auto registerMock = [&](const std::filesystem::path& p, const std::string& id, PluginFormat fmt, bool isInst) {
        ScanProbeResult r;
        r.ok = true;
        PluginDescriptor d;
        d.id = id;
        d.name = id;
        d.path = p.string();
        d.format = fmt;
        d.isInstrument = isInst;
        r.plugins.push_back(d);
        mockPtr->setProbeResult(p.string(), r);
    };

    registerMock(nestedClap, "NestedSynth", PluginFormat::Clap, true);
    registerMock(nestedVst3Bundle, "NestedComp", PluginFormat::Vst3, false);
    registerMock(nestedLv2Bundle, "NestedEq", PluginFormat::Lv2, false);
    registerMock(hiddenSubdirPlugin, "Ignored", PluginFormat::Clap, true);

    PluginCatalog catalog(tempRoot / "cache.json", tempRoot / "blacklist.json", std::move(mock));
    const int found = catalog.scanDirectory(hiddenRoot);

    REQUIRE(found == 3);
    REQUIRE(mockPtr->probeCallCount() == 3);
    REQUIRE(catalog.findByQuery("NestedSynth").has_value());
    REQUIRE(catalog.findByQuery("NestedComp").has_value());
    REQUIRE(catalog.findByQuery("NestedEq").has_value());
    REQUIRE_FALSE(catalog.findByQuery("Ignored").has_value());

    std::filesystem::remove_all(tempRoot, ec);
}

TEST_CASE("ClapPluginNode GUI wrapper lifecycle, unsupported API error, and safe teardown guards",
          "[plugins][clap][gui]")
{
    struct FakeClapGuiState
    {
        bool apiSupported = true;
        bool createSucceeds = true;
        uint32_t width = 720u;
        uint32_t height = 420u;
        int createCalls = 0;
        int destroyCalls = 0;
        int hideCalls = 0;
    };

    static FakeClapGuiState gState;
    gState = FakeClapGuiState{};

    static const clap_plugin_gui_t kFakeGuiExt = {
        /* is_api_supported */ [](const clap_plugin_t*, const char* api, bool isFloating) -> bool {
            if (isFloating || api == nullptr)
                return false;
            return gState.apiSupported;
        },
        /* get_preferred_api */ [](const clap_plugin_t*, const char**, bool*) -> bool { return false; },
        /* create */ [](const clap_plugin_t*, const char*, bool) -> bool {
            ++gState.createCalls;
            return gState.createSucceeds;
        },
        /* destroy */ [](const clap_plugin_t*) {
            ++gState.destroyCalls;
        },
        /* set_scale */ [](const clap_plugin_t*, double) -> bool { return true; },
        /* get_size */ [](const clap_plugin_t*, uint32_t* w, uint32_t* h) -> bool {
            *w = gState.width;
            *h = gState.height;
            return true;
        },
        /* can_resize */ [](const clap_plugin_t*) -> bool { return true; },
        /* get_resize_hints */ [](const clap_plugin_t*, clap_gui_resize_hints_t*) -> bool { return false; },
        /* adjust_size */ [](const clap_plugin_t*, uint32_t*, uint32_t*) -> bool { return true; },
        /* set_size */ [](const clap_plugin_t*, uint32_t, uint32_t) -> bool { return true; },
        /* set_parent */ [](const clap_plugin_t*, const clap_window_t*) -> bool { return true; },
        /* set_transient */ [](const clap_plugin_t*, const clap_window_t*) -> bool { return false; },
        /* suggest_title */ [](const clap_plugin_t*, const char*) {},
        /* show */ [](const clap_plugin_t*) -> bool { return true; },
        /* hide */ [](const clap_plugin_t*) -> bool {
            ++gState.hideCalls;
            return true;
        }
    };

    clap_plugin_t fakePlugin{};
    fakePlugin.get_extension = [](const clap_plugin_t*, const char* id) -> const void* {
        if (id != nullptr && std::strcmp(id, CLAP_EXT_GUI) == 0)
            return &kFakeGuiExt;
        return nullptr;
    };

    REQUIRE(ClapPluginNode::selectClapGuiApi() != nullptr);

    PluginDescriptor desc{};
    desc.id = "test.clap.gui";
    desc.name = "FakeClapGui";
    desc.format = PluginFormat::Clap;

    // 1. Unsupported API returns nullptr with descriptive lastEditorError()
    gState.apiSupported = false;
    {
        ClapPluginNode node(desc, nullptr, nullptr, &fakePlugin);
        REQUIRE_FALSE(node.hasEditor());
        REQUIRE(node.createJuceEditorComponent() == nullptr);
        REQUIRE(node.lastEditorError().find("unsupported") != std::string::npos);
    }

    // 2. Supported API creates JUCE Component with queried size and destroys cleanly before peer attachment
    gState.apiSupported = true;
    gState.createCalls = 0;
    gState.destroyCalls = 0;
    {
        ClapPluginNode node(desc, nullptr, nullptr, &fakePlugin);
        REQUIRE(node.hasEditor());
        auto* comp = static_cast<juce::Component*>(node.createJuceEditorComponent());
        REQUIRE(comp != nullptr);
        REQUIRE(comp->getWidth() == 720);
        REQUIRE(comp->getHeight() == 420);
        REQUIRE(gState.createCalls == 1);
        REQUIRE(gState.destroyCalls == 0);
        delete comp;
        REQUIRE(gState.destroyCalls == 1);
    }

    // 3. Destroying ClapPluginNode while editor component is still alive tears down GUI once without double-destroy
    gState.createCalls = 0;
    gState.destroyCalls = 0;
    std::unique_ptr<juce::Component> orphanComp;
    {
        ClapPluginNode node(desc, nullptr, nullptr, &fakePlugin);
        orphanComp.reset(static_cast<juce::Component*>(node.createJuceEditorComponent()));
        REQUIRE(orphanComp != nullptr);
        REQUIRE(gState.createCalls == 1);
        REQUIRE(gState.destroyCalls == 0);
    }
    REQUIRE(gState.destroyCalls == 1);
    orphanComp.reset();
    REQUIRE(gState.destroyCalls == 1);
}

