#pragma once

#include "aurora/dsp/BungeeVoice.h"
#include "aurora/dsp/KarmaEffects.h"

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace aurora
{
namespace dsp
{
class StereoLooper
{
  public:
    static constexpr float inputLoopOutputGain = 0.5f;

    enum class InitializationStage
    {
        LeftVoiceBegin,
        LeftVoiceReady,
        RightVoiceBegin,
        RightVoiceReady,
        BufferClearBegin,
        BufferClearComplete
    };

    using InitializationProgressCallback =
        void (*)(void*, InitializationStage);

    enum class WindowUpdateMode
    {
        Smooth,
        Jump
    };

    struct ChannelParameters
    {
        float start = 0.0f;
        float length = 1.0f;
        float regionLength = 1.0f;
        float speed = 1.0f;
        // Frequency ratio: 1.0 is the recorded pitch.
        float pitch = 1.0f;
        // Negative values preserve the legacy dry/wet mix for existing clients.
        float inputLevel = -1.0f;
        float loopLevel = -1.0f;
        float mix = 0.0f;
        float pan = 0.0f;
        bool record = false;
        bool recordFromStart = false;
        bool finishRecordAtFullWindow = false;
        bool erase = false;
        bool clearAll = false;
        float reflect = 0.0f;
        float reflectMix = 0.0f;
        // Read-head slip amount, normalized from 0 (off) to 1 (full).
        float slippage = 0.0f;
        float atmosphere = 0.0f;
        float dropoutProbabilities[KarmaEffects::DropoutProbabilityCount]{};
        float probabilityModulationDepth = 0.5f;
        WindowUpdateMode windowUpdateMode = WindowUpdateMode::Smooth;
        float glitchDuration = 0.5f;
    };

    struct DirtyRange
    {
        DirtyRange(bool dirtyValue = false,
                   std::size_t beginValue = 0,
                   std::size_t endValue = 0)
            : dirty(dirtyValue), begin(beginValue), end(endValue)
        {
        }

        bool dirty;
        std::size_t begin;
        std::size_t end;
    };

    bool Initialize(float* left,
                    float* right,
                    std::size_t capacity,
                    std::size_t initialLoopLength,
                    float* leftRepeatBuffer = nullptr,
                    float* rightRepeatBuffer = nullptr,
                    std::size_t repeatBufferCapacity = 0,
                    float* leftBungeeScratch = nullptr,
                    float* rightBungeeScratch = nullptr,
                    std::size_t bungeeScratchCapacity = 0,
                    InitializationProgressCallback progress = nullptr,
                    void* progressContext = nullptr)
    {
        if (left == nullptr || right == nullptr || capacity == 0
            || initialLoopLength > capacity)
            return false;

        leftBuffer_ = left;
        rightBuffer_ = right;
        capacity_ = capacity;
        legacyStart_ = 0;
        legacyLength_ = initialLoopLength;
        repeatBuffers_[0] = leftRepeatBuffer;
        repeatBuffers_[1] = rightRepeatBuffer;
        repeatBufferCapacity_ = repeatBufferCapacity;
        ReportInitializationProgress(progress,
                                     progressContext,
                                     InitializationStage::LeftVoiceBegin);
        if (!voices_[0].Initialize(48000,
                                   leftBungeeScratch,
                                   bungeeScratchCapacity))
            return false;
        ReportInitializationProgress(progress,
                                     progressContext,
                                     InitializationStage::LeftVoiceReady);
        ReportInitializationProgress(progress,
                                     progressContext,
                                     InitializationStage::RightVoiceBegin);
        if (!voices_[1].Initialize(48000,
                                   rightBungeeScratch,
                                   bungeeScratchCapacity))
            return false;
        ReportInitializationProgress(progress,
                                     progressContext,
                                     InitializationStage::RightVoiceReady);
        ReportInitializationProgress(progress,
                                     progressContext,
                                     InitializationStage::BufferClearBegin);
        Clear();
        ReportInitializationProgress(progress,
                                     progressContext,
                                     InitializationStage::BufferClearComplete);
        return true;
    }

    void Clear()
    {
        if (leftBuffer_ == nullptr || rightBuffer_ == nullptr)
            return;

        for (std::size_t index = 0; index < capacity_; ++index)
        {
            leftBuffer_[index] = 0.0f;
            rightBuffer_[index] = 0.0f;
        }
        channels_[0] = ChannelState{};
        channels_[1] = ChannelState{};
        channels_[0].effects.SetRepeatBuffer(repeatBuffers_[0],
                                             repeatBufferCapacity_);
        channels_[1].effects.SetRepeatBuffer(repeatBuffers_[1],
                                             repeatBufferCapacity_);
        channels_[0].effects.Reset(0x13579BDFU);
        channels_[1].effects.Reset(0x2468ACE1U);
        channels_[0].readJitterRandomState = 0xA341316CU;
        channels_[1].readJitterRandomState = 0xC8013EA4U;
        recording_ = false;
        erasing_ = false;
        clearing_ = false;
        clearCompleted_ = false;
    }

    bool SetLoopRegion(std::size_t start, std::size_t length)
    {
        if (start >= capacity_ || length > capacity_)
            return false;

        legacyStart_ = start;
        legacyLength_ = length;
        channels_[0] = ChannelState{};
        channels_[1] = ChannelState{};
        channels_[0].effects.Reset(0x13579BDFU);
        channels_[1].effects.Reset(0x2468ACE1U);
        channels_[0].readJitterRandomState = 0xA341316CU;
        channels_[1].readJitterRandomState = 0xC8013EA4U;
        clearCompleted_ = false;
        return true;
    }

    std::size_t LoopLength() const { return legacyLength_; }
    bool IsRecording() const { return recording_; }
    bool IsErasing() const { return erasing_; }
    bool IsClearing() const { return clearing_; }
    void ProcessBungeeBackground()
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        voices_[0].ProcessBackground();
#if !defined(KARMA_BUNGEE_LEFT_ONLY_DIAGNOSTIC)
        voices_[1].ProcessBackground();
#endif
#endif
    }
    uint32_t BungeeAsyncUnderruns() const
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        return voices_[0].AsyncUnderruns()
             + voices_[1].AsyncUnderruns();
#else
        return 0;
#endif
    }
    uint32_t MaxBungeeResetCycles() const
    {
        return voices_[0].MaxResetCycles() > voices_[1].MaxResetCycles()
             ? voices_[0].MaxResetCycles()
             : voices_[1].MaxResetCycles();
    }
    uint32_t MaxBungeeGrainCycles() const
    {
        return voices_[0].MaxGrainCycles() > voices_[1].MaxGrainCycles()
             ? voices_[0].MaxGrainCycles()
             : voices_[1].MaxGrainCycles();
    }
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
    && defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
    void ResetMeasuredStageCycles()
    {
        voices_[0].ResetMeasuredStageCycles();
        voices_[1].ResetMeasuredStageCycles();
    }
    void SetStageMeasurementEnabled(bool enabled)
    {
        voices_[0].SetStageMeasurementEnabled(enabled);
        voices_[1].SetStageMeasurementEnabled(enabled);
    }
    uint64_t MeasuredAnalysisCycles() const
    {
        return voices_[0].MeasuredAnalysisCycles() + voices_[1].MeasuredAnalysisCycles();
    }
    uint64_t MeasuredSynthesisCycles() const
    {
        return voices_[0].MeasuredSynthesisCycles()
             + voices_[1].MeasuredSynthesisCycles();
    }
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
    uint32_t MaxBungeeInputCycles() const
    {
        return voices_[0].MaxInputCycles() > voices_[1].MaxInputCycles()
             ? voices_[0].MaxInputCycles()
             : voices_[1].MaxInputCycles();
    }
    uint32_t MaxBungeeAnalysisSynthesisCycles() const
    {
        return voices_[0].MaxAnalysisSynthesisCycles()
                   > voices_[1].MaxAnalysisSynthesisCycles()
             ? voices_[0].MaxAnalysisSynthesisCycles()
             : voices_[1].MaxAnalysisSynthesisCycles();
    }
#endif

    bool TakeClearCompleted()
    {
        const bool completed = clearCompleted_;
        clearCompleted_ = false;
        return completed;
    }

    void StopPlayback()
    {
        legacyStart_ = 0;
        legacyLength_ = 0;
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            auto& state = channels_[channel];
            state.phase = 0.0f;
            state.recordStartPhase = 0.0f;
            state.writePosition = 0.0;
            state.currentStart = 0.0f;
            state.currentLength = 0.0f;
            state.currentRegionLength = 0.0f;
            state.initializedWindow = true;
            state.recording = false;
            state.recordingFromStart = false;
            state.erased = false;
            state.playbackWrapped = false;
            state.loopEnded = false;
            state.effects.Cancel();
        }
        recording_ = false;
        erasing_ = false;
    }

    uint8_t TakeLoopEndEvents()
    {
        uint8_t events = 0;
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            if (channels_[channel].loopEnded)
            {
                events |= static_cast<uint8_t>(1U << channel);
                channels_[channel].loopEnded = false;
            }
        }
        return events;
    }

    DirtyRange TakeDirtyRange(std::size_t channel)
    {
        if (channel >= 2)
            return {};
        auto& state = channels_[channel];
        const DirtyRange range{state.dirty, state.dirtyBegin, state.dirtyEnd};
        state.dirty = false;
        state.dirtyBegin = capacity_;
        state.dirtyEnd = 0;
        return range;
    }

    bool HasDirtyRange(std::size_t channel) const
    {
        return channel < 2 && channels_[channel].dirty;
    }

    void MarkDirtyRange(std::size_t channel,
                        std::size_t begin,
                        std::size_t end)
    {
        if (channel < 2 && begin < end && end <= capacity_)
            MarkDirty(channels_[channel], begin, end);
    }

    void ProcessBlock(const float* inputLeft,
                      const float* inputRight,
                      float* outputLeft,
                      float* outputRight,
                      std::size_t frameCount,
                      const ChannelParameters& leftParameters,
                      const ChannelParameters& rightParameters)
    {
        if (leftBuffer_ == nullptr || rightBuffer_ == nullptr)
            return;

        recording_ = false;
        erasing_ = false;
        clearing_ = false;
        AdvanceFullErase(channels_[0], leftBuffer_, leftParameters.clearAll);
        AdvanceFullErase(channels_[1], rightBuffer_, rightParameters.clearAll);
        const bool leftUsesLevels = leftParameters.inputLevel >= 0.0f
                                 && leftParameters.loopLevel >= 0.0f;
        const bool rightUsesLevels = rightParameters.inputLevel >= 0.0f
                                  && rightParameters.loopLevel >= 0.0f;
        const float leftInputGain = leftUsesLevels
                                  ? Clamp(leftParameters.inputLevel)
                                  : 1.0f - Clamp(leftParameters.mix);
        const float leftLoopGain = leftUsesLevels
                                 ? Clamp(leftParameters.loopLevel)
                                 : Clamp(leftParameters.mix);
        const float rightInputGain = rightUsesLevels
                                   ? Clamp(rightParameters.inputLevel)
                                   : 1.0f - Clamp(rightParameters.mix);
        const float rightLoopGain = rightUsesLevels
                                  ? Clamp(rightParameters.loopLevel)
                                  : Clamp(rightParameters.mix);
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        voices_[0].SetAsyncEnabled(!leftParameters.record
                                   && leftLoopGain > 0.0f);
#if defined(KARMA_BUNGEE_LEFT_ONLY_DIAGNOSTIC)
        voices_[1].SetAsyncEnabled(false);
#else
        voices_[1].SetAsyncEnabled(!rightParameters.record
                                   && rightLoopGain > 0.0f);
#endif
#endif
        for (std::size_t frame = 0; frame < frameCount; ++frame)
        {
            const float left = ProcessChannel(channels_[0],
                                              leftBuffer_,
                                              inputLeft[frame],
                                              leftParameters,
                                              leftInputGain,
                                              leftLoopGain,
                                              leftUsesLevels,
                                              voices_[0]);
#if defined(KARMA_BUNGEE_LEFT_ONLY_DIAGNOSTIC)
            const float right = 0.0f;
#else
            const float right = ProcessChannel(channels_[1],
                                               rightBuffer_,
                                               inputRight[frame],
                                               rightParameters,
                                               rightInputGain,
                                               rightLoopGain,
                                               rightUsesLevels,
                                               voices_[1]);
#endif
            outputLeft[frame] = left;
            outputRight[frame] = right;
        }
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        voices_[0].ConfigureAsync(
            leftBuffer_,
            RegionFrameCount(channels_[0].currentRegionLength),
            channels_[0].currentStart,
            channels_[0].currentLength,
            leftParameters.speed,
            leftParameters.pitch);
        voices_[1].ConfigureAsync(
            rightBuffer_,
            RegionFrameCount(channels_[1].currentRegionLength),
            channels_[1].currentStart,
            channels_[1].currentLength,
            rightParameters.speed,
            rightParameters.pitch);
#endif
    }

    void ProcessBlock(const float* inputLeft,
                      const float* inputRight,
                      float* outputLeft,
                      float* outputRight,
                      std::size_t frameCount,
                      float mix,
                      bool record,
                      bool erase)
    {
        const float start = capacity_ == 0
                          ? 0.0f
                          : static_cast<float>(legacyStart_) / capacity_;
        const float length = capacity_ == 0
                           ? 0.0f
                           : static_cast<float>(legacyLength_) / capacity_;
        ChannelParameters left;
        left.start = start;
        left.length = length;
        left.mix = mix;
        left.pan = 0.0f;
        left.record = record;
        left.erase = erase;
        auto right = left;
        right.pan = 1.0f;
        ProcessBlock(inputLeft,
                     inputRight,
                     outputLeft,
                     outputRight,
                     frameCount,
                     left,
                     right);
    }

  private:
    static void ReportInitializationProgress(
        InitializationProgressCallback progress,
        void* context,
        InitializationStage stage)
    {
        if (progress != nullptr)
            progress(context, stage);
    }

    struct ChannelState
    {
        enum class WindowFadePhase
        {
            Idle,
            Out,
            In
        };

        float phase = 0.0f;
        float slipPhase = 0.0f;
        float recordStartPhase = 0.0f;
        float eraseSpeed = 1.0f;
        double erasePosition = 0.0;
        uint32_t readJitterRandomState = 0xA341316CU;
        std::size_t readJitterSamplesRemaining = 0;
        float readJitterOffset = 0.0f;
        float readJitterTarget = 0.0f;
        float readJitterStep = 0.0f;
        double writePosition = 0.0;
        float currentStart = 0.0f;
        float currentLength = 0.0f;
        float currentRegionLength = 0.0f;
        bool initializedWindow = false;
        bool recording = false;
        bool recordingFromStart = false;
        bool erased = false;
        bool clearRequested = false;
        bool clearing = false;
        bool playbackWrapped = false;
        bool loopEnded = false;
        bool dirty = false;
        float eraseGain = 1.0f;
        float eraseHoldSample = 0.0f;
        std::size_t playbackFadeRemaining = 0;
        bool bungeeNeedsReset = true;
        WindowFadePhase windowFadePhase = WindowFadePhase::Idle;
        std::size_t windowFadeSamples = 0;
        std::size_t clearProgress = 0;
        std::size_t dirtyBegin = 0;
        std::size_t dirtyEnd = 0;
        KarmaEffects effects;
    };

    static constexpr float windowSlewSamples = 240.0f;
    static constexpr float eraseFadeOutSamples = 48.0f;
    static constexpr float eraseFadeInSamples = 144.0f;
    static constexpr std::size_t jumpFadeSamples = 240;
    static constexpr std::size_t loopPlaybackFadeSamples = 1200;
    static constexpr float jumpWindowChangeThreshold = 0.00125f;
    static constexpr float readSlipMaxSamples = 8.0f;
    static constexpr float readSlipPhaseStep = 0.0000654498469498f;

    static float Clamp(float value)
    {
        return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    }

    static void MarkDirty(ChannelState& state,
                          std::size_t begin,
                          std::size_t end)
    {
        if (begin >= end)
            return;
        if (!state.dirty)
        {
            state.dirty = true;
            state.dirtyBegin = begin;
            state.dirtyEnd = end;
        }
        else
        {
            if (begin < state.dirtyBegin)
                state.dirtyBegin = begin;
            if (end > state.dirtyEnd)
                state.dirtyEnd = end;
        }
    }

    static float WrapPhase(float phase)
    {
        phase -= std::floor(phase);
        return phase < 0.0f ? phase + 1.0f : phase;
    }

    static std::size_t RegionFrameCount(float regionLength)
    {
        const auto frames = static_cast<std::size_t>(std::floor(regionLength + 0.5f));
        return frames > 0 ? frames : 1;
    }

    static double WrapPosition(double position, double regionLength)
    {
        position -= std::floor(position / regionLength) * regionLength;
        return position < 0.0f ? position + regionLength : position;
    }

    float Read(const float* buffer,
               float position,
               float regionLength) const
    {
        const auto regionFrames = RegionFrameCount(regionLength);
        position = WrapPosition(position, static_cast<float>(regionFrames));
        const auto first = static_cast<std::size_t>(position);
        const auto second = (first + 1) % regionFrames;
        const float fraction = position - static_cast<float>(first);
        return buffer[first] + (buffer[second] - buffer[first]) * fraction;
    }

    float ReadWindow(const float* buffer,
                     float phase,
                     const ChannelState& state,
                     float speed) const
    {
        if (state.currentLength <= 0.0f)
            return 0.0f;

        const float fadeSamples = state.currentLength >= 2.0f
                                ? std::fmin(240.0f, state.currentLength * 0.125f)
                                : 0.0f;
        const float fadeFraction = fadeSamples / state.currentLength;
        const float start = state.currentStart;
        if (speed < 0.0f && state.playbackWrapped
            && fadeFraction > 0.0f && phase > 1.0f - fadeFraction)
        {
            const float progress = (1.0f - phase) / fadeFraction;
            const float head = Read(buffer,
                                    start + progress * fadeSamples,
                                    state.currentRegionLength);
            const float tail = Read(buffer,
                                    start + phase * state.currentLength,
                                    state.currentRegionLength);
            return head * (1.0f - progress) + tail * progress;
        }
        if (speed > 0.0f && fadeFraction > 0.0f
            && phase >= 1.0f - fadeFraction)
        {
            const float progress = (phase - (1.0f - fadeFraction)) / fadeFraction;
            const float tail = Read(buffer,
                                    start + phase * state.currentLength,
                                    state.currentRegionLength);
            const float head = Read(buffer,
                                    start + progress * fadeSamples,
                                    state.currentRegionLength);
            return tail * (1.0f - progress) + head * progress;
        }
        return Read(buffer,
                    start + phase * state.currentLength,
                    state.currentRegionLength);
    }

    float ProcessChannel(ChannelState& state,
                         float* buffer,
                         float input,
                         const ChannelParameters& parameters,
                         float inputGain,
                         float loopGain,
                         bool useInputLoopLevels,
                         BungeeVoice& voice)
    {
#if defined(KARMA_BUNGEE_BYPASS)
        (void)voice;
#endif
        const float targetStart = Clamp(parameters.start)
                                * static_cast<float>(capacity_);
        const float targetLength = Clamp(parameters.length)
                                 * static_cast<float>(capacity_);
        const float targetRegionLength = Clamp(parameters.regionLength)
                                       * static_cast<float>(capacity_);
        const bool startingRecording = parameters.record && !state.recording;
        const bool stoppingRecording = !parameters.record && state.recording;
        const bool eraseNow = parameters.erase && !parameters.record;
        if (startingRecording)
        {
            state.windowFadePhase = ChannelState::WindowFadePhase::Idle;
            state.windowFadeSamples = 0;
            state.bungeeNeedsReset = true;
        }
        if (!state.initializedWindow)
        {
            state.currentStart = targetStart;
            state.currentLength = targetLength;
            state.currentRegionLength = targetRegionLength;
            state.initializedWindow = true;
        }
        else if (stoppingRecording)
        {
            state.currentStart = targetStart;
            state.currentLength = targetLength;
            state.currentRegionLength = targetRegionLength;
            if (parameters.finishRecordAtFullWindow)
                state.phase = 0.0f;
            state.bungeeNeedsReset = true;
        }
        else if (!state.recording && !startingRecording && !eraseNow)
        {
            if (parameters.windowUpdateMode == WindowUpdateMode::Smooth)
            {
                state.windowFadePhase = ChannelState::WindowFadePhase::Idle;
                state.windowFadeSamples = 0;
                if (targetLength == 0.0f)
                    state.currentLength = 0.0f;
                else
                {
                    state.currentStart += (targetStart - state.currentStart)
                                        / windowSlewSamples;
                    state.currentLength += (targetLength - state.currentLength)
                                         / windowSlewSamples;
                    state.currentRegionLength = targetRegionLength;
                }
            }
            else
            {
                const float changeThreshold =
                    std::fmax(1.0f,
                             targetRegionLength * jumpWindowChangeThreshold);
                const bool targetChanged =
                    std::fabs(targetStart - state.currentStart) > changeThreshold
                    || std::fabs(targetLength - state.currentLength) > changeThreshold
                    || std::fabs(targetRegionLength - state.currentRegionLength)
                           > changeThreshold;
                if (targetChanged
                    && state.windowFadePhase != ChannelState::WindowFadePhase::Out)
                {
                    state.windowFadePhase = ChannelState::WindowFadePhase::Out;
                    state.windowFadeSamples = 0;
                }
            }
        }

        if (startingRecording && parameters.recordFromStart)
        {
            state.currentStart = targetStart;
            state.currentLength = targetLength;
            state.currentRegionLength = targetRegionLength;
            state.phase = 0.0f;
        }

        if (state.clearing)
        {
            state.effects.Cancel();
            state.recording = false;
            state.erased = false;
            clearing_ = true;
            return input * inputGain
                 * (useInputLoopLevels ? inputLoopOutputGain : 1.0f);
        }

        if (parameters.record != state.recording)
        {
            if (parameters.record)
            {
                state.recordStartPhase = parameters.recordFromStart ? 0.0f : state.phase;
                state.writePosition = static_cast<double>(state.recordStartPhase)
                                    * state.currentLength;
                state.phase = state.recordStartPhase;
                state.playbackWrapped = false;
                state.recordingFromStart = parameters.recordFromStart;
            }
            else if (state.recording)
            {
                state.phase = state.recordingFromStart
                            ? 0.0f
                            : static_cast<float>(state.writePosition
                                                 / state.currentLength);
                state.recordingFromStart = false;
                state.playbackFadeRemaining = loopPlaybackFadeSamples;
            }
            state.recording = parameters.record;
        }

        if (parameters.record && parameters.recordFromStart
            && !state.recordingFromStart)
        {
            state.currentStart = targetStart;
            state.currentLength = targetLength;
            state.currentRegionLength = targetRegionLength;
            state.recordStartPhase = 0.0f;
            state.writePosition = 0.0;
            state.phase = 0.0f;
            state.playbackWrapped = false;
            state.recordingFromStart = true;
        }

        const bool wasErasing = state.erased;
        if (eraseNow && !wasErasing)
        {
            // Freeze erases the playhead's window using the settings present
            // at button-down; later knob changes affect playback after release.
            state.eraseSpeed = parameters.speed;
            state.erasePosition = static_cast<double>(state.phase)
                                * state.currentLength;
        }
        recording_ = recording_ || state.recording;
        erasing_ = erasing_ || eraseNow;

        const bool loopMuted = loopGain <= 0.0f;
        float wet = 0.0f;
        bool bungeePlayback = false;
        if (state.currentLength > 0.0f && !eraseNow && !loopMuted)
        {
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
            if (!state.recording)
            {
#endif
#if defined(KARMA_BUNGEE_BYPASS)
            wet = ReadWindow(buffer, state.phase, state, parameters.speed);
#elif defined(KARMA_BUNGEE_DIRECT_MONITOR_DURING_RECORDING) \
    || defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
            if (state.recording)
                wet = ReadWindow(buffer, state.phase, state, parameters.speed);
            else
            {
                if (state.bungeeNeedsReset)
                {
                    voice.Reset(static_cast<double>(state.phase)
                                    * state.currentLength,
                                parameters.speed,
                                parameters.pitch);
                    state.bungeeNeedsReset = false;
                    state.playbackFadeRemaining = loopPlaybackFadeSamples;
                }
                BungeeVoice::OutputSample bungeeOutput;
                bungeePlayback = voice.Pop(
                    buffer,
                    RegionFrameCount(state.currentRegionLength),
                    state.currentStart,
                    state.currentLength,
                    parameters.speed,
                    parameters.pitch,
                    bungeeOutput);
                if (bungeePlayback)
                {
                    const double previousPosition =
                        static_cast<double>(state.phase) * state.currentLength;
                    if ((parameters.speed > 0.0f
                         && bungeeOutput.position < previousPosition)
                        || (parameters.speed < 0.0f
                            && bungeeOutput.position > previousPosition))
                    {
                        state.loopEnded = true;
                        state.playbackWrapped = true;
                    }
                    state.phase = static_cast<float>(
                        bungeeOutput.position / state.currentLength);
                    wet = bungeeOutput.sample;
                }
            }
#else
            if (state.bungeeNeedsReset)
            {
                voice.Reset(static_cast<double>(state.phase)
                                * state.currentLength,
                            parameters.speed,
                            parameters.pitch);
                state.bungeeNeedsReset = false;
                state.playbackFadeRemaining = loopPlaybackFadeSamples;
            }
            BungeeVoice::OutputSample bungeeOutput;
            bungeePlayback = voice.Pop(
                buffer,
                RegionFrameCount(state.currentRegionLength),
                state.currentStart,
                state.currentLength,
                parameters.speed,
                parameters.pitch,
                bungeeOutput);
            if (bungeePlayback)
            {
                const double previousPosition =
                    static_cast<double>(state.phase) * state.currentLength;
                if ((parameters.speed > 0.0f
                     && bungeeOutput.position < previousPosition)
                    || (parameters.speed < 0.0f
                        && bungeeOutput.position > previousPosition))
                {
                    state.loopEnded = true;
                    state.playbackWrapped = true;
                }
                state.phase = static_cast<float>(
                    bungeeOutput.position / state.currentLength);
                wet = bungeeOutput.sample;
            }
#endif
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
            }
#endif
        }
        if (state.recording || eraseNow || loopMuted)
            state.effects.Cancel();
        if (eraseNow || loopMuted)
            state.bungeeNeedsReset = true;
        if (eraseNow && !wasErasing)
            state.eraseHoldSample = wet;

        const float targetEraseGain = eraseNow ? 0.0f : 1.0f;
        const float eraseFadeSamples = eraseNow ? eraseFadeOutSamples
                                                : eraseFadeInSamples;
        const float eraseGainStep = 1.0f / eraseFadeSamples;
        if (state.eraseGain < targetEraseGain)
            state.eraseGain = std::fmin(targetEraseGain,
                                        state.eraseGain + eraseGainStep);
        else if (state.eraseGain > targetEraseGain)
            state.eraseGain = std::fmax(targetEraseGain,
                                        state.eraseGain - eraseGainStep);
        float windowTransitionGain = 1.0f;
        if (parameters.windowUpdateMode == WindowUpdateMode::Jump
            && !state.recording)
        {
            if (state.windowFadePhase == ChannelState::WindowFadePhase::Out)
                windowTransitionGain = 1.0f
                    - static_cast<float>(state.windowFadeSamples)
                        / static_cast<float>(jumpFadeSamples);
            else if (state.windowFadePhase == ChannelState::WindowFadePhase::In)
                windowTransitionGain = static_cast<float>(state.windowFadeSamples)
                                     / static_cast<float>(jumpFadeSamples);
        }
        float playbackSample = wet;
        if (bungeePlayback && state.playbackFadeRemaining > 0)
        {
            const float progress = 1.0f
                - static_cast<float>(state.playbackFadeRemaining)
                    / static_cast<float>(loopPlaybackFadeSamples);
            playbackSample = wet * progress;
            --state.playbackFadeRemaining;
        }
        const float wetOutput = eraseNow
                              ? state.eraseHoldSample * state.eraseGain
                              : playbackSample * state.eraseGain
                                    * windowTransitionGain;

        if (state.currentLength > 0.0f)
        {
            if (eraseNow)
            {
                const auto regionFrames = RegionFrameCount(
                    state.currentRegionLength);
                const double windowPosition = WrapPosition(
                    state.erasePosition,
                    static_cast<double>(state.currentLength));
                const auto index = static_cast<std::size_t>(WrapPosition(
                    static_cast<double>(state.currentStart) + windowPosition,
                    static_cast<double>(regionFrames)));
                buffer[index] = 0.0f;
                MarkDirty(state, index, index + 1);
                AdvanceErase(state, state.eraseSpeed);
            }
            else if (state.recording)
            {
                const auto regionFrames = RegionFrameCount(
                    state.currentRegionLength);
                const double position = WrapPosition(
                    static_cast<double>(state.currentStart) + state.writePosition,
                    static_cast<double>(regionFrames));
                const auto index = static_cast<std::size_t>(position);
                // Recording taps only the input bus. The old loop remains an
                // independent monitor return and never gets printed here.
                const float writeSample = useInputLoopLevels
                                        ? input * inputGain
                                        : input;
                buffer[index] = writeSample;
                MarkDirty(state, index, index + 1);
                const double next = state.writePosition + 1.0;
                const double loopLength =
                    static_cast<double>(state.currentLength);
                if (next >= loopLength)
                {
                    state.playbackWrapped = true;
                    state.loopEnded = true;
                }
                state.writePosition = WrapPosition(next, loopLength);
#if defined(KARMA_BUNGEE_BYPASS) \
    || defined(KARMA_BUNGEE_DIRECT_MONITOR_DURING_RECORDING) \
    || defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
                state.phase = static_cast<float>(state.writePosition
                                                 / loopLength);
#endif
            }
#if defined(KARMA_BUNGEE_BYPASS)
            else
                AdvancePlayback(state, parameters.speed);
#endif
        }

        if (state.recording)
        {
            state.erased = false;
            return useInputLoopLevels
                 ? (input * inputGain + wet * loopGain)
                       * inputLoopOutputGain
                 : input;
        }
        state.erased = eraseNow;

        if (parameters.windowUpdateMode == WindowUpdateMode::Jump
            && !state.recording
            && state.windowFadePhase != ChannelState::WindowFadePhase::Idle)
        {
            ++state.windowFadeSamples;
            if (state.windowFadeSamples >= jumpFadeSamples)
            {
                if (state.windowFadePhase == ChannelState::WindowFadePhase::Out)
                {
                    state.currentStart = targetStart;
                    state.currentLength = targetLength;
                    state.currentRegionLength = targetRegionLength;
                    state.bungeeNeedsReset = true;
                    state.windowFadePhase = ChannelState::WindowFadePhase::In;
                    state.windowFadeSamples = 0;
                }
                else
                {
                    state.windowFadePhase = ChannelState::WindowFadePhase::Idle;
                    state.windowFadeSamples = 0;
                }
            }
        }
        const float output = input * inputGain + wetOutput * loopGain;
        return useInputLoopLevels
             ? output * inputLoopOutputGain
             : output;
    }

    static void AdvancePlayback(ChannelState& state, float speed)
    {
        if (speed == 0.0f || state.currentLength <= 0.0f)
            return;

        const float next = state.phase + speed / state.currentLength;
        if (speed > 0.0f && next >= 1.0f)
        {
            state.loopEnded = true;
            state.playbackWrapped = true;
            const float overflow = next - std::floor(next);
            const float fade = std::fmin(240.0f, state.currentLength * 0.125f)
                             / state.currentLength;
            state.phase = WrapPhase(fade + overflow);
        }
        else
        {
            if (speed < 0.0f && next < 0.0f)
            {
                state.loopEnded = true;
                state.playbackWrapped = true;
            }
            state.phase = WrapPhase(next);
        }
    }

    static void AdvanceErase(ChannelState& state, float speed)
    {
        if (speed == 0.0f || state.currentLength <= 0.0f)
            return;

        const double loopLength = static_cast<double>(state.currentLength);
        const double next = state.erasePosition + static_cast<double>(speed);
        if ((speed > 0.0f && next >= loopLength)
            || (speed < 0.0f && next < 0.0))
        {
            state.loopEnded = true;
            state.playbackWrapped = true;
        }
        state.erasePosition = WrapPosition(next, loopLength);
        state.phase = static_cast<float>(state.erasePosition / loopLength);
    }

    static float AdvanceReadJitter(ChannelState& state, float amount)
    {
        if (amount <= 0.0f)
        {
            state.readJitterSamplesRemaining = 0;
            state.readJitterOffset = 0.0f;
            state.readJitterTarget = 0.0f;
            state.readJitterStep = 0.0f;
            return 0.0f;
        }

        if (state.readJitterSamplesRemaining == 0)
        {
            uint32_t value = state.readJitterRandomState;
            value ^= value << 13;
            value ^= value >> 17;
            value ^= value << 5;
            state.readJitterRandomState = value == 0 ? 0xA341316CU : value;
            const float unit = static_cast<float>(value >> 8)
                             * (1.0f / 16777215.0f);
            state.readJitterTarget = (unit * 2.0f - 1.0f)
                                   * 3.0f * amount;
            state.readJitterSamplesRemaining = 96;
            state.readJitterStep = (state.readJitterTarget
                                    - state.readJitterOffset)
                                 / 96.0f;
        }

        state.readJitterOffset += state.readJitterStep;
        --state.readJitterSamplesRemaining;
        return state.readJitterOffset;
    }

    void AdvanceFullErase(ChannelState& state, float* buffer, bool requested)
    {
        if (requested && !state.clearRequested)
        {
            state.clearRequested = true;
            state.clearProgress = 0;
            state.clearing = true;
            state.recording = false;
            state.erased = false;
            clearCompleted_ = false;
        }
        else if (!requested)
            state.clearRequested = false;

        if (!state.clearing)
            return;

        constexpr std::size_t samplesPerBlock = 8192;
        const std::size_t end = state.clearProgress + samplesPerBlock < capacity_
                              ? state.clearProgress + samplesPerBlock
                              : capacity_;
        for (std::size_t index = state.clearProgress; index < end; ++index)
            buffer[index] = 0.0f;
        MarkDirty(state, state.clearProgress, end);
        state.clearProgress = end;
        if (state.clearProgress == capacity_)
        {
            state.clearing = false;
            state.clearProgress = 0;
            state.phase = 0.0f;
            state.writePosition = 0.0;
            state.playbackWrapped = false;
            clearCompleted_ = true;
        }
    }

    float* leftBuffer_ = nullptr;
    float* rightBuffer_ = nullptr;
    float* repeatBuffers_[2]{};
    std::size_t repeatBufferCapacity_ = 0;
    std::size_t capacity_ = 0;
    std::size_t legacyStart_ = 0;
    std::size_t legacyLength_ = 0;
    ChannelState channels_[2]{};
    bool recording_ = false;
    bool erasing_ = false;
    bool clearing_ = false;
    bool clearCompleted_ = false;
    BungeeVoice voices_[2];
};
}
}
