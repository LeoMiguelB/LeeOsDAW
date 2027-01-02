#include "engine/TestPluginNode.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace leeos
{

namespace
{

constexpr double kTwoPi = 6.28318530717958647692;
constexpr uint32_t kStateMagic = 0x4C454F54u; // "LEOT"
constexpr uint32_t kStateVersion = 1u;

struct SerializedTestState
{
    uint32_t magic = kStateMagic;
    uint32_t version = kStateVersion;
    uint32_t mode = 0;
    int32_t latencySamples = 0;
    float param0 = 0.0f;
    float param1 = 0.0f;
    uint32_t bypassed = 0;
};

float clampNormalized(float v) noexcept
{
    if (!std::isfinite(v))
        return 0.0f;
    return std::clamp(v, 0.0f, 1.0f);
}

std::string formatPercent(float v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f%%", static_cast<double>(v) * 100.0);
    return std::string(buf);
}

} // namespace

TestPluginNode::TestPluginNode(TestPluginMode mode,
                               std::string name,
                               int latencySamples)
    : mode_(mode)
    , latencySamples_(mode == TestPluginMode::Effect ? std::max(0, latencySamples) : 0)
{
    descriptor_.id = std::string(mode == TestPluginMode::Synth ? "test.synth." : "test.effect.") + name;
    descriptor_.name = std::move(name);
    descriptor_.vendor = "LeeOsDAW";
    descriptor_.path = "builtin://test/" + descriptor_.name;
    descriptor_.format = PluginFormat::Test;
    descriptor_.isInstrument = (mode == TestPluginMode::Synth);
    descriptor_.numInputs = (mode == TestPluginMode::Synth) ? 0 : 2;
    descriptor_.numOutputs = 2;
    descriptor_.fileMtime = 0;

    if (mode_ == TestPluginMode::Synth)
    {
        param0_.store(0.7f, std::memory_order_relaxed);
        param1_.store(0.5f, std::memory_order_relaxed);
    }
    else
    {
        param0_.store(1.0f, std::memory_order_relaxed);
        param1_.store(0.0f, std::memory_order_relaxed);
        delayLine_.allocate(latencySamples_);
    }
}

const PluginDescriptor& TestPluginNode::descriptor() const noexcept
{
    return descriptor_;
}

void TestPluginNode::prepare(double sampleRate, int /*maxBlockSize*/)
{
    if (sampleRate > 0.0)
        sampleRate_ = sampleRate;

    if (mode_ == TestPluginMode::Effect && delayLine_.delaySamples() != latencySamples_)
        delayLine_.allocate(latencySamples_);

    prepared_.store(true, std::memory_order_relaxed);
    reset();
}

void TestPluginNode::reset() noexcept
{
    for (auto& v : voices_)
        v = Voice{};
    voiceAgeCounter_ = 0;
    delayLine_.reset();
}

void TestPluginNode::setOfflineBounceMode(bool offline) noexcept
{
    if (strictContractMode_.load(std::memory_order_relaxed) && offline
        && loadStateCalled_.load(std::memory_order_relaxed)
        && !offlineBounceMode_.load(std::memory_order_relaxed))
    {
        offlineOrderViolation_.store(true, std::memory_order_relaxed);
        contractViolationCount_.fetch_add(1u, std::memory_order_relaxed);
    }
    offlineBounceMode_.store(offline, std::memory_order_relaxed);
}

void TestPluginNode::setStrictContractMode(bool enabled) noexcept
{
    strictContractMode_.store(enabled, std::memory_order_relaxed);
}

bool TestPluginNode::isStrictContractMode() const noexcept
{
    return strictContractMode_.load(std::memory_order_relaxed);
}

void TestPluginNode::resetContractTracking() noexcept
{
    prepared_.store(false, std::memory_order_relaxed);
    offlineBounceMode_.store(false, std::memory_order_relaxed);
    loadStateCalled_.store(false, std::memory_order_relaxed);
    prepareViolation_.store(false, std::memory_order_relaxed);
    offlineOrderViolation_.store(false, std::memory_order_relaxed);
    invalidOffsetViolation_.store(false, std::memory_order_relaxed);
    nonMonotonicOffsetViolation_.store(false, std::memory_order_relaxed);
    contractViolationCount_.store(0u, std::memory_order_relaxed);
}

uint32_t TestPluginNode::contractViolationCount() const noexcept
{
    return contractViolationCount_.load(std::memory_order_relaxed);
}

bool TestPluginNode::sawPrepareBeforeProcess() const noexcept
{
    return !prepareViolation_.load(std::memory_order_relaxed);
}

bool TestPluginNode::sawOfflineModeBeforeLoadState() const noexcept
{
    return !offlineOrderViolation_.load(std::memory_order_relaxed);
}

bool TestPluginNode::sawInvalidEventOffset() const noexcept
{
    return invalidOffsetViolation_.load(std::memory_order_relaxed);
}

bool TestPluginNode::sawNonMonotonicEventOffset() const noexcept
{
    return nonMonotonicOffsetViolation_.load(std::memory_order_relaxed);
}

void TestPluginNode::resetObservation() noexcept
{
    observedEventCount_.store(0, std::memory_order_relaxed);
}

int TestPluginNode::observedEventCount() const noexcept
{
    return observedEventCount_.load(std::memory_order_relaxed);
}

TestPluginNode::ObservedEvent TestPluginNode::observedEvent(int index) const noexcept
{
    if (index < 0 || index >= observedEventCount_.load(std::memory_order_relaxed))
        return {};
    return observedEvents_[static_cast<std::size_t>(index)];
}

static void recordObservedEvent(
    std::array<TestPluginNode::ObservedEvent, TestPluginNode::kMaxObservedEvents>& events,
    std::atomic<int>& count,
    const PluginEvent& ev) noexcept
{
    const int index = count.load(std::memory_order_relaxed);
    if (index >= static_cast<int>(events.size()))
        return;
    events[static_cast<std::size_t>(index)] = TestPluginNode::ObservedEvent{
        ev.kind, ev.sampleOffset, ev.midiNote, ev.velocity};
    count.store(index + 1, std::memory_order_relaxed);
}

void TestPluginNode::handleEvent(const PluginEvent& ev) noexcept
{
    switch (ev.kind)
    {
        case PluginEventKind::NoteOn:
            if (mode_ == TestPluginMode::Synth)
                triggerNoteOn(ev.midiNote, ev.velocity);
            break;
        case PluginEventKind::NoteOff:
            if (mode_ == TestPluginMode::Synth)
                triggerNoteOff(ev.midiNote);
            break;
        case PluginEventKind::PitchSlide:
            if (mode_ == TestPluginMode::Synth)
                triggerPitchSlide(ev.midiNote, ev.slideDurationSamples);
            break;
        case PluginEventKind::ParamChange:
            setParamNormalized(ev.paramId, ev.paramValue);
            break;
    }
}

void TestPluginNode::triggerNoteOn(int midiNote, float velocity) noexcept
{
    int targetIdx = -1;
    uint64_t oldestAge = UINT64_MAX;
    int oldestIdx = 0;

    for (int i = 0; i < kNumVoices; ++i)
    {
        if (!voices_[static_cast<std::size_t>(i)].active)
        {
            targetIdx = i;
            break;
        }
        if (voices_[static_cast<std::size_t>(i)].age < oldestAge)
        {
            oldestAge = voices_[static_cast<std::size_t>(i)].age;
            oldestIdx = i;
        }
    }

    if (targetIdx < 0)
        targetIdx = oldestIdx;

    auto& v = voices_[static_cast<std::size_t>(targetIdx)];
    v.active = true;
    v.releasing = false;
    v.midiNote = std::clamp(midiNote, 0, 127);
    v.velocity = std::clamp(velocity, 0.0f, 1.0f);
    v.phase = 0.0;
    v.currentSemitones = static_cast<double>(v.midiNote);
    v.slideStartSemitones = v.currentSemitones;
    v.slideTargetSemitones = v.currentSemitones;
    v.slideTotalSamples = 0;
    v.slideSamplesRemaining = 0;
    v.env = 1.0f;
    v.age = ++voiceAgeCounter_;
}

void TestPluginNode::triggerNoteOff(int midiNote) noexcept
{
    for (auto& v : voices_)
    {
        if (v.active && !v.releasing && v.midiNote == midiNote)
            v.releasing = true;
    }
}

void TestPluginNode::triggerPitchSlide(int targetMidiNote, int durationSamples) noexcept
{
    const double target = static_cast<double>(std::clamp(targetMidiNote, 0, 127));
    const int total = std::max(1, durationSamples);

    for (auto& v : voices_)
    {
        if (v.active && !v.releasing)
        {
            v.slideStartSemitones = v.currentSemitones;
            v.slideTargetSemitones = target;
            v.slideTotalSamples = total;
            v.slideSamplesRemaining = total;
        }
    }
}

void TestPluginNode::processBlock(float* left,
                                  float* right,
                                  int numSamples,
                                  const PluginEventSlice& events) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    if (strictContractMode_.load(std::memory_order_relaxed))
    {
        if (!prepared_.load(std::memory_order_relaxed))
        {
            prepareViolation_.store(true, std::memory_order_relaxed);
            contractViolationCount_.fetch_add(1u, std::memory_order_relaxed);
        }

        if (events.events != nullptr && events.count > 0)
        {
            int prevOffset = -1;
            for (int e = 0; e < events.count; ++e)
            {
                const int offset = events.events[e].sampleOffset;
                if (offset < 0 || offset >= numSamples)
                {
                    invalidOffsetViolation_.store(true, std::memory_order_relaxed);
                    contractViolationCount_.fetch_add(1u, std::memory_order_relaxed);
                }
                if (e > 0 && offset < prevOffset)
                {
                    nonMonotonicOffsetViolation_.store(true, std::memory_order_relaxed);
                    contractViolationCount_.fetch_add(1u, std::memory_order_relaxed);
                }
                prevOffset = offset;
            }
        }
    }

    const bool bypassed = bypassed_.load(std::memory_order_relaxed);
    if (bypassed)
    {
        if (events.events != nullptr)
        {
            for (int e = 0; e < events.count; ++e)
            {
                if (events.events[e].kind == PluginEventKind::ParamChange)
                    setParamNormalized(events.events[e].paramId, events.events[e].paramValue);
                else
                    recordObservedEvent(observedEvents_, observedEventCount_, events.events[e]);
            }
        }
        if (mode_ == TestPluginMode::Synth)
        {
            std::fill(left, left + numSamples, 0.0f);
            std::fill(right, right + numSamples, 0.0f);
        }
        return;
    }

    int eventIdx = 0;
    const int eventCount = (events.events != nullptr) ? events.count : 0;

    if (mode_ == TestPluginMode::Synth)
    {
        const double invSampleRate = (sampleRate_ > 0.0) ? (1.0 / sampleRate_) : (1.0 / 48000.0);
        const float releaseStep = static_cast<float>(1.0 / std::max(1.0, 0.005 * sampleRate_));

        for (int i = 0; i < numSamples; ++i)
        {
            while (eventIdx < eventCount && events.events[eventIdx].sampleOffset <= i)
            {
                recordObservedEvent(observedEvents_, observedEventCount_, events.events[eventIdx]);
                handleEvent(events.events[eventIdx]);
                ++eventIdx;
            }

            const float gain = param0_.load(std::memory_order_relaxed);
            const float brightness = param1_.load(std::memory_order_relaxed);

            float sum = 0.0f;
            for (auto& v : voices_)
            {
                if (!v.active)
                    continue;

                if (v.slideSamplesRemaining > 0 && v.slideTotalSamples > 0)
                {
                    --v.slideSamplesRemaining;
                    const double t = 1.0 - static_cast<double>(v.slideSamplesRemaining)
                                         / static_cast<double>(v.slideTotalSamples);
                    v.currentSemitones = v.slideStartSemitones
                                       + (v.slideTargetSemitones - v.slideStartSemitones) * t;
                }

                const double freq = 440.0 * std::exp2((v.currentSemitones - 69.0) / 12.0);
                const float sine = static_cast<float>(std::sin(kTwoPi * v.phase));
                const float saw = static_cast<float>(2.0 * v.phase - 1.0);
                const float osc = (1.0f - brightness) * sine + brightness * saw;

                sum += osc * v.velocity * v.env * gain * 0.25f;

                v.phase += freq * invSampleRate;
                if (v.phase >= 1.0)
                    v.phase -= std::floor(v.phase);

                if (v.releasing)
                {
                    v.env -= releaseStep;
                    if (v.env <= 0.0f)
                    {
                        v.env = 0.0f;
                        v.active = false;
                        v.releasing = false;
                    }
                }
            }

            left[i] = sum;
            right[i] = sum;
        }
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            while (eventIdx < eventCount && events.events[eventIdx].sampleOffset <= i)
            {
                handleEvent(events.events[eventIdx]);
                ++eventIdx;
            }

            const float gain = param0_.load(std::memory_order_relaxed);
            const float drive = param1_.load(std::memory_order_relaxed);

            float l = left[i];
            float r = right[i];
            delayLine_.processSample(l, r);

            l *= gain;
            r *= gain;

            if (events.sidechainL != nullptr && events.sidechainR != nullptr)
            {
                const float scPeak = std::max(std::abs(events.sidechainL[i]), std::abs(events.sidechainR[i]));
                if (scPeak > 0.05f)
                {
                    const float duck = 1.0f / (1.0f + 8.0f * (scPeak - 0.05f));
                    l *= duck;
                    r *= duck;
                }
            }

            if (drive > 0.0f)
            {
                const float k = 1.0f + drive * 4.0f;
                const float norm = 1.0f / std::tanh(k);
                l = std::tanh(l * k) * norm;
                r = std::tanh(r * k) * norm;
            }

            left[i] = l;
            right[i] = r;
        }
    }

    while (eventIdx < eventCount)
    {
        handleEvent(events.events[eventIdx]);
        ++eventIdx;
    }
}

int TestPluginNode::ownLatencySamples() const noexcept
{
    if (bypassed_.load(std::memory_order_relaxed))
        return 0;
    return latencySamples_;
}

bool TestPluginNode::isBypassed() const noexcept
{
    return bypassed_.load(std::memory_order_relaxed);
}

void TestPluginNode::setBypassed(bool bypassed) noexcept
{
    bypassed_.store(bypassed, std::memory_order_relaxed);
}

int TestPluginNode::paramCount() const noexcept
{
    return 2;
}

PluginParamInfo TestPluginNode::paramInfo(int index) const
{
    PluginParamInfo info;
    if (index == 0)
    {
        info.id = kParamGain;
        info.name = "Gain";
        info.defaultNormalized = (mode_ == TestPluginMode::Synth) ? 0.7f : 1.0f;
        info.currentNormalized = param0_.load(std::memory_order_relaxed);
        info.formattedValue = formatPercent(info.currentNormalized);
    }
    else if (index == 1)
    {
        info.id = kParamSecondary;
        info.name = (mode_ == TestPluginMode::Synth) ? "Brightness" : "Drive";
        info.defaultNormalized = (mode_ == TestPluginMode::Synth) ? 0.5f : 0.0f;
        info.currentNormalized = param1_.load(std::memory_order_relaxed);
        info.formattedValue = formatPercent(info.currentNormalized);
    }
    return info;
}

void TestPluginNode::setParamNormalized(uint32_t paramId, float normalizedValue) noexcept
{
    const float clamped = clampNormalized(normalizedValue);
    if (paramId == kParamGain)
        param0_.store(clamped, std::memory_order_relaxed);
    else if (paramId == kParamSecondary)
        param1_.store(clamped, std::memory_order_relaxed);
}

float TestPluginNode::getParamNormalized(uint32_t paramId) const noexcept
{
    if (paramId == kParamGain)
        return param0_.load(std::memory_order_relaxed);
    if (paramId == kParamSecondary)
        return param1_.load(std::memory_order_relaxed);
    return 0.0f;
}

std::vector<uint8_t> TestPluginNode::saveStateBytes() const
{
    SerializedTestState state;
    state.magic = kStateMagic;
    state.version = kStateVersion;
    state.mode = static_cast<uint32_t>(mode_);
    state.latencySamples = latencySamples_;
    state.param0 = param0_.load(std::memory_order_relaxed);
    state.param1 = param1_.load(std::memory_order_relaxed);
    state.bypassed = bypassed_.load(std::memory_order_relaxed) ? 1u : 0u;

    std::vector<uint8_t> bytes(sizeof(SerializedTestState));
    std::memcpy(bytes.data(), &state, sizeof(SerializedTestState));
    return bytes;
}

bool TestPluginNode::loadStateBytes(const std::vector<uint8_t>& bytes)
{
    loadStateCalled_.store(true, std::memory_order_relaxed);

    if (bytes.size() != sizeof(SerializedTestState))
        return false;

    SerializedTestState state;
    std::memcpy(&state, bytes.data(), sizeof(SerializedTestState));

    if (state.magic != kStateMagic || state.version != kStateVersion)
        return false;
    if (state.mode != static_cast<uint32_t>(mode_))
        return false;

    param0_.store(clampNormalized(state.param0), std::memory_order_relaxed);
    param1_.store(clampNormalized(state.param1), std::memory_order_relaxed);
    bypassed_.store(state.bypassed != 0u, std::memory_order_relaxed);
    return true;
}

} // namespace leeos
