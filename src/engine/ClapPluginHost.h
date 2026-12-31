#pragma once

#include "engine/PluginNode.h"

#include <clap/clap.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace leeos
{

/**
 * @brief Native CLAP 1.2.2 plugin node implementing IPluginNode.
 *
 * Pre-allocates stereo scratch buffers and input event storage off-RT so
 * processBlock() performs zero heap allocations.
 */
class ClapPluginNode final : public IPluginNode
{
public:
    static constexpr std::size_t kMaxEventsPerBlock = 512;

    ClapPluginNode(PluginDescriptor desc,
                   void* libraryHandle,
                   const clap_plugin_entry_t* entry,
                   const clap_plugin_t* plugin,
                   std::unique_ptr<clap_host_t> host = nullptr);
    ~ClapPluginNode() override;

    ClapPluginNode(const ClapPluginNode&) = delete;
    ClapPluginNode& operator=(const ClapPluginNode&) = delete;

    const PluginDescriptor& descriptor() const noexcept override;
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void processBlock(float* left,
                      float* right,
                      int numSamples,
                      const PluginEventSlice& events) noexcept override;

    int ownLatencySamples() const noexcept override;
    bool isBypassed() const noexcept override;
    void setBypassed(bool bypassed) noexcept override;

    int paramCount() const noexcept override;
    PluginParamInfo paramInfo(int index) const override;
    void setParamNormalized(uint32_t paramId, float normalizedValue) noexcept override;
    float getParamNormalized(uint32_t paramId) const noexcept override;

    std::vector<uint8_t> saveStateBytes() const override;
    bool loadStateBytes(const std::vector<uint8_t>& bytes) override;

    bool hasEditor() const noexcept override;
    void* createJuceEditorComponent() override;
    std::string lastEditorError() const override;

    static const char* selectClapGuiApi() noexcept;
    const clap_host_t* clapHost() const noexcept { return host_.get(); }
    bool isConstructingThread() const noexcept { return std::this_thread::get_id() == mainThreadId_; }

    // Called by clap_host_t callbacks
    void onLatencyChanged() noexcept;
    void refreshParams();
    void onRequestCallback() noexcept;
    void onGuiResizeHintsChanged() noexcept;
    bool onGuiRequestResize(uint32_t width, uint32_t height) noexcept;
    bool onGuiRequestShow() noexcept;
    bool onGuiRequestHide() noexcept;
    void onGuiClosed(bool wasDestroyed) noexcept;
    bool onTimerRegister(uint32_t periodMs, clap_id* timerId) noexcept;
    bool onTimerUnregister(clap_id timerId) noexcept;
#if defined(__linux__)
    bool onPosixFdRegister(int fd, clap_posix_fd_flags_t flags) noexcept;
    bool onPosixFdModify(int fd, clap_posix_fd_flags_t flags) noexcept;
    bool onPosixFdUnregister(int fd) noexcept;
#endif

    struct GuiBridge;
    struct HostState;

private:
    struct ParamMeta
    {
        uint32_t id = 0;
        std::string name;
        double minValue = 0.0;
        double maxValue = 1.0;
        double defaultValue = 0.0;
    };

    union EventSlot
    {
        clap_event_header_t header;
        clap_event_note_t note;
        clap_event_note_expression_t expression;
        clap_event_param_value_t param;
    };

    static uint32_t CLAP_ABI inputEventsSize(const clap_input_events_t* list) noexcept;
    static const clap_event_header_t* CLAP_ABI inputEventsGet(const clap_input_events_t* list, uint32_t index) noexcept;
    static bool CLAP_ABI outputEventsTryPush(const clap_output_events_t* list, const clap_event_header_t* event) noexcept;

    double normalizedToPlain(uint32_t paramId, float normalized) const noexcept;
    float plainToNormalized(uint32_t paramId, double plain) const noexcept;
    void teardownGuiLockedOrSafe() noexcept;
    void teardownHostCallbacks() noexcept;

    PluginDescriptor descriptor_;
    void* libraryHandle_ = nullptr;
    const clap_plugin_entry_t* entry_ = nullptr;
    const clap_plugin_t* plugin_ = nullptr;
    std::unique_ptr<clap_host_t> host_;

    const clap_plugin_params_t* extParams_ = nullptr;
    const clap_plugin_latency_t* extLatency_ = nullptr;
    const clap_plugin_state_t* extState_ = nullptr;
    const clap_plugin_gui_t* extGui_ = nullptr;
    const clap_plugin_timer_support_t* extTimer_ = nullptr;
#if defined(__linux__)
    const clap_plugin_posix_fd_support_t* extPosixFd_ = nullptr;
#endif

    std::shared_ptr<GuiBridge> guiBridge_;
    std::shared_ptr<HostState> hostState_;
    std::thread::id mainThreadId_{};
    std::string lastEditorError_;

    std::atomic<bool> isActivated_{false};
    std::atomic<bool> isProcessing_{false};
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;

    std::atomic<bool> bypassed_{false};
    std::atomic<int> latencySamples_{0};
    int64_t steadyTime_ = 0;

    std::vector<ParamMeta> params_;
    std::vector<float> paramValues_;

    std::vector<float> scratchInL_;
    std::vector<float> scratchInR_;
    std::vector<float> scratchOutL_;
    std::vector<float> scratchOutR_;

    std::array<EventSlot, kMaxEventsPerBlock> eventStorage_{};
    uint32_t eventCount_ = 0;
    clap_input_events_t inputEvents_{};
    clap_output_events_t outputEvents_{};
};

class ClapPluginHost
{
public:
    static std::vector<PluginDescriptor> probeBinary(const std::string& path,
                                                     std::string& outError);

    static PluginLoadResult loadPlugin(const PluginDescriptor& desc,
                                       double sampleRate,
                                       int maxBlockSize);
};

} // namespace leeos
