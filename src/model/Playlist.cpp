#include "model/Playlist.h"

#include <algorithm>
#include <cmath>

namespace leeos
{

namespace
{

float clipDbToLinear(float db) noexcept
{
    return (db <= -60.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
}

int eventKindOrder(ScheduledEventKind k) noexcept
{
    switch (k)
    {
    case ScheduledEventKind::NoteOff:     return 0;
    case ScheduledEventKind::NoteOn:      return 1;
    case ScheduledEventKind::SlideTarget: return 2;
    }
    return 1;
}

} // namespace

uint32_t PlaylistModel::addClip(PlaylistClip clip)
{
    clip.id = nextId_++;
    clip.trackIndex = std::clamp(clip.trackIndex, 0, kMaxPlaylistTracks - 1);
    clip.startTick = std::max<int64_t>(0, clip.startTick);
    clip.durationTicks = std::max<int64_t>(kNoneSnapMicroStepTicks, clip.durationTicks);
    clip.stretchRatio = std::clamp(clip.stretchRatio, 0.25f, 4.0f);
    clip.pitchSemitones = std::clamp(clip.pitchSemitones, -24.0f, 24.0f);
    if (!clip.autoPoints.empty())
    {
        std::sort(clip.autoPoints.begin(), clip.autoPoints.end(),
                  [](const AutomationPoint& a, const AutomationPoint& b) { return a.tickOffset < b.tickOffset; });
    }
    clips_.push_back(std::move(clip));
    return clips_.back().id;
}

bool PlaylistModel::removeClipById(uint32_t id)
{
    const auto before = clips_.size();
    std::erase_if(clips_, [id](const PlaylistClip& c) { return c.id == id; });
    return clips_.size() != before;
}

PlaylistClip* PlaylistModel::findClipById(uint32_t id) noexcept
{
    for (auto& c : clips_)
    {
        if (c.id == id)
            return &c;
    }
    return nullptr;
}

const PlaylistClip* PlaylistModel::findClipById(uint32_t id) const noexcept
{
    for (const auto& c : clips_)
    {
        if (c.id == id)
            return &c;
    }
    return nullptr;
}

PlaylistClip* PlaylistModel::findClipAt(int trackIndex, int64_t tick) noexcept
{
    for (auto& c : clips_)
    {
        if (c.trackIndex == trackIndex && tick >= c.startTick && tick < c.startTick + c.durationTicks)
            return &c;
    }
    return nullptr;
}

const PlaylistClip* PlaylistModel::findClipAt(int trackIndex, int64_t tick) const noexcept
{
    for (const auto& c : clips_)
    {
        if (c.trackIndex == trackIndex && tick >= c.startTick && tick < c.startTick + c.durationTicks)
            return &c;
    }
    return nullptr;
}

bool PlaylistModel::toggleMuteAt(int trackIndex, int64_t tick)
{
    auto* c = findClipAt(trackIndex, tick);
    if (c == nullptr)
        return false;
    c->muted = !c->muted;
    return true;
}

void PlaylistViewport::clamp() noexcept
{
    visibleTracks = std::clamp(visibleTracks, 1, kMaxPlaylistTracks);
    int maxFirstTrack = std::max(0, kMaxPlaylistTracks - visibleTracks);
    firstVisibleTrack = std::clamp(firstVisibleTrack, 0, maxFirstTrack);

    // Ensure visibleBars is one of kZoomBarLevels (nearest if out of range)
    bool validZoom = false;
    for (int z : kZoomBarLevels)
        validZoom = validZoom || (visibleBars == z);
    if (!validZoom)
        visibleBars = 8;

    int maxFirstBar = std::max(0, kMaxBars - visibleBars);
    firstVisibleBar = std::clamp(firstVisibleBar, 0, maxFirstBar);
}

void PlaylistViewport::followCursor(int track, int64_t tick) noexcept
{
    clamp();
    const int clampedTrack = std::clamp(track, 0, kMaxPlaylistTracks - 1);
    if (clampedTrack < firstVisibleTrack)
        firstVisibleTrack = clampedTrack;
    else if (clampedTrack >= firstVisibleTrack + visibleTracks)
        firstVisibleTrack = clampedTrack - visibleTracks + 1;

    const int cursorBar = std::clamp(
        static_cast<int>(std::max<int64_t>(0, tick) / kTicksPerBar),
        0,
        kMaxBars - 1);
    if (cursorBar < firstVisibleBar)
        firstVisibleBar = cursorBar;
    else if (cursorBar >= firstVisibleBar + visibleBars)
        firstVisibleBar = cursorBar - visibleBars + 1;
    clamp();
}

void PlaylistViewport::scrollTracks(int delta) noexcept
{
    firstVisibleTrack += delta;
    clamp();
}

void PlaylistViewport::scrollBars(int delta) noexcept
{
    firstVisibleBar += delta;
    clamp();
}

void PlaylistViewport::zoomBars(int dir) noexcept
{
    if (dir == 0)
        return;
    int idx = 1; // default 8 bars
    for (int i = 0; i < static_cast<int>(kZoomBarLevels.size()); ++i)
    {
        if (kZoomBarLevels[static_cast<std::size_t>(i)] == visibleBars)
        {
            idx = i;
            break;
        }
    }
    const int nextIdx = std::clamp(idx + (dir > 0 ? 1 : -1), 0, static_cast<int>(kZoomBarLevels.size()) - 1);
    visibleBars = kZoomBarLevels[static_cast<std::size_t>(nextIdx)];
    clamp();
}

void PlaylistViewport::resetZoom() noexcept
{
    visibleBars = 8;
    clamp();
}

void PlaylistViewport::fitRange(int64_t songEndTick) noexcept
{
    const int64_t clampedEnd = std::max<int64_t>(kTicksPerBar, songEndTick);
    const int neededBars = static_cast<int>((clampedEnd + kTicksPerBar - 1) / kTicksPerBar);
    int chosen = kZoomBarLevels.back();
    for (int z : kZoomBarLevels)
    {
        if (z >= neededBars)
        {
            chosen = z;
            break;
        }
    }
    firstVisibleBar = 0;
    visibleBars = chosen;
    clamp();
}

void PlaylistViewport::centerOnCursor(int track, int64_t tick) noexcept
{
    clamp();
    const int clampedTrack = std::clamp(track, 0, kMaxPlaylistTracks - 1);
    firstVisibleTrack = clampedTrack - visibleTracks / 2;
    const int cursorBar = std::clamp(
        static_cast<int>(std::max<int64_t>(0, tick) / kTicksPerBar),
        0,
        kMaxBars - 1);
    firstVisibleBar = cursorBar - visibleBars / 2;
    clamp();
}

std::optional<PlaylistSlot> PlaylistGridGeometry::pointToSlot(int px, int py, int64_t snapTicks) const noexcept
{
    if (width <= 0 || height <= 0 || visibleTracks <= 0 || visibleBars <= 0)
        return std::nullopt;
    if (px < x || px >= x + width || py < y || py >= y + height)
        return std::nullopt;

    const float rowH = static_cast<float>(height) / static_cast<float>(visibleTracks);
    const int localTrack = std::clamp(
        static_cast<int>(static_cast<float>(py - y) / std::max(1.0f, rowH)),
        0,
        visibleTracks - 1);
    const int track = std::clamp(firstVisibleTrack + localTrack, 0, kMaxPlaylistTracks - 1);

    const int64_t baseTick = static_cast<int64_t>(std::max(0, firstVisibleBar)) * kTicksPerBar;
    const int64_t visibleTicks = static_cast<int64_t>(visibleBars) * kTicksPerBar;
    const float relX = static_cast<float>(px - x) / static_cast<float>(width);
    const int64_t relRawTick = std::clamp(
        static_cast<int64_t>(std::floor(relX * static_cast<float>(visibleTicks))),
        int64_t{0},
        std::max<int64_t>(0, visibleTicks - 1));
    const int64_t rawTick = baseTick + relRawTick;
    const int64_t snap = std::max<int64_t>(1, snapTicks);
    const int64_t maxBarEnd = static_cast<int64_t>(PlaylistViewport::kMaxBars) * kTicksPerBar;
    const int64_t startTick = std::clamp((rawTick / snap) * snap, int64_t{0}, std::max<int64_t>(0, maxBarEnd - snap));
    return PlaylistSlot{track, startTick, rawTick};
}

std::optional<int64_t> PlaylistGridGeometry::pointToRulerTick(int px, int64_t snapTicks) const noexcept
{
    if (width <= 0 || visibleBars <= 0)
        return std::nullopt;
    if (px < x || px >= x + width)
        return std::nullopt;

    const int64_t baseTick = static_cast<int64_t>(std::max(0, firstVisibleBar)) * kTicksPerBar;
    const int64_t visibleTicks = static_cast<int64_t>(visibleBars) * kTicksPerBar;
    const float relX = static_cast<float>(px - x) / static_cast<float>(width);
    const int64_t relRawTick = std::clamp(
        static_cast<int64_t>(std::floor(relX * static_cast<float>(visibleTicks))),
        int64_t{0},
        std::max<int64_t>(0, visibleTicks - 1));
    const int64_t rawTick = baseTick + relRawTick;
    const int64_t snap = std::max<int64_t>(1, snapTicks);
    return std::max<int64_t>(0, (rawTick / snap) * snap);
}

int64_t PlaylistGridGeometry::snapDraggedClipTick(int64_t rawTick, int64_t grabOffsetTicks, int64_t snapTicks) noexcept
{
    const int64_t snap = std::max<int64_t>(1, snapTicks);
    const int64_t proposed = std::max<int64_t>(0, rawTick - grabOffsetTicks);
    return std::max<int64_t>(0, ((proposed + snap / 2) / snap) * snap);
}

bool PlaylistGridGeometry::hitTestClipRightEdge(int px, int clipRightX, int rightEdgePx) noexcept
{
    const int tol = std::max(1, rightEdgePx);
    return px >= clipRightX - tol && px <= clipRightX + tol;
}

std::array<float, 64> computeWindowedWaveformPeaks(const SampleData& sample, int64_t offsetSamples, int64_t spanSamples) noexcept
{
    std::array<float, 64> peaks{};
    const int64_t totalFrames = static_cast<int64_t>(sample.numFrames);
    if (totalFrames <= 0 || spanSamples <= 0 || static_cast<int64_t>(sample.left.size()) < totalFrames)
        return peaks;
    if (offsetSamples >= totalFrames)
        return peaks;

    const int64_t startSample = std::max<int64_t>(0, offsetSamples);
    const int64_t endSample = std::clamp<int64_t>(offsetSamples + spanSamples, startSample + 1, totalFrames);
    const int64_t windowFrames = endSample - startSample;
    const bool hasRight = !sample.right.empty() && static_cast<int64_t>(sample.right.size()) >= totalFrames;

    float maxAbs = 0.0f;
    for (int b = 0; b < 64; ++b)
    {
        const int64_t bStart = startSample + (static_cast<int64_t>(b) * windowFrames) / 64;
        const int64_t bEnd = std::min(
            endSample,
            std::max(bStart + 1, startSample + (static_cast<int64_t>(b + 1) * windowFrames) / 64));
        float binPeak = 0.0f;
        for (int64_t f = bStart; f < bEnd; ++f)
        {
            const float l = std::fabs(sample.left[static_cast<std::size_t>(f)]);
            const float r = hasRight ? std::fabs(sample.right[static_cast<std::size_t>(f)]) : l;
            binPeak = std::max(binPeak, std::max(l, r));
        }
        peaks[static_cast<std::size_t>(b)] = binPeak;
        maxAbs = std::max(maxAbs, binPeak);
    }

    if (maxAbs > 1e-6f)
    {
        const float inv = 1.0f / maxAbs;
        for (float& bin : peaks)
            bin = std::clamp(bin * inv, 0.0f, 1.0f);
    }
    return peaks;
}

bool PlaylistModel::moveClip(uint32_t id, int newTrackIndex, int64_t newStartTick)
{
    auto* c = findClipById(id);
    if (c == nullptr)
        return false;
    c->trackIndex = std::clamp(newTrackIndex, 0, kMaxPlaylistTracks - 1);
    c->startTick = std::max<int64_t>(0, newStartTick);
    return true;
}

bool PlaylistModel::resizeClipAt(int trackIndex, int64_t tick, int64_t deltaTicks)
{
    auto* c = findClipAt(trackIndex, tick);
    if (c == nullptr)
        return false;
    c->durationTicks = std::max<int64_t>(kNoneSnapMicroStepTicks, c->durationTicks + deltaTicks);
    c->durationManuallyEdited = true;
    return true;
}

bool PlaylistModel::sliceClipAt(int trackIndex, int64_t sliceTick, double bpm, double engineSampleRate)
{
    auto* c = findClipAt(trackIndex, sliceTick);
    if (c == nullptr)
        return false;
    if (sliceTick <= c->startTick || sliceTick >= c->startTick + c->durationTicks)
        return false;

    const int64_t leftDur = sliceTick - c->startTick;
    const int64_t rightDur = (c->startTick + c->durationTicks) - sliceTick;
    if (leftDur < 1 || rightDur < 1)
        return false;

    PlaylistClip rightClip = *c;
    c->durationTicks = leftDur;

    rightClip.startTick = sliceTick;
    rightClip.durationTicks = rightDur;
    if (rightClip.kind == PlaylistClipKind::Pattern)
    {
        rightClip.patternOffsetTicks += leftDur;
    }
    else if (rightClip.kind == PlaylistClipKind::Audio && c->sample != nullptr && c->sample->numFrames > 0)
    {
        const double safeBpm = (bpm > 0.0) ? bpm : 120.0;
        const double sampleRate = (c->sample->sampleRate > 0.0) ? c->sample->sampleRate : engineSampleRate;
        double effStretch = 1.0;
        if (c->stretchEnabled)
        {
            effStretch = (c->originalBpm > 0.0 && safeBpm > 0.0)
                ? std::clamp((c->originalBpm / safeBpm) * static_cast<double>(c->stretchRatio), 0.25, 4.0)
                : std::clamp(static_cast<double>(c->stretchRatio), 0.25, 4.0);
        }

        const double leftSeconds = (static_cast<double>(leftDur) / static_cast<double>(kPpqn)) * (60.0 / safeBpm);
        const double rightSeconds = (static_cast<double>(rightDur) / static_cast<double>(kPpqn)) * (60.0 / safeBpm);
        const int64_t deltaSamples = static_cast<int64_t>(std::llround(leftSeconds * sampleRate / effStretch));
        const int64_t leftSpanSamples = std::max<int64_t>(1, static_cast<int64_t>(std::llround(leftSeconds * sampleRate / effStretch)));
        const int64_t rightSpanSamples = std::max<int64_t>(1, static_cast<int64_t>(std::llround(rightSeconds * sampleRate / effStretch)));

        const int64_t maxFrames = static_cast<int64_t>(c->sample->numFrames);
        rightClip.sourceOffsetSamples = std::clamp<int64_t>(c->sourceOffsetSamples + deltaSamples, 0, maxFrames);

        c->waveformPeaks = computeWindowedWaveformPeaks(*c->sample, c->sourceOffsetSamples, leftSpanSamples);
        c->hasWaveformPeaks = true;
        rightClip.waveformPeaks = computeWindowedWaveformPeaks(*rightClip.sample, rightClip.sourceOffsetSamples, rightSpanSamples);
        rightClip.hasWaveformPeaks = true;
    }

    addClip(std::move(rightClip));
    return true;
}

bool PlaylistModel::stretchAudioClipToDuration(PlaylistClip& clip, int64_t targetDurationTicks, double currentBpm) noexcept
{
    if (clip.kind != PlaylistClipKind::Audio)
        return false;

    const int64_t clampedTarget = std::max<int64_t>(kNoneSnapMicroStepTicks, targetDurationTicks);

    // When sample metadata is available, compute stretchRatio directly against the sample's
    // true unstretched duration at currentBpm so stale durationTicks after BPM changes never skews fit/stretch.
    if (clip.sample != nullptr && clip.sample->sampleRate > 0.0 && clip.sample->numFrames > 0 && currentBpm > 0.0)
    {
        const int64_t remainingFrames = std::max<int64_t>(
            1,
            static_cast<int64_t>(clip.sample->numFrames) - clip.sourceOffsetSamples);
        const double naturalSeconds = static_cast<double>(remainingFrames) / clip.sample->sampleRate;
        const double naturalTicksAtCurrentBpm = std::max(
            1.0,
            naturalSeconds * (currentBpm / 60.0) * kPpqn);
        const int64_t naturalDurationTicks = static_cast<int64_t>(std::llround(naturalTicksAtCurrentBpm));

        if (clampedTarget == naturalDurationTicks)
        {
            clip.stretchEnabled = true;
            clip.stretchRatio = 1.0f;
            clip.originalBpm = currentBpm;
            clip.durationTicks = naturalDurationTicks;
            clip.durationManuallyEdited = true;
            return true;
        }

        const double rawNewRatio = static_cast<double>(clampedTarget) / naturalTicksAtCurrentBpm;
        const double clampedRatio = std::clamp(rawNewRatio, 0.25, 4.0);
        const int64_t achievableDur = std::max<int64_t>(
            kNoneSnapMicroStepTicks,
            static_cast<int64_t>(std::llround(naturalTicksAtCurrentBpm * clampedRatio)));

        clip.stretchEnabled = true;
        clip.stretchRatio = static_cast<float>(clampedRatio);
        clip.originalBpm = currentBpm;
        clip.durationTicks = achievableDur;
        clip.durationManuallyEdited = true;
        return true;
    }

    const int64_t oldDur = std::max<int64_t>(kNoneSnapMicroStepTicks, clip.durationTicks);
    const double currentRatio = clip.stretchEnabled
        ? std::clamp(static_cast<double>(clip.stretchRatio), 0.25, 4.0)
        : 1.0;

    const double rawNewRatio = currentRatio * (static_cast<double>(clampedTarget) / static_cast<double>(oldDur));
    const double clampedRatio = std::clamp(rawNewRatio, 0.25, 4.0);
    const int64_t achievableDur = std::max<int64_t>(
        kNoneSnapMicroStepTicks,
        static_cast<int64_t>(std::llround(static_cast<double>(oldDur) * (clampedRatio / currentRatio))));

    clip.stretchEnabled = true;
    clip.stretchRatio = static_cast<float>(clampedRatio);
    clip.durationTicks = achievableDur;
    clip.durationManuallyEdited = true;
    if (clip.originalBpm <= 0.0 && currentBpm > 0.0)
        clip.originalBpm = currentBpm;
    return true;
}

PlaylistYankBuffer PlaylistModel::yankRange(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick) const
{
    const int loT = std::min(minTrack, maxTrack);
    const int hiT = std::max(minTrack, maxTrack);
    const int64_t loTick = std::min(minTick, maxTick);
    const int64_t hiTick = std::max(minTick, maxTick);

    PlaylistYankBuffer buf;
    buf.baseTrack = loT;
    buf.baseTick = loTick;
    for (const auto& c : clips_)
    {
        if (c.trackIndex >= loT && c.trackIndex <= hiT && c.startTick >= loTick && c.startTick <= hiTick)
            buf.clips.push_back(c);
    }
    return buf;
}

int PlaylistModel::deleteRange(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick)
{
    const int loT = std::min(minTrack, maxTrack);
    const int hiT = std::max(minTrack, maxTrack);
    const int64_t loTick = std::min(minTick, maxTick);
    const int64_t hiTick = std::max(minTick, maxTick);

    const auto before = clips_.size();
    std::erase_if(clips_, [=](const PlaylistClip& c) {
        return c.trackIndex >= loT && c.trackIndex <= hiT && c.startTick >= loTick && c.startTick <= hiTick;
    });
    return static_cast<int>(before - clips_.size());
}

int PlaylistModel::resizeRange(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick, int64_t deltaTicks, int64_t minDuration)
{
    const int loT = std::min(minTrack, maxTrack);
    const int hiT = std::max(minTrack, maxTrack);
    const int64_t loTick = std::min(minTick, maxTick);
    const int64_t hiTick = std::max(minTick, maxTick);
    const int64_t clampedMin = std::max<int64_t>(kNoneSnapMicroStepTicks, minDuration);

    int affected = 0;
    for (auto& c : clips_)
    {
        if (c.trackIndex >= loT && c.trackIndex <= hiT && c.startTick >= loTick && c.startTick <= hiTick)
        {
            c.durationTicks = std::max<int64_t>(clampedMin, c.durationTicks + deltaTicks);
            c.durationManuallyEdited = true;
            ++affected;
        }
    }
    return affected;
}

int PlaylistModel::paste(const PlaylistYankBuffer& buf, int targetTrack, int64_t targetTick, int repeatCount, int64_t repeatStrideTicks)
{
    if (buf.clips.empty())
        return 0;

    int64_t stride = repeatStrideTicks;
    if (stride <= 0)
    {
        int64_t maxEnd = 0;
        for (const auto& c : buf.clips)
            maxEnd = std::max(maxEnd, (c.startTick - buf.baseTick) + c.durationTicks);
        stride = std::max<int64_t>(kTicksPerBar, maxEnd);
    }

    const int reps = std::max(1, repeatCount);
    int inserted = 0;
    for (int r = 0; r < reps; ++r)
    {
        for (const auto& src : buf.clips)
        {
            PlaylistClip copy = src;
            copy.trackIndex = std::clamp(targetTrack + (src.trackIndex - buf.baseTrack), 0, kMaxPlaylistTracks - 1);
            copy.startTick = std::max<int64_t>(0, targetTick + (src.startTick - buf.baseTick) + static_cast<int64_t>(r) * stride);
            addClip(std::move(copy));
            ++inserted;
        }
    }
    return inserted;
}

int64_t PlaylistModel::songEndTick() const noexcept
{
    int64_t endTick = 0;
    for (const auto& c : clips_)
    {
        if (!c.muted)
            endTick = std::max(endTick, c.startTick + c.durationTicks);
    }
    return std::max<int64_t>(kTicksPerBar, endTick);
}

void PlaylistModel::setClips(std::vector<PlaylistClip> clips)
{
    clips_ = std::move(clips);
    uint32_t maxId = 0;
    for (auto& c : clips_)
    {
        if (c.id == 0)
            c.id = ++maxId;
        else
            maxId = std::max(maxId, c.id);
    }
    nextId_ = maxId + 1;
}

AutomationPixelPoint AutomationClipGeometry::pointToPixel(const AutomationPoint& pt) const noexcept
{
    const float usableW = std::max(1.0f, width);
    const float usableH = std::max(1.0f, height - 2.0f * padY);
    const int64_t dur = std::max<int64_t>(1, clipDurationTicks);
    const float tNorm = std::clamp(static_cast<float>(pt.tickOffset) / static_cast<float>(dur), 0.0f, 1.0f);
    const float vNorm = std::clamp(pt.value, 0.0f, 1.0f);
    return AutomationPixelPoint{
        x + tNorm * usableW,
        y + padY + (1.0f - vNorm) * usableH
    };
}

AutomationPoint AutomationClipGeometry::pixelToPoint(float px, float py) const noexcept
{
    const float usableW = std::max(1.0f, width);
    const float usableH = std::max(1.0f, height - 2.0f * padY);
    const int64_t dur = std::max<int64_t>(1, clipDurationTicks);
    const float tNorm = std::clamp((px - x) / usableW, 0.0f, 1.0f);
    const float vNorm = std::clamp(1.0f - ((py - (y + padY)) / usableH), 0.0f, 1.0f);
    return AutomationPoint{
        std::clamp(static_cast<int64_t>(std::llround(tNorm * static_cast<float>(dur))), int64_t{0}, dur),
        vNorm
    };
}

int AutomationClipGeometry::hitTestPoint(const std::vector<AutomationPoint>& points, float px, float py, float radiusPx) const noexcept
{
    const float r = std::max(1.0f, radiusPx);
    const float rSq = r * r;
    int bestIdx = -1;
    float bestDistSq = rSq;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto pt = pointToPixel(points[i]);
        const float dx = px - pt.x;
        const float dy = py - pt.y;
        const float dSq = dx * dx + dy * dy;
        if (dSq <= bestDistSq)
        {
            bestDistSq = dSq;
            bestIdx = static_cast<int>(i);
        }
    }
    return bestIdx;
}

std::vector<AutomationPoint> AutomationClipGeometry::normalizePoints(std::vector<AutomationPoint> points, int64_t clipDurationTicks)
{
    const int64_t dur = std::max<int64_t>(1, clipDurationTicks);
    for (auto& pt : points)
    {
        pt.tickOffset = std::clamp(pt.tickOffset, int64_t{0}, dur);
        pt.value = std::clamp(pt.value, 0.0f, 1.0f);
    }
    std::stable_sort(points.begin(), points.end(),
                     [](const AutomationPoint& a, const AutomationPoint& b) {
                         return a.tickOffset < b.tickOffset;
                     });
    return points;
}

std::vector<AutomationPoint> AutomationClipGeometry::insertAutomationPoint(const std::vector<AutomationPoint>& points, AutomationPoint newPt, int64_t clipDurationTicks)
{
    auto out = points;
    const int64_t dur = std::max<int64_t>(1, clipDurationTicks);
    newPt.tickOffset = std::clamp(newPt.tickOffset, int64_t{0}, dur);
    newPt.value = std::clamp(newPt.value, 0.0f, 1.0f);
    out.push_back(newPt);
    return normalizePoints(std::move(out), dur);
}

std::vector<AutomationPoint> AutomationClipGeometry::moveAutomationPoint(const std::vector<AutomationPoint>& points, int index, int64_t newTickOffset, float newValue, int64_t clipDurationTicks)
{
    auto out = points;
    if (index < 0 || index >= static_cast<int>(out.size()))
        return normalizePoints(std::move(out), clipDurationTicks);

    const int64_t dur = std::max<int64_t>(1, clipDurationTicks);
    auto& pt = out[static_cast<size_t>(index)];
    pt.tickOffset = std::clamp(newTickOffset, int64_t{0}, dur);
    pt.value = std::clamp(newValue, 0.0f, 1.0f);
    return normalizePoints(std::move(out), dur);
}

std::vector<AutomationPoint> AutomationClipGeometry::deleteAutomationPoint(const std::vector<AutomationPoint>& points, int index, int64_t clipDurationTicks)
{
    auto out = normalizePoints(points, clipDurationTicks);
    // Preserve at least 2 points and protect first/last endpoints from deletion.
    if (out.size() <= 2 || index <= 0 || index >= static_cast<int>(out.size()) - 1)
        return out;
    out.erase(out.begin() + index);
    return out;
}

float CompiledAutomationLane::evaluateAt(int64_t songTick) const noexcept
{
    if (points.empty())
        return 0.0f;
    const int64_t localTick = std::clamp(songTick - startTick, int64_t{0}, std::max<int64_t>(0, endTick - startTick));
    if (localTick <= points.front().tickOffset)
        return std::clamp(points.front().value, 0.0f, 1.0f);
    if (localTick >= points.back().tickOffset)
        return std::clamp(points.back().value, 0.0f, 1.0f);

    for (std::size_t i = 1; i < points.size(); ++i)
    {
        if (localTick <= points[i].tickOffset)
        {
            const auto& p0 = points[i - 1];
            const auto& p1 = points[i];
            const int64_t span = p1.tickOffset - p0.tickOffset;
            if (span <= 0)
                return std::clamp(p1.value, 0.0f, 1.0f);
            const float t = static_cast<float>(localTick - p0.tickOffset) / static_cast<float>(span);
            return std::clamp(p0.value + t * (p1.value - p0.value), 0.0f, 1.0f);
        }
    }
    return std::clamp(points.back().value, 0.0f, 1.0f);
}

std::unique_ptr<CompiledPlaylistPlan> compilePlaylistPlan(
    const PlaylistModel& playlist,
    const std::vector<PatternData>& patterns,
    int numActiveChannels,
    double sampleRate)
{
    auto plan = std::make_unique<CompiledPlaylistPlan>();
    plan->songLengthTicks = playlist.songEndTick();

    const int chCount = std::clamp(numActiveChannels, 0, kMaxChannels);

    for (const auto& clip : playlist.clips())
    {
        if (clip.muted)
            continue;

        if (clip.kind == PlaylistClipKind::Pattern)
        {
            if (clip.patternIndex < 0 || clip.patternIndex >= static_cast<int>(patterns.size()))
                continue;

            const auto& pat = patterns[static_cast<std::size_t>(clip.patternIndex)];
            if (pat.tombstone)
                continue;
            const int patSteps = std::clamp(pat.lengthSteps, 1, kMaxSteps);
            const int64_t patLenTicks = static_cast<int64_t>(patSteps) * static_cast<int64_t>(kTicksPerSixteenth);
            const int64_t clipEnd = clip.startTick + clip.durationTicks;

            for (int ch = 0; ch < chCount; ++ch)
            {
                const auto chIdx = static_cast<std::size_t>(ch);
                const auto& pr = pat.channelPianoRolls[chIdx];

                if (!pr.empty())
                {
                    for (int64_t loopOrigin = 0; loopOrigin < clip.durationTicks + clip.patternOffsetTicks; loopOrigin += patLenTicks)
                    {
                        for (const auto& n : pr.notes())
                        {
                            const int64_t localStart = loopOrigin + n.startTick - clip.patternOffsetTicks;
                            if (localStart < 0 || localStart >= clip.durationTicks)
                                continue;
                            const int64_t songOn = clip.startTick + localStart;
                            const int64_t songOff = std::min(clipEnd, songOn + std::max<int64_t>(1, n.durationTicks));

                            if (n.isSlide)
                            {
                                plan->songNoteEvents.push_back(ScheduledNoteEvent{
                                    songOn, ch, n.midiNote, n.velocity,
                                    ScheduledEventKind::SlideTarget,
                                    std::max<int64_t>(1, songOff - songOn)});
                            }
                            else
                            {
                                plan->songNoteEvents.push_back(ScheduledNoteEvent{
                                    songOn, ch, n.midiNote, n.velocity, ScheduledEventKind::NoteOn, 0});
                                if (!n.isStepOneShot)
                                {
                                    plan->songNoteEvents.push_back(ScheduledNoteEvent{
                                        songOff, ch, n.midiNote, 0.0f, ScheduledEventKind::NoteOff, 0});
                                }
                            }
                        }
                    }
                }
                else if (pat.channelSteps[chIdx] != 0ULL)
                {
                    const uint64_t mask = pat.channelSteps[chIdx];
                    for (int64_t loopOrigin = 0; loopOrigin < clip.durationTicks + clip.patternOffsetTicks; loopOrigin += patLenTicks)
                    {
                        for (int s = 0; s < patSteps; ++s)
                        {
                            if ((mask & (uint64_t{1} << s)) == 0ULL)
                                continue;
                            const int64_t localStart = loopOrigin + static_cast<int64_t>(s) * static_cast<int64_t>(kTicksPerSixteenth) - clip.patternOffsetTicks;
                            if (localStart < 0 || localStart >= clip.durationTicks)
                                continue;
                            plan->songNoteEvents.push_back(ScheduledNoteEvent{
                                clip.startTick + localStart, ch, 60, 1.0f, ScheduledEventKind::NoteOn, 0});
                        }
                    }
                }
            }
        }
        else if (clip.kind == PlaylistClipKind::Audio && clip.sample != nullptr && clip.sample->numFrames > 0)
        {
            CompiledAudioClipRuntime rt;
            rt.clipId = clip.id;
            rt.startTick = clip.startTick;
            rt.endTick = clip.startTick + clip.durationTicks;
            rt.sample = clip.sample;
            rt.sourceOffsetSamples = std::max<int64_t>(0, clip.sourceOffsetSamples);
            rt.gainLinear = clipDbToLinear(clip.gainDb);
            rt.pan = std::clamp(clip.pan, -1.0f, 1.0f);
            rt.targetInsert = std::clamp(clip.targetInsert, 0, kNumMixerInserts);
            rt.stretchEnabled = clip.stretchEnabled;
            rt.stretchRatio = std::clamp(clip.stretchRatio, 0.25f, 4.0f);
            rt.pitchSemitones = std::clamp(clip.pitchSemitones, -24.0f, 24.0f);
            rt.originalBpm = std::max(0.0, clip.originalBpm);
            if (rt.stretchEnabled)
                rt.stretcher = std::make_unique<StftStretcher>(sampleRate);
            plan->audioClips.push_back(std::move(rt));
        }
        else if (clip.kind == PlaylistClipKind::Automation && !clip.autoPoints.empty())
        {
            CompiledAutomationLane lane;
            lane.targetKind = clip.autoTargetKind;
            lane.targetNodeId = clip.autoTargetNodeId;
            lane.targetPlugin = clip.autoTargetPlugin;
            lane.paramId = clip.autoParamId;
            lane.startTick = clip.startTick;
            lane.endTick = clip.startTick + clip.durationTicks;
            lane.points = clip.autoPoints;
            std::sort(lane.points.begin(), lane.points.end(),
                      [](const AutomationPoint& a, const AutomationPoint& b) { return a.tickOffset < b.tickOffset; });
            plan->automationLanes.push_back(std::move(lane));
        }
    }

    std::sort(plan->songNoteEvents.begin(), plan->songNoteEvents.end(),
              [](const ScheduledNoteEvent& a, const ScheduledNoteEvent& b) {
                  if (a.tick != b.tick)
                      return a.tick < b.tick;
                  if (eventKindOrder(a.kind) != eventKindOrder(b.kind))
                      return eventKindOrder(a.kind) < eventKindOrder(b.kind);
                  if (a.channelIndex != b.channelIndex)
                      return a.channelIndex < b.channelIndex;
                  return a.midiNote < b.midiNote;
              });

    return plan;
}

} // namespace leeos
