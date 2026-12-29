#pragma once

#include "engine/AudioEngine.h"
#include "engine/DeviceController.h"
#include "model/ModalInputRouter.h"
#include "model/PaneLayout.h"
#include "model/PluginCatalog.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"
#include "ui/BrowserPane.h"
#include "ui/ChannelRackPane.h"
#include "ui/FuzzyPaletteOverlay.h"
#include "ui/MixerPane.h"
#include "ui/PianoRollPane.h"
#include "ui/PlaylistPane.h"
#include "ui/PluginEditorWindow.h"
#include "ui/StatuslineBar.h"
#include "ui/TransportBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace leeos
{

class WorkspaceComponent : public juce::Component,
                           private juce::Timer
{
public:
    WorkspaceComponent(AudioEngine& engine,
                       ProjectState& state,
                       DeviceController* deviceController = nullptr,
                       PluginCatalog* pluginCatalog = nullptr);
    ~WorkspaceComponent() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

    void handleKeyInput(const KeyInput& key);
    void dispatchCommand(const ProjectCommand& cmd);

    void simulateStepClick(int channel, int step);
    void simulateMiniPreviewClick(int channel);
    void simulateSplitterDrag(PaneSplitterId splitter, int x, int y);
    void simulateMixerFaderDrag(int stripIndex, float gainDb);
    void simulatePianoRollClick(int64_t tick, int midiNote);
    void simulatePlaylistClick(int trackIndex, int64_t startTick);
    bool activateFuzzyPaletteSelection();

    void refreshViews();
    void pollPluginHealth();
    void setOnQuitCallback(std::function<void()> cb);

    const ModalInputRouter& router() const noexcept { return router_; }
    const ProjectState& state() const noexcept { return state_; }
    const AudioEngine& engine() const noexcept { return engine_; }
    const FuzzyPaletteOverlay& fuzzyPalette() const noexcept { return fuzzyPalette_; }
    const PaneLayout& paneLayout() const noexcept { return paneLayout_; }

private:
    void timerCallback() override;
    GridContext makeGridContext() const;
    void syncFocusFromMouse(FocusedPane pane, CursorPos cursor);
    void rebuildFuzzyEntries();
    void executeFuzzyEntry(const FuzzyEntry& entry);
    void openPluginEditorWindow(IPluginNode* plugin, const std::string& title);
    void closePluginEditorWindow(IPluginNode* onlyIfMatching = nullptr);

    AudioEngine& engine_;
    ProjectState& state_;
    DeviceController* deviceController_ = nullptr;
    PluginCatalog* pluginCatalog_ = nullptr;
    ModalInputRouter router_;
    std::function<void()> onQuitRequested_;

    TransportBar transportBar_;
    BrowserPane browserPane_;
    ChannelRackPane channelRackPane_;
    PianoRollPane pianoRollPane_;
    PlaylistPane playlistPane_;
    MixerPane mixerPane_;
    StatuslineBar statuslineBar_;
    FuzzyPaletteOverlay fuzzyPalette_;
    IPluginNode* activeEditorPlugin_ = nullptr;
    IPluginNode* activeExternalEditorPlugin_ = nullptr;
    std::unique_ptr<PluginEditorWindow> editorWindow_;
    PaneLayout paneLayout_;
    WorkspacePaneRects lastPaneRects_{};
    PaneSplitterId activeSplitter_ = PaneSplitterId::None;
};

} // namespace leeos
