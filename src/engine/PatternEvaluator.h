#pragma once

#include "engine/AudioTypes.h"
#include "engine/SamplerVoicePool.h"
#include "engine/TransportClock.h"

namespace leeos
{

class PatternEvaluator
{
public:
    void evaluateStepCrossings(
        const StepCrossingEvent* crossings,
        int numCrossings,
        int numActiveChannels,
        SamplerVoicePool& voicePool) noexcept;

    void evaluateMidiEvents(
        const MidiNoteEvent* events,
        int numEvents,
        int armedChannel,
        int numActiveChannels,
        SamplerVoicePool& voicePool) noexcept;
};

} // namespace leeos
