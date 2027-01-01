#include "engine/JucePluginHost.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>

namespace leeos
{
namespace
{

std::shared_ptr<juce::AudioPluginFormatManager> sharedPluginFormatManager()
{
    static std::mutex mutex;
    static std::weak_ptr<juce::AudioPluginFormatManager> cached;

    std::lock_guard<std::mutex> lock(mutex);
    if (auto existing = cached.lock())
        return existing;

    auto mgr = std::make_shared<juce::AudioPluginFormatManager>();
    juce::addDefaultFormatsToManager(*mgr);
    cached = mgr;
    return mgr;
}

juce::AudioPluginFormat* findFormatFor(juce::AudioPluginFormatManager& manager, PluginFormat fmt)
{
    const juce::String targetName = (fmt == PluginFormat::Vst3) ? "VST3" : "LV2";
    for (int i = 0; i < manager.getNumFormats(); ++i)
    {
        auto* f = manager.getFormat(i);
        if (f != nullptr && f->getName().equalsIgnoreCase(targetName))
            return f;
    }
    return nullptr;
}

PluginDescriptor fromJuceDesc(const juce::PluginDescription& jd, PluginFormat fmt)
{
    PluginDescriptor d;
    d.id = jd.createIdentifierString().toStdString();
    d.name = jd.name.toStdString();
    d.vendor = jd.manufacturerName.toStdString();
    d.path = jd.fileOrIdentifier.toStdString();
    d.format = fmt;
    d.isInstrument = jd.isInstrument;
    d.numInputs = jd.numInputChannels;
    d.numOutputs = jd.numOutputChannels;

    std::error_code ec;
    const auto ftime = std::filesystem::last_write_time(d.path, ec);
    if (!ec)
        d.fileMtime = static_cast<int64_t>(ftime.time_since_epoch().count());
    return d;
}

} // namespace

JucePluginNode::JucePluginNode(PluginDescriptor desc,
                               std::shared_ptr<juce::AudioPluginFormatManager> formatManager,
                               std::unique_ptr<juce::AudioPluginInstance> instance)
    : descriptor_(std::move(desc))
    , formatManager_(std::move(formatManager))
    , instance_(std::move(instance))
{
}

JucePluginNode::~JucePluginNode()
{
    if (instance_ != nullptr)
    {
        if (prepared_)
            instance_->releaseResources();
        instance_.reset();
    }
}

const PluginDescriptor& JucePluginNode::descriptor() const noexcept
{
    return descriptor_;
}

void JucePluginNode::prepare(double sampleRate, int maxBlockSize)
{
    const double sr = (sampleRate > 0.0) ? sampleRate : 48000.0;
    const int bs = std::max(1, maxBlockSize);

    if (prepared_ && sr == preparedSampleRate_ && bs == maxBlockSize_)
        return;

    maxBlockSize_ = bs;
    preparedSampleRate_ = sr;

    const int numChannels = (instance_ != nullptr)
        ? std::max(2, std::max(instance_->getTotalNumInputChannels(),
                               instance_->getTotalNumOutputChannels()))
        : 2;

    audioBuffer_.setSize(numChannels, maxBlockSize_, false, true, false);
    midiBuffer_.ensureSize(4096);

    if (instance_ != nullptr)
    {
        if (prepared_)
            instance_->releaseResources();
        instance_->setRateAndBufferSizeDetails(sr, maxBlockSize_);
        instance_->prepareToPlay(sr, maxBlockSize_);
        prepared_ = true;
    }
}

void JucePluginNode::reset() noexcept
{
    if (instance_ != nullptr)
        instance_->reset();
}

void JucePluginNode::processBlock(float* left,
                                  float* right,
                                  int numSamples,
                                  const PluginEventSlice& events) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    if (bypassed_.load(std::memory_order_relaxed) || instance_ == nullptr)
        return;

    const int n = std::min(numSamples, audioBuffer_.getNumSamples());
    juce::AudioBuffer<float> blockView(audioBuffer_.getArrayOfWritePointers(),
                                       audioBuffer_.getNumChannels(),
                                       n);
    blockView.clear();
    if (!descriptor_.isInstrument && instance_->getTotalNumInputChannels() > 0)
    {
        std::memcpy(blockView.getWritePointer(0), left, static_cast<size_t>(n) * sizeof(float));
        if (blockView.getNumChannels() > 1)
            std::memcpy(blockView.getWritePointer(1), right, static_cast<size_t>(n) * sizeof(float));
    }

    midiBuffer_.clear();
    if (events.events != nullptr)
    {
        for (int i = 0; i < events.count; ++i)
        {
            const auto& ev = events.events[i];
            const int offset = std::clamp(ev.sampleOffset, 0, n - 1);
            switch (ev.kind)
            {
                case PluginEventKind::NoteOn:
                {
                    const auto vel = static_cast<uint8_t>(std::clamp(std::lround(ev.velocity * 127.0f), 1L, 127L));
                    midiBuffer_.addEvent(juce::MidiMessage::noteOn(1, std::clamp(ev.midiNote, 0, 127), vel), offset);
                    break;
                }
                case PluginEventKind::NoteOff:
                {
                    midiBuffer_.addEvent(juce::MidiMessage::noteOff(1, std::clamp(ev.midiNote, 0, 127)), offset);
                    break;
                }
                case PluginEventKind::PitchSlide:
                {
                    const int bend = std::clamp(8192 + (ev.midiNote - 60) * 682, 0, 16383);
                    midiBuffer_.addEvent(juce::MidiMessage::pitchWheel(1, bend), offset);
                    break;
                }
                case PluginEventKind::ParamChange:
                {
                    setParamNormalized(ev.paramId, ev.paramValue);
                    break;
                }
            }
        }
    }

    instance_->processBlock(blockView, midiBuffer_);

    std::memcpy(left, blockView.getReadPointer(0), static_cast<size_t>(n) * sizeof(float));
    if (blockView.getNumChannels() > 1)
        std::memcpy(right, blockView.getReadPointer(1), static_cast<size_t>(n) * sizeof(float));
    else
        std::memcpy(right, blockView.getReadPointer(0), static_cast<size_t>(n) * sizeof(float));
}

int JucePluginNode::ownLatencySamples() const noexcept
{
    if (bypassed_.load(std::memory_order_relaxed) || instance_ == nullptr)
        return 0;
    return std::max(0, instance_->getLatencySamples());
}

bool JucePluginNode::isBypassed() const noexcept
{
    return bypassed_.load(std::memory_order_relaxed);
}

void JucePluginNode::setBypassed(bool bypassed) noexcept
{
    bypassed_.store(bypassed, std::memory_order_relaxed);
}

int JucePluginNode::paramCount() const noexcept
{
    if (instance_ == nullptr)
        return 0;
    return instance_->getParameters().size();
}

PluginParamInfo JucePluginNode::paramInfo(int index) const
{
    PluginParamInfo info;
    if (instance_ == nullptr)
        return info;

    const auto& params = instance_->getParameters();
    if (index < 0 || index >= params.size())
        return info;

    auto* p = params[index];
    info.id = static_cast<uint32_t>(index);
    info.name = p->getName(64).toStdString();
    info.defaultNormalized = p->getDefaultValue();
    info.currentNormalized = p->getValue();
    info.formattedValue = p->getCurrentValueAsText().toStdString();
    return info;
}

void JucePluginNode::setParamNormalized(uint32_t paramId, float normalizedValue) noexcept
{
    if (instance_ == nullptr)
        return;

    const auto& params = instance_->getParameters();
    const int idx = static_cast<int>(paramId);
    if (idx < 0 || idx >= params.size())
        return;

    params[idx]->setValue(std::clamp(normalizedValue, 0.0f, 1.0f));
}

float JucePluginNode::getParamNormalized(uint32_t paramId) const noexcept
{
    if (instance_ == nullptr)
        return 0.0f;

    const auto& params = instance_->getParameters();
    const int idx = static_cast<int>(paramId);
    if (idx < 0 || idx >= params.size())
        return 0.0f;

    return params[idx]->getValue();
}

std::vector<uint8_t> JucePluginNode::saveStateBytes() const
{
    if (instance_ == nullptr)
        return {};

    juce::MemoryBlock block;
    instance_->getStateInformation(block);
    const auto* raw = static_cast<const uint8_t*>(block.getData());
    return std::vector<uint8_t>(raw, raw + block.getSize());
}

bool JucePluginNode::loadStateBytes(const std::vector<uint8_t>& bytes)
{
    if (instance_ == nullptr || bytes.empty())
        return false;

    instance_->setStateInformation(bytes.data(), static_cast<int>(bytes.size()));
    return true;
}

void JucePluginNode::setOfflineBounceMode(bool offline) noexcept
{
    if (instance_ != nullptr)
        instance_->setNonRealtime(offline);
}

bool JucePluginNode::hasEditor() const noexcept
{
    return instance_ != nullptr && instance_->hasEditor();
}

void* JucePluginNode::createJuceEditorComponent()
{
    if (instance_ == nullptr)
        return nullptr;
    return static_cast<void*>(instance_->createEditorAndMakeActive());
}

std::vector<PluginDescriptor> JucePluginHost::probeBinary(const std::string& path,
                                                          PluginFormat format,
                                                          std::string& outError)
{
    outError.clear();
    if (path.empty())
    {
        outError = "Plugin path is empty.";
        return {};
    }

    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
    {
        outError = "Plugin file not found: " + path;
        return {};
    }

    juce::AudioPluginFormatManager manager;
    juce::addDefaultFormatsToManager(manager);

    auto* juceFmt = findFormatFor(manager, format);
    if (juceFmt == nullptr)
    {
        outError = std::string("Plugin format not supported in this build: ") + pluginFormatName(format);
        return {};
    }

    juce::OwnedArray<juce::PluginDescription> found;
    juceFmt->findAllTypesForFile(found, juce::String(path));

    if (found.isEmpty())
    {
        outError = "No valid " + std::string(pluginFormatName(format)) + " plugins found in: " + path;
        return {};
    }

    std::vector<PluginDescriptor> results;
    results.reserve(static_cast<size_t>(found.size()));
    for (const auto* jd : found)
    {
        if (jd != nullptr)
            results.push_back(fromJuceDesc(*jd, format));
    }
    return results;
}

PluginLoadResult JucePluginHost::loadPlugin(const PluginDescriptor& desc,
                                            double sampleRate,
                                            int maxBlockSize)
{
    PluginLoadResult result;
    if (desc.path.empty())
    {
        result.error = "Plugin descriptor has empty path.";
        return result;
    }

    std::error_code ec;
    if (!std::filesystem::exists(desc.path, ec))
    {
        result.error = "Plugin binary not found: " + desc.path;
        return result;
    }

    auto manager = sharedPluginFormatManager();

    auto* juceFmt = findFormatFor(*manager, desc.format);
    if (juceFmt == nullptr)
    {
        result.error = std::string("Plugin format not supported: ") + pluginFormatName(desc.format);
        return result;
    }

    juce::OwnedArray<juce::PluginDescription> found;
    juceFmt->findAllTypesForFile(found, juce::String(desc.path));
    if (found.isEmpty())
    {
        result.error = "No valid plugin types found in: " + desc.path;
        return result;
    }

    const juce::PluginDescription* chosen = found[0];
    for (const auto* jd : found)
    {
        if (jd != nullptr && (jd->createIdentifierString().toStdString() == desc.id ||
                              jd->name.toStdString() == desc.name))
        {
            chosen = jd;
            break;
        }
    }

    juce::String errMsg;
    auto instance = manager->createPluginInstance(*chosen, sampleRate, maxBlockSize, errMsg);
    if (instance == nullptr)
    {
        result.error = errMsg.isNotEmpty()
            ? errMsg.toStdString()
            : ("Failed to instantiate plugin: " + desc.name);
        return result;
    }

    auto node = std::make_shared<JucePluginNode>(desc, std::move(manager), std::move(instance));
    node->prepare(sampleRate, maxBlockSize);
    result.plugin = std::move(node);
    return result;
}

} // namespace leeos
