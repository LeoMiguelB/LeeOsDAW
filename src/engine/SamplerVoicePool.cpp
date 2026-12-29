#include "engine/SamplerVoicePool.h"

#include <algorithm>
#include <cmath>

namespace leeos
{
namespace
{
constexpr float kPi = 3.14159265358979323846f;
} // namespace

void SamplerVoicePool::prepare(double sampleRate) noexcept
{
    engineSampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
}

ChannelRtState& SamplerVoicePool::channelState(int channelIndex) noexcept
{
    const int idx = std::clamp(channelIndex, 0, kMaxChannels - 1);
    return channels_[static_cast<size_t>(idx)];
}

const ChannelRtState& SamplerVoicePool::channelState(int channelIndex) const noexcept
{
    const int idx = std::clamp(channelIndex, 0, kMaxChannels - 1);
    return channels_[static_cast<size_t>(idx)];
}

void SamplerVoicePool::setChannelSample(int channelIndex, const SampleData* sample) noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels)
        return;

    auto& ch = channels_[static_cast<size_t>(channelIndex)];
    const SampleData* oldSample = ch.sample;
    ch.sample = sample;

    if (oldSample != sample)
    {
        for (auto& voice : voices_[static_cast<size_t>(channelIndex)])
        {
            if (voice.sample == oldSample)
                voice = SamplerVoice{};
        }
    }
}

void SamplerVoicePool::triggerVoice(int channelIndex, int midiNote, float velocity, int sampleOffset) noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels)
        return;

    const auto& ch = channels_[static_cast<size_t>(channelIndex)];
    if (ch.sample == nullptr || ch.sample->numFrames <= 0)
        return;

    const int clampedOffset = std::max(0, sampleOffset);
    auto& channelVoices = voices_[static_cast<size_t>(channelIndex)];

    if (ch.cutSelf)
    {
        const int chokeSamples = std::max(1, static_cast<int>(std::round(0.003 * engineSampleRate_)));
        for (auto& voice : channelVoices)
        {
            if (voice.state == VoiceState::Playing)
            {
                voice.state = VoiceState::Choking;
                voice.chokeElapsed = 0;
                voice.chokeTotal = chokeSamples;
                voice.chokeDelaySamples = clampedOffset;
            }
        }
    }

    SamplerVoice* targetSlot = nullptr;
    for (auto& voice : channelVoices)
    {
        if (voice.state == VoiceState::Idle)
        {
            targetSlot = &voice;
            break;
        }
    }

    if (targetSlot == nullptr)
    {
        // Steal oldest choking voice first, otherwise oldest playing voice.
        for (auto& voice : channelVoices)
        {
            if (voice.state == VoiceState::Choking)
            {
                if (targetSlot == nullptr || voice.readPos > targetSlot->readPos)
                    targetSlot = &voice;
            }
        }
        if (targetSlot == nullptr)
        {
            targetSlot = &channelVoices[0];
            for (auto& voice : channelVoices)
            {
                if (voice.readPos > targetSlot->readPos)
                    targetSlot = &voice;
            }
        }
    }

    const double startSemitones = static_cast<double>(midiNote);
    const double pitchRatio = std::exp2((startSemitones + static_cast<double>(ch.pitchSemitones) - 60.0) / 12.0);
    const double phaseInc = (ch.sample->sampleRate / engineSampleRate_) * pitchRatio;

    *targetSlot = SamplerVoice{
        VoiceState::Playing,
        ch.sample,
        0.0,
        phaseInc,
        std::clamp(velocity, 0.0f, 1.0f),
        clampedOffset,
        0,
        0,
        1,
        midiNote,
        startSemitones,
        startSemitones,
        startSemitones,
        0,
        0,
        0
    };
}

void SamplerVoicePool::releaseVoice(int channelIndex, int midiNote, int sampleOffset) noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels)
        return;

    const int chokeSamples = std::max(1, static_cast<int>(std::round(0.003 * engineSampleRate_)));
    const int clampedOffset = std::max(0, sampleOffset);
    for (auto& voice : voices_[static_cast<size_t>(channelIndex)])
    {
        if (voice.state == VoiceState::Playing && voice.midiNote == midiNote)
        {
            voice.state = VoiceState::Choking;
            voice.chokeElapsed = 0;
            voice.chokeTotal = chokeSamples;
            voice.chokeDelaySamples = clampedOffset;
        }
    }
}

void SamplerVoicePool::triggerSlide(int channelIndex,
                                    int targetMidiNote,
                                    int slideDurationSamples,
                                    int sampleOffset) noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels)
        return;

    const int clampedOffset = std::max(0, sampleOffset);
    const int totalSamples = std::max(1, slideDurationSamples);
    const double targetSemi = static_cast<double>(std::clamp(targetMidiNote, 0, 127));

    for (auto& voice : voices_[static_cast<size_t>(channelIndex)])
    {
        if (voice.state == VoiceState::Playing)
        {
            voice.slideStartSemitones = voice.currentSemitones;
            voice.slideTargetSemitones = targetSemi;
            voice.slideDelaySamples = clampedOffset;
            voice.slideElapsed = 0;
            voice.slideTotalSamples = totalSamples;
        }
    }
}

void SamplerVoicePool::stopChannelVoices(int channelIndex) noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels)
        return;

    for (auto& voice : voices_[static_cast<size_t>(channelIndex)])
        voice = SamplerVoice{};
}

void SamplerVoicePool::allNotesOff() noexcept
{
    const int chokeSamples = std::max(1, static_cast<int>(std::round(0.003 * engineSampleRate_)));
    for (auto& channelVoices : voices_)
    {
        for (auto& voice : channelVoices)
        {
            if (voice.state == VoiceState::Playing)
            {
                voice.state = VoiceState::Choking;
                voice.chokeElapsed = 0;
                voice.chokeTotal = chokeSamples;
                voice.chokeDelaySamples = 0;
            }
        }
    }
}

void SamplerVoicePool::renderChannelBlock(
    int channelIndex,
    float* outL,
    float* outR,
    int numSamples,
    bool anyChannelSoloed) noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels || numSamples <= 0)
        return;

    const auto& ch = channels_[static_cast<size_t>(channelIndex)];
    const bool audible = ch.active && !ch.mute && (!anyChannelSoloed || ch.solo) && outL != nullptr && outR != nullptr;

    const float clampedPan = std::clamp(ch.pan, -1.0f, 1.0f);
    const float panAngle = (clampedPan + 1.0f) * (kPi * 0.25f);
    const float panL = std::cos(panAngle);
    const float panR = std::sin(panAngle);

    auto& channelVoices = voices_[static_cast<size_t>(channelIndex)];
    for (auto& voice : channelVoices)
    {
        if (voice.state == VoiceState::Idle || voice.sample == nullptr || voice.sample->numFrames <= 0)
            continue;

        const SampleData& sample = *voice.sample;
        const int numFrames = sample.numFrames;
        const float* srcL = sample.left.data();
        const float* srcR = sample.right.data();

        const int start = std::min(voice.startOffset, numSamples);
        for (int i = start; i < numSamples; ++i)
        {
            const int idx0 = static_cast<int>(voice.readPos);
            if (idx0 >= numFrames)
            {
                voice.state = VoiceState::Idle;
                break;
            }

            float chokeGain = 1.0f;
            if (voice.state == VoiceState::Choking)
            {
                if (voice.chokeDelaySamples > 0)
                {
                    --voice.chokeDelaySamples;
                }
                else
                {
                    if (voice.chokeElapsed >= voice.chokeTotal)
                    {
                        voice.state = VoiceState::Idle;
                        break;
                    }
                    const float progress = static_cast<float>(voice.chokeElapsed) / static_cast<float>(voice.chokeTotal);
                    chokeGain = 0.5f * (1.0f + std::cos(kPi * progress));
                    ++voice.chokeElapsed;
                }
            }

            if (audible)
            {
                const float frac = static_cast<float>(voice.readPos - static_cast<double>(idx0));
                const int idx1 = idx0 + 1;
                const float l0 = srcL[idx0];
                const float l1 = (idx1 < numFrames) ? srcL[idx1] : 0.0f;
                const float r0 = srcR[idx0];
                const float r1 = (idx1 < numFrames) ? srcR[idx1] : 0.0f;

                const float sampleL = l0 + frac * (l1 - l0);
                const float sampleR = r0 + frac * (r1 - r0);
                const float scale = voice.velocity * chokeGain * ch.gainLinear;

                outL[i] += sampleL * scale * panL;
                outR[i] += sampleR * scale * panR;
            }

            if (voice.slideTotalSamples > 0)
            {
                if (voice.slideDelaySamples > 0)
                {
                    --voice.slideDelaySamples;
                }
                else
                {
                    ++voice.slideElapsed;
                    const double t = std::min(1.0, static_cast<double>(voice.slideElapsed) /
                                                   static_cast<double>(voice.slideTotalSamples));
                    voice.currentSemitones =
                        voice.slideStartSemitones + t * (voice.slideTargetSemitones - voice.slideStartSemitones);
                    const double pitchRatio =
                        std::exp2((voice.currentSemitones + static_cast<double>(ch.pitchSemitones) - 60.0) / 12.0);
                    voice.phaseIncrement = (sample.sampleRate / engineSampleRate_) * pitchRatio;
                    if (voice.slideElapsed >= voice.slideTotalSamples)
                        voice.slideTotalSamples = 0;
                }
            }

            voice.readPos += voice.phaseIncrement;
            if (voice.readPos >= static_cast<double>(numFrames))
            {
                voice.state = VoiceState::Idle;
                break;
            }
        }

        voice.startOffset = 0;
        if (voice.chokeDelaySamples >= numSamples - start)
            voice.chokeDelaySamples -= (numSamples - start);
        else
            voice.chokeDelaySamples = 0;
        if (voice.slideDelaySamples >= numSamples - start)
            voice.slideDelaySamples -= (numSamples - start);
        else
            voice.slideDelaySamples = 0;
    }
}

bool SamplerVoicePool::anyChannelSoloed() const noexcept
{
    for (const auto& ch : channels_)
    {
        if (ch.active && ch.solo)
            return true;
    }
    return false;
}

int SamplerVoicePool::activeVoiceCount(int channelIndex) const noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels)
        return 0;

    int count = 0;
    for (const auto& voice : voices_[static_cast<size_t>(channelIndex)])
    {
        if (voice.state != VoiceState::Idle)
            ++count;
    }
    return count;
}

} // namespace leeos
