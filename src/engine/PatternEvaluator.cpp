#include "engine/PatternEvaluator.h"

#include "engine/EngineConstants.h"

#include <algorithm>

namespace leeos
{

void PatternEvaluator::evaluateStepCrossings(
    const StepCrossingEvent* crossings,
    int numCrossings,
    int numActiveChannels,
    SamplerVoicePool& voicePool) noexcept
{
    if (crossings == nullptr || numCrossings <= 0 || numActiveChannels <= 0)
        return;

    const int channelLimit = std::min(numActiveChannels, kMaxChannels);
    for (int i = 0; i < numCrossings; ++i)
    {
        const StepCrossingEvent& ev = crossings[i];
        if (ev.stepIndex < 0 || ev.stepIndex >= kMaxSteps)
            continue;

        const uint64_t bit = uint64_t{1} << ev.stepIndex;
        for (int c = 0; c < channelLimit; ++c)
        {
            const auto& ch = voicePool.channelState(c);
            if (ch.active && (ch.stepMask & bit) != 0)
                voicePool.triggerVoice(c, 60, 1.0f, ev.sampleOffset);
        }
    }
}

void PatternEvaluator::evaluateMidiEvents(
    const MidiNoteEvent* events,
    int numEvents,
    int armedChannel,
    int numActiveChannels,
    SamplerVoicePool& voicePool) noexcept
{
    if (events == nullptr || numEvents <= 0 || numActiveChannels <= 0)
        return;

    const int channelLimit = std::min(numActiveChannels, kMaxChannels);
    for (int i = 0; i < numEvents; ++i)
    {
        const MidiNoteEvent& ev = events[i];
        if (!ev.isNoteOn || ev.velocity <= 0.0f)
            continue;

        const int targetChannel = (ev.channelIndex >= 0) ? ev.channelIndex : armedChannel;
        if (targetChannel < 0 || targetChannel >= channelLimit)
            continue;

        voicePool.triggerVoice(targetChannel, ev.midiNote, ev.velocity, ev.sampleOffset);
    }
}

} // namespace leeos
