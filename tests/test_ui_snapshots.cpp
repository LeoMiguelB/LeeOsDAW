#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
#include "model/ExpressionController.h"
#include "model/ProjectState.h"
#include "ui/ExpressionHudOverlay.h"
#include "ui/WorkspaceComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{

constexpr int kSnapshotWidth = 1280;
constexpr int kSnapshotHeight = 720;

void checkBoundsWithinParent(const juce::Component& parent,
                             const juce::Component& child,
                             const char* name)
{
    if (!child.isVisible())
        return;

    INFO("Checking visible child bounds: " << name);
    REQUIRE_FALSE(child.getBounds().isEmpty());
    REQUIRE(parent.getLocalBounds().contains(child.getBounds()));
}

void checkDockedSiblingsNoOverlap(leeos::WorkspaceComponent& workspace)
{
    struct NamedComponent
    {
        const char* name;
        const juce::Component* component;
    };

    const std::array<NamedComponent, 7> siblings{{
        {"TransportBar", &workspace.transportBar()},
        {"StatuslineBar", &workspace.statuslineBar()},
        {"BrowserPane", &workspace.browserPane()},
        {"ChannelRackPane", &workspace.channelRackPane()},
        {"PianoRollPane", &workspace.pianoRollPane()},
        {"PlaylistPane", &workspace.playlistPane()},
        {"MixerPane", &workspace.mixerPane()},
    }};

    for (const auto& s : siblings)
        checkBoundsWithinParent(workspace, *s.component, s.name);

    for (size_t i = 0; i < siblings.size(); ++i)
    {
        if (!siblings[i].component->isVisible())
            continue;

        for (size_t j = i + 1; j < siblings.size(); ++j)
        {
            if (!siblings[j].component->isVisible())
                continue;

            INFO("Checking non-overlap between " << siblings[i].name << " and " << siblings[j].name);
            REQUIRE_FALSE(siblings[i].component->getBounds().intersects(siblings[j].component->getBounds()));
        }
    }
}

void checkImageNonBlank(const juce::Image& img)
{
    REQUIRE(img.isValid());
    REQUIRE(img.getWidth() == kSnapshotWidth);
    REQUIRE(img.getHeight() == kSnapshotHeight);

    const auto firstPixel = img.getPixelAt(0, 0).getARGB();
    bool foundDistinct = false;
    for (int y = 0; y < img.getHeight() && !foundDistinct; y += 4)
    {
        for (int x = 0; x < img.getWidth(); x += 4)
        {
            if (img.getPixelAt(x, y).getARGB() != firstPixel)
            {
                foundDistinct = true;
                break;
            }
        }
    }
    REQUIRE(foundDistinct);
}

void maybeSaveSnapshot(const juce::Image& img, const std::string& filename)
{
    const char* envDir = std::getenv("LEEOS_UI_SNAPSHOT_DIR");
    if (envDir == nullptr || *envDir == '\0')
        return;

    const std::filesystem::path dir(envDir);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    REQUIRE_FALSE(ec);

    const std::filesystem::path outPath = dir / filename;
    juce::File outFile(outPath.string());
    if (outFile.existsAsFile())
        outFile.deleteFile();

    juce::FileOutputStream stream(outFile);
    REQUIRE(stream.openedOk());

    juce::PNGImageFormat png;
    REQUIRE(png.writeImageToStream(img, stream));
}

juce::Image renderWorkspaceAndVerify(leeos::WorkspaceComponent& workspace,
                                     const std::string& filename)
{
    workspace.refreshViews();
    checkDockedSiblingsNoOverlap(workspace);

    juce::Image img(juce::Image::ARGB, kSnapshotWidth, kSnapshotHeight, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }

    checkImageNonBlank(img);
    maybeSaveSnapshot(img, filename);
    return img;
}

void sendExCommand(leeos::WorkspaceComponent& workspace, const std::string& command)
{
    for (char c : command)
    {
        REQUIRE(workspace.keyPressed(
            juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
    }
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
}

struct SnapshotHarness
{
    juce::ScopedJuceInitialiser_GUI juceGui;
    leeos::AudioEngine engine;
    leeos::SampleLoader loader;
    leeos::ProjectState state;
    leeos::WorkspaceComponent workspace;

    SnapshotHarness()
        : loader(std::make_unique<leeos::ManualSampleExecutor>())
        , state(engine, loader)
        , workspace(engine, state, nullptr)
    {
        engine.prepareToPlay(48000.0, 128);
        workspace.setBounds(0, 0, kSnapshotWidth, kSnapshotHeight);
        workspace.resized();
    }

    ~SnapshotHarness()
    {
        engine.clearActivePlanForTeardown();
    }
};

} // namespace

TEST_CASE("UI snapshots: key WorkspaceComponent states at 1280x720 with layout invariants",
          "[ui][snapshots]")
{
    SECTION("01 default workspace")
    {
        SnapshotHarness h;
        renderWorkspaceAndVerify(h.workspace, "01_default_workspace.png");
    }

    SECTION("02 PLAY mode with 2D expression HUD")
    {
        SnapshotHarness h;
        REQUIRE(h.workspace.keyPressed(juce::KeyPress('t', juce::ModifierKeys::ctrlModifier, 0)));
        REQUIRE(h.workspace.router().mode() == leeos::InputMode::PlayQwerty);

        leeos::ExpressionController controller;
        controller.setCaptured(true);
        controller.applyDelta(120.0f, -80.0f);

        leeos::ExpressionHudOverlay hud;
        hud.updateFromController(controller);
        hud.setBounds(kSnapshotWidth - 260, 56, 240, 220);
        h.workspace.addAndMakeVisible(hud);

        renderWorkspaceAndVerify(h.workspace, "02_play_mode_expression_hud.png");
        h.workspace.removeChildComponent(&hud);
    }

    SECTION("03 Piano Roll open")
    {
        SnapshotHarness h;
        h.workspace.simulateStepClick(0, 0);
        REQUIRE(h.workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
        REQUIRE(h.workspace.keyPressed(juce::KeyPress('p', juce::ModifierKeys{}, 'p')));
        REQUIRE(h.state.pianoRollVisible());

        renderWorkspaceAndVerify(h.workspace, "03_piano_roll.png");
    }

    SECTION("04 Playlist open")
    {
        SnapshotHarness h;
        REQUIRE(h.workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
        REQUIRE(h.workspace.keyPressed(juce::KeyPress('a', juce::ModifierKeys{}, 'a')));
        REQUIRE(h.state.playlistVisible());
        h.workspace.simulatePlaylistClick(0, 0);

        renderWorkspaceAndVerify(h.workspace, "04_playlist.png");
    }

    SECTION("05 Help overlay via :help")
    {
        SnapshotHarness h;
        sendExCommand(h.workspace, ":help");
        REQUIRE(h.workspace.helpOverlay().isVisible());

        renderWorkspaceAndVerify(h.workspace, "05_help_overlay.png");
    }

    SECTION("06 Fuzzy Palette overlay")
    {
        SnapshotHarness h;
        REQUIRE(h.workspace.keyPressed(juce::KeyPress('/', juce::ModifierKeys{}, '/')));
        REQUIRE(h.workspace.router().mode() == leeos::InputMode::FuzzyPalette);
        for (char c : std::string("play"))
        {
            REQUIRE(h.workspace.keyPressed(
                juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
        }

        renderWorkspaceAndVerify(h.workspace, "06_fuzzy_palette.png");
    }

    SECTION("07 Export Progress overlay")
    {
        SnapshotHarness h;
        leeos::ProjectState::ExportSnapshot snap;
        snap.active = true;
        snap.framesDone = 240000;
        snap.totalFrames = 480000;
        snap.fraction = 0.5f;
        snap.phase = leeos::ExportPhase::Rendering;
        snap.format = leeos::ExportFormat::Wav32Float;
        snap.outputPath = "render_master.wav";

        auto& overlay = h.workspace.exportProgressOverlay();
        overlay.setViewData(snap);
        overlay.setBounds(h.workspace.getLocalBounds());
        overlay.setVisible(true);
        overlay.toFront(false);

        renderWorkspaceAndVerify(h.workspace, "07_export_progress.png");
    }
}

TEST_CASE("Real DocumentWindow focus round-trip preserves WorkspaceComponent keyboard routing",
          "[ui][focus][e2e]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, kSnapshotWidth, kSnapshotHeight);
    workspace.resized();

    juce::DocumentWindow mainWindow("LeeOsDAW Main", juce::Colours::black,
                                    juce::DocumentWindow::allButtons);
    mainWindow.setUsingNativeTitleBar(false);
    mainWindow.setContentNonOwned(&workspace, false);
    mainWindow.setBounds(0, 0, kSnapshotWidth, kSnapshotHeight);
    mainWindow.setVisible(true);
    mainWindow.toFront(true);
    workspace.grabKeyboardFocus();

#if JUCE_MODAL_LOOPS_PERMITTED
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        mm->runDispatchLoopUntil(50);
#endif

    juce::DocumentWindow secondaryWindow("Secondary Focus Stealer", juce::Colours::darkgrey,
                                         juce::DocumentWindow::closeButton);
    secondaryWindow.setUsingNativeTitleBar(false);
    secondaryWindow.setBounds(80, 80, 400, 300);
    secondaryWindow.setVisible(true);
    secondaryWindow.toFront(true);

#if JUCE_MODAL_LOOPS_PERMITTED
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        mm->runDispatchLoopUntil(50);
#endif

    secondaryWindow.setVisible(false);
    mainWindow.toFront(true);
    workspace.grabKeyboardFocus();

#if JUCE_MODAL_LOOPS_PERMITTED
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        mm->runDispatchLoopUntil(50);
#endif

    REQUIRE(workspace.keyPressed(juce::KeyPress('w', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.keyPressed(juce::KeyPress('l')));
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::Mixer);

    mainWindow.clearContentComponent();
    engine.clearActivePlanForTeardown();
}
