#pragma once

#include <bungee/Bungee.h>
#if defined(KARMA_BUNGEE_ALIGNED_GRAIN_COPY)
#include "AlignedGrainCopy.h"
#endif
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
#include <bungee/Stream.h>
#endif
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC) \
    || defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
#include "stm32h7xx.h"
#endif

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
#include <atomic>
#endif

#ifndef KARMA_BUNGEE_SYNTHESIS_HOP_ADJUST
#define KARMA_BUNGEE_SYNTHESIS_HOP_ADJUST -1
#endif
#ifndef KARMA_BUNGEE_LOW_RATE_HZ
#define KARMA_BUNGEE_LOW_RATE_HZ 24000
#endif

namespace aurora
{
namespace dsp
{
class BungeeVoice
{
  public:
    static constexpr std::size_t MaxInputFramesAt48k = 16385;

    struct OutputSample
    {
        float sample = 0.0f;
        double position = 0.0;
    };

    BungeeVoice() = default;
    BungeeVoice(const BungeeVoice&) = delete;
    BungeeVoice& operator=(const BungeeVoice&) = delete;

    ~BungeeVoice()
    {
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
        delete stream_;
#else
        if (ownsInput_)
            delete[] input_;
#endif
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        delete[] asyncQueue_;
#endif
        delete stretcher_;
    }

    bool Initialize(int sampleRate,
                    float* inputScratch = nullptr,
                    std::size_t inputScratchCapacity = 0)
    {
#if defined(KARMA_BUNGEE_BYPASS)
        (void)sampleRate;
        (void)inputScratch;
        (void)inputScratchCapacity;
        return true;
#else
#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
        const int bungeeSampleRate = KARMA_BUNGEE_LOW_RATE_HZ;
        if (sampleRate <= bungeeSampleRate || bungeeSampleRate <= 0)
            return false;
        sourceSamplesPerBungeeSample_ =
            static_cast<double>(sampleRate) / bungeeSampleRate;
#else
        const int bungeeSampleRate = sampleRate;
#endif
        stretcher_ = new (std::nothrow) Bungee::Stretcher<Bungee::Basic>(
            {bungeeSampleRate, bungeeSampleRate},
            1,
            KARMA_BUNGEE_SYNTHESIS_HOP_ADJUST);
        if (stretcher_ == nullptr)
            return false;
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
        (void)inputScratch;
        (void)inputScratchCapacity;
        stream_ = new (std::nothrow) Bungee::Stream<Bungee::Basic>(
            *stretcher_, streamingBlockFrames_, 1);
        return stream_ != nullptr;
#else
        inputCapacity_ = static_cast<std::size_t>(stretcher_->maxInputFrameCount());
        if (inputScratch != nullptr
            && inputScratchCapacity >= inputCapacity_)
            input_ = inputScratch;
        else
        {
            input_ = new (std::nothrow) float[inputCapacity_];
            ownsInput_ = true;
        }
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        if (input_ == nullptr)
            return false;
        asyncQueue_ = new (std::nothrow) AsyncEntry[asyncQueueCapacity_];
        return asyncQueue_ != nullptr;
#else
        return input_ != nullptr;
#endif
#endif
#endif
    }

    void Reset(double position, float speed, float pitch)
    {
        if (stretcher_ == nullptr)
            return;
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        asyncResetPosition_.store(static_cast<float>(position),
                                  std::memory_order_relaxed);
        asyncResetSpeed_.store(speed, std::memory_order_relaxed);
        asyncResetPitch_.store(pitch, std::memory_order_relaxed);
        asyncHasProduced_.store(false, std::memory_order_release);
        asyncResetGeneration_.fetch_add(1, std::memory_order_release);
        asyncReadIndex_.store(
            asyncWriteIndex_.load(std::memory_order_acquire),
            std::memory_order_release);
#else
        ResetImmediate(position, speed, pitch);
#endif
    }

    void ConfigureAsync(const float* buffer,
                        std::size_t regionFrames,
                        double windowStart,
                        double windowFrames,
                        float speed,
                        float pitch)
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        asyncParameterSequence_.fetch_add(1, std::memory_order_acq_rel);
        asyncBuffer_.store(buffer, std::memory_order_relaxed);
        asyncRegionFrames_.store(static_cast<uint32_t>(regionFrames),
                                 std::memory_order_relaxed);
        asyncWindowStart_.store(static_cast<float>(windowStart),
                                std::memory_order_relaxed);
        asyncWindowFrames_.store(static_cast<float>(windowFrames),
                                 std::memory_order_relaxed);
        asyncSpeed_.store(speed, std::memory_order_relaxed);
        asyncPitch_.store(pitch, std::memory_order_relaxed);
        asyncParameterSequence_.fetch_add(1, std::memory_order_release);
#else
        (void)buffer;
        (void)regionFrames;
        (void)windowStart;
        (void)windowFrames;
        (void)speed;
        (void)pitch;
#endif
    }

    void SetAsyncEnabled(bool enabled)
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        const bool previous = asyncEnabled_.exchange(
            enabled, std::memory_order_acq_rel);
        if (previous && !enabled)
        {
            asyncResetGeneration_.fetch_add(1, std::memory_order_release);
            asyncReadIndex_.store(
                asyncWriteIndex_.load(std::memory_order_acquire),
                std::memory_order_release);
            asyncHasProduced_.store(false, std::memory_order_release);
        }
#else
        (void)enabled;
#endif
    }

    void ProcessBackground()
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        if (!asyncEnabled_.load(std::memory_order_acquire)
            || asyncBuffer_.load(std::memory_order_acquire) == nullptr)
            return;

        const uint32_t generation =
            asyncResetGeneration_.load(std::memory_order_acquire);
        if (generation != asyncWorkerGeneration_)
        {
            ResetImmediate(asyncResetPosition_.load(std::memory_order_relaxed),
                           asyncResetSpeed_.load(std::memory_order_relaxed),
                           asyncResetPitch_.load(std::memory_order_relaxed));
            asyncWorkerGeneration_ = generation;
        }
        if (AsyncQueuedSamples() >= asyncQueueTarget_)
            return;

        for (std::size_t produced = 0;
             produced < asyncWorkLimit_;
             ++produced)
        {
            if (!asyncEnabled_.load(std::memory_order_acquire)
                || asyncResetGeneration_.load(std::memory_order_acquire)
                       != generation)
                return;

            const uint32_t write =
                asyncWriteIndex_.load(std::memory_order_relaxed);
            const uint32_t read =
                asyncReadIndex_.load(std::memory_order_acquire);
            if (write - read >= asyncQueueCapacity_)
                return;

            AsyncParameters parameters;
            if (!ReadAsyncParameters(parameters)
                || parameters.windowFrames < 2.0f
                || parameters.regionFrames < 2
                || parameters.buffer == nullptr)
                return;

            OutputSample output;
            if (!PopImmediate(parameters.buffer,
                              parameters.regionFrames,
                              parameters.windowStart,
                              parameters.windowFrames,
                              parameters.speed,
                              parameters.pitch,
                              output))
                return;
            if (!asyncEnabled_.load(std::memory_order_acquire)
                || asyncResetGeneration_.load(std::memory_order_acquire)
                       != generation)
                return;

            asyncQueue_[write % asyncQueueCapacity_] = {output, generation};
            asyncWriteIndex_.store(write + 1, std::memory_order_release);
            asyncHasProduced_.store(true, std::memory_order_release);
            if (AsyncQueuedSamples() >= asyncQueueTarget_)
                return;
        }
#else
        return;
#endif
    }

    uint32_t MaxResetCycles() const { return maxResetCycles_; }
    uint32_t MaxGrainCycles() const { return maxGrainCycles_; }
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
    && defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
    void ResetMeasuredStageCycles()
    {
        measuredAnalysisCycles_ = 0;
        measuredSynthesisCycles_ = 0;
    }
    void SetStageMeasurementEnabled(bool enabled) { measureStages_ = enabled; }
    uint64_t MeasuredAnalysisCycles() const { return measuredAnalysisCycles_; }
    uint64_t MeasuredSynthesisCycles() const { return measuredSynthesisCycles_; }
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
    uint32_t MaxInputCycles() const { return maxInputCycles_; }
    uint32_t MaxAnalysisSynthesisCycles() const { return maxAnalysisSynthesisCycles_; }
#endif
    uint32_t AsyncUnderruns() const
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        return asyncUnderruns_.load(std::memory_order_relaxed);
#else
        return 0;
#endif
    }
    uint32_t AsyncQueuedSamples() const
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        return asyncWriteIndex_.load(std::memory_order_acquire)
             - asyncReadIndex_.load(std::memory_order_acquire);
#else
        return 0;
#endif
    }

    bool Pop(const float* buffer,
             std::size_t regionFrames,
             double windowStart,
             double windowFrames,
             float speed,
             float pitch,
             OutputSample& output)
    {
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        (void)buffer;
        (void)regionFrames;
        (void)windowStart;
        (void)windowFrames;
        (void)speed;
        (void)pitch;
        while (true)
        {
            const uint32_t read =
                asyncReadIndex_.load(std::memory_order_relaxed);
            const uint32_t write =
                asyncWriteIndex_.load(std::memory_order_acquire);
            if (read == write)
            {
                if (asyncHasProduced_.load(std::memory_order_acquire))
                    asyncUnderruns_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            const AsyncEntry entry = asyncQueue_[read % asyncQueueCapacity_];
            asyncReadIndex_.store(read + 1, std::memory_order_release);
            if (entry.generation
                    == asyncResetGeneration_.load(std::memory_order_acquire)
                && asyncEnabled_.load(std::memory_order_acquire))
            {
                output = entry.output;
                return true;
            }
        }
#else
        return PopImmediate(buffer, regionFrames, windowStart, windowFrames,
                            speed, pitch, output);
#endif
    }

  private:
    void ResetImmediate(double position, float speed, float pitch)
    {
        targetPosition_ = position;
#if !defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
        targetPosition_ = position / sourceSamplesPerBungeeSample_;
#endif
        request_.position = position;
#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
        request_.position /= sourceSamplesPerBungeeSample_;
#endif
        request_.speed = speed;
        request_.pitch = pitch;
        request_.reset = true;
        request_.resampleMode = resampleMode_autoInOut;
#endif
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
        (void)speed;
        (void)pitch;
        streamingInputFramesFed_ = 0;
        streamingOutputFramesProduced_ = 0;
        fifoRead_ = fifoWrite_ = fifoCount_ = 0;
#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
        upsamplePhase_ = 0;
        upsampleInitialized_ = false;
#endif
#else
        const uint32_t resetStartCycles = ReadCycleCounter();
        stretcher_->preroll(request_);
        RecordMaxCycles(maxResetCycles_, resetStartCycles);
        fifoRead_ = fifoWrite_ = fifoCount_ = 0;
        prerollComplete_ = false;
#endif
    }

    bool PopImmediate(const float* buffer,
                      std::size_t regionFrames,
                      double windowStart,
                      double windowFrames,
                      float speed,
                      float pitch,
                      OutputSample& output)
    {
        output = OutputSample{};
#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
        if (regionFrames < 2 || windowFrames < 2.0)
            return false;
        if (stretcher_ == nullptr || input_ == nullptr)
            return false;
        if (!upsampleInitialized_)
        {
            if (!PopLowRateSample(buffer, regionFrames, windowStart,
                                  windowFrames, speed, pitch,
                                  upsampleCurrent_)
                || !PopLowRateSample(buffer, regionFrames, windowStart,
                                     windowFrames, speed, pitch,
                                     upsampleNext_))
                return false;
            upsampleInitialized_ = true;
        }
        double positionDelta = upsampleNext_.position
                             - upsampleCurrent_.position;
        if (positionDelta < -windowFrames * 0.5)
            positionDelta += windowFrames;
        else if (positionDelta > windowFrames * 0.5)
            positionDelta -= windowFrames;
        output.sample = static_cast<float>(
            upsampleCurrent_.sample
            + (upsampleNext_.sample - upsampleCurrent_.sample)
                * upsamplePhase_);
        output.position = Wrap(upsampleCurrent_.position
                                   + positionDelta * upsamplePhase_,
                               windowFrames);
        const double bungeeSamplesPerOutput =
            1.0 / sourceSamplesPerBungeeSample_;
        upsamplePhase_ += bungeeSamplesPerOutput;
        while (upsamplePhase_ >= 1.0)
        {
            upsamplePhase_ -= 1.0;
            upsampleCurrent_ = upsampleNext_;
            if (!PopLowRateSample(buffer, regionFrames, windowStart,
                                  windowFrames, speed, pitch,
                                  upsampleNext_))
                return false;
        }
        output.position *= sourceSamplesPerBungeeSample_;
        return true;
#else
        if (stretcher_ == nullptr || regionFrames == 0 || windowFrames < 1.0)
            return false;
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
        if (stream_ == nullptr)
            return false;
#else
        if (input_ == nullptr)
            return false;
#endif
        if (fifoCount_ == 0)
        {
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
            if (!MakeStreamingChunk(buffer, regionFrames, windowStart,
                                    windowFrames, speed, pitch))
                return false;
#else
            if (!MakeChunk(buffer, regionFrames, windowStart, windowFrames,
                           speed, pitch))
                return false;
#endif
        }
        if (fifoCount_ == 0)
            return false;

        output.sample = outputFifo_[fifoRead_];
        output.position = positionFifo_[fifoRead_];
        fifoRead_ = (fifoRead_ + 1) % fifoCapacity_;
        --fifoCount_;
        return true;
#endif
    }

    static constexpr std::size_t fifoCapacity_ = 4096;
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
    static constexpr uint32_t asyncQueueCapacity_ = 2048;
    static constexpr uint32_t asyncQueueTarget_ = 512;
    static constexpr std::size_t asyncWorkLimit_ = asyncQueueTarget_;

    struct AsyncEntry
    {
        OutputSample output;
        uint32_t generation;
    };

    struct AsyncParameters
    {
        uint32_t regionFrames = 0;
        const float* buffer = nullptr;
        float windowStart = 0.0f;
        float windowFrames = 0.0f;
        float speed = 1.0f;
        float pitch = 1.0f;
    };

    bool ReadAsyncParameters(AsyncParameters& parameters) const
    {
        const uint32_t before =
            asyncParameterSequence_.load(std::memory_order_acquire);
        if ((before & 1U) != 0)
            return false;
        parameters.regionFrames =
            asyncRegionFrames_.load(std::memory_order_relaxed);
        parameters.buffer = asyncBuffer_.load(std::memory_order_relaxed);
        parameters.windowStart =
            asyncWindowStart_.load(std::memory_order_relaxed);
        parameters.windowFrames =
            asyncWindowFrames_.load(std::memory_order_relaxed);
        parameters.speed = asyncSpeed_.load(std::memory_order_relaxed);
        parameters.pitch = asyncPitch_.load(std::memory_order_relaxed);
        return before
            == asyncParameterSequence_.load(std::memory_order_acquire);
    }
#endif
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
    static constexpr int streamingBlockFrames_ = 48;
#endif

    static double Wrap(double position, double length)
    {
        position -= std::floor(position / length) * length;
        return position < 0.0 ? position + length : position;
    }

#if defined(KARMA_BUNGEE_ALIGNED_GRAIN_COPY) \
    && !defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
    static double WrapGrainPosition(double position, double length)
    {
        return position >= 0.0 && position < length
             ? position
             : Wrap(position, length);
    }
#endif

#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC) \
    || defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
    static uint32_t ReadCycleCounter()
    {
        return DWT->CYCCNT;
    }

    static void RecordMaxCycles(volatile uint32_t& maximum, uint32_t start)
    {
        const uint32_t elapsed = ReadCycleCounter() - start;
        if (elapsed > maximum)
            maximum = elapsed;
    }
#else
    static uint32_t ReadCycleCounter() { return 0; }
    static void RecordMaxCycles(volatile uint32_t&, uint32_t) {}
#endif

#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
    float ReadDecimated(const float* buffer,
                        std::size_t regionFrames,
                        double position) const
    {
#if KARMA_BUNGEE_LOW_RATE_HZ == 32000
        static constexpr float coefficients[] = {
            0.0021363083f, -0.0063290720f, 0.0f,
            0.0330915423f, -0.0400247812f, -0.0772761085f,
            0.2886761064f, 0.5994520094f, 0.2886761064f,
            -0.0772761085f, -0.0400247812f, 0.0330915423f,
            0.0f, -0.0063290720f, 0.0021363083f
        };
#else
        static constexpr float coefficients[] = {
            -0.0016526317f, 0.0053923171f, 0.0114053065f,
            -0.0204839373f, -0.0607680410f, 0.0406904968f,
            0.3002676264f, 0.4502977263f, 0.3002676264f,
            0.0406904968f, -0.0607680410f, -0.0204839373f,
            0.0114053065f, 0.0053923171f, -0.0016526317f
        };
#endif
        const double center = position * sourceSamplesPerBungeeSample_;
        const auto centerFrame = static_cast<std::int64_t>(std::floor(center));
        const double fraction = center - static_cast<double>(centerFrame);
        float filtered[2]{};
        for (int phase = 0; phase < 2; ++phase)
        {
            const double phaseCenter = static_cast<double>(centerFrame + phase)
                                     + fraction;
            const auto base = static_cast<std::int64_t>(
                std::floor(phaseCenter)) - 7;
            const float phaseFraction = static_cast<float>(
                phaseCenter - std::floor(phaseCenter));
            for (std::size_t tap = 0;
                 tap < sizeof(coefficients) / sizeof(coefficients[0]);
                 ++tap)
            {
                const auto source = static_cast<std::size_t>(Wrap(
                    static_cast<double>(base + static_cast<std::int64_t>(tap)),
                    static_cast<double>(regionFrames)));
                const auto next = (source + 1) % regionFrames;
                const float sample = buffer[source]
                    + (buffer[next] - buffer[source]) * phaseFraction;
                filtered[phase] += sample * coefficients[tap];
            }
        }
        return filtered[0] + static_cast<float>(fraction)
                            * (filtered[1] - filtered[0]);
    }

    bool PopLowRateSample(const float* buffer,
                         std::size_t regionFrames,
                         double windowStart,
                         double windowFrames,
                         float speed,
                         float pitch,
                         OutputSample& output)
    {
        if (fifoCount_ == 0)
        {
            const auto lowRegionFrames = static_cast<std::size_t>(
                std::llround(regionFrames / sourceSamplesPerBungeeSample_));
            if (lowRegionFrames == 0
                || !MakeChunk(buffer,
                              lowRegionFrames,
                              windowStart / sourceSamplesPerBungeeSample_,
                              windowFrames / sourceSamplesPerBungeeSample_,
                              speed,
                              pitch))
                return false;
        }
        if (fifoCount_ == 0)
            return false;
        output.sample = outputFifo_[fifoRead_];
        output.position = positionFifo_[fifoRead_];
        fifoRead_ = (fifoRead_ + 1) % fifoCapacity_;
        --fifoCount_;
        return true;
    }
#endif

#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
    bool MakeStreamingChunk(const float* buffer,
                            std::size_t regionFrames,
                            double windowStart,
                            double windowFrames,
                            float speed,
                            float pitch)
    {
        if (stream_ == nullptr || speed != 1.0f
            || windowFrames < 1.0 || fifoCapacity_ < streamingBlockFrames_)
            return false;

        for (int i = 0; i < streamingBlockFrames_; ++i)
        {
            const double loopPosition = Wrap(
                targetPosition_ + streamingInputFramesFed_ + i,
                windowFrames);
            const double sourcePosition = Wrap(
                windowStart + loopPosition, static_cast<double>(regionFrames));
            const auto first = static_cast<std::size_t>(sourcePosition);
            const auto second = (first + 1) % regionFrames;
            const float fraction = static_cast<float>(sourcePosition - first);
            streamingInput_[i] = buffer[first]
                + (buffer[second] - buffer[first]) * fraction;
        }

        const float* inputPointers[] = {streamingInput_};
        float* outputPointers[] = {streamingOutput_};
        const int outputFrames = stream_->process(
            inputPointers, outputPointers, streamingBlockFrames_,
            static_cast<double>(streamingBlockFrames_), pitch);
        if (outputFrames <= 0 || outputFrames > streamingBlockFrames_)
            return false;

        streamingInputFramesFed_ += streamingBlockFrames_;
        for (int i = 0; i < outputFrames; ++i)
        {
            if (fifoCount_ == fifoCapacity_)
                break;
            const double position = Wrap(
                targetPosition_ + streamingOutputFramesProduced_,
                windowFrames);
            outputFifo_[fifoWrite_] = streamingOutput_[i];
            positionFifo_[fifoWrite_] = position;
            fifoWrite_ = (fifoWrite_ + 1) % fifoCapacity_;
            ++fifoCount_;
            ++streamingOutputFramesProduced_;
        }
        return fifoCount_ != 0;
    }
#else
    bool MakeChunk(const float* buffer,
                   std::size_t regionFrames,
                   double windowStart,
                   double windowFrames,
                   float speed,
                   float pitch)
    {
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
        const uint32_t chunkStartCycles = ReadCycleCounter();
#endif
        request_.speed = speed;
        request_.pitch = pitch;
        const Bungee::InputChunk chunk = stretcher_->specifyGrain(request_);
        const int count = chunk.end - chunk.begin;
        if (count <= 0 || static_cast<std::size_t>(count) > inputCapacity_)
        {
            stretcher_->next(request_);
            request_.reset = false;
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
            RecordMaxCycles(maxGrainCycles_, chunkStartCycles);
#endif
            return false;
        }

#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
        const uint32_t inputStartCycles = ReadCycleCounter();
#endif
#if defined(KARMA_BUNGEE_ALIGNED_GRAIN_COPY) \
    && !defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
        if (!CopyAlignedGrain(buffer, regionFrames, windowStart, windowFrames,
                              chunk.begin, count, input_))
#endif
        for (int i = 0; i < count; ++i)
        {
#if defined(KARMA_BUNGEE_ALIGNED_GRAIN_COPY) \
    && !defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
            const double loopPosition = WrapGrainPosition(
                static_cast<double>(chunk.begin + i), windowFrames);
            const double sourcePosition = WrapGrainPosition(
                windowStart + loopPosition, static_cast<double>(regionFrames));
#else
            const double loopPosition = Wrap(
                static_cast<double>(chunk.begin + i), windowFrames);
            const double sourcePosition = Wrap(windowStart + loopPosition,
                                               static_cast<double>(regionFrames));
#endif
#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
            const auto sourceRegionFrames = static_cast<std::size_t>(
                std::llround(regionFrames * sourceSamplesPerBungeeSample_));
            input_[i] = ReadDecimated(buffer, sourceRegionFrames,
                                      sourcePosition);
#else
            const std::size_t first = static_cast<std::size_t>(sourcePosition);
            const std::size_t second = (first + 1) % regionFrames;
            const float fraction = static_cast<float>(sourcePosition - first);
            input_[i] = buffer[first] + (buffer[second] - buffer[first]) * fraction;
#endif
        }

#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
        RecordMaxCycles(maxInputCycles_, inputStartCycles);
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC) \
    || (defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
        && defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC))
        const uint32_t analysisStartCycles = ReadCycleCounter();
#endif
        stretcher_->analyseGrain(input_, 1);
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
    && defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
        const uint32_t synthesisStartCycles = ReadCycleCounter();
        if (measureStages_)
            measuredAnalysisCycles_ += synthesisStartCycles - analysisStartCycles;
#endif
        Bungee::OutputChunk output{};
        stretcher_->synthesiseGrain(output);
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
        RecordMaxCycles(maxAnalysisSynthesisCycles_, analysisStartCycles);
#endif
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
    && defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
        if (measureStages_)
        measuredSynthesisCycles_ += ReadCycleCounter() - synthesisStartCycles;
#endif
        const auto* begin = output.request[Bungee::OutputChunk::begin];
        const auto* end = output.request[Bungee::OutputChunk::end];
        const bool validRequests = begin != nullptr && end != nullptr
                                && std::isfinite(begin->position)
                                && std::isfinite(end->position);
        if (validRequests && output.frameCount > 0
            && static_cast<std::size_t>(output.frameCount) <= fifoCapacity_)
        {
            const double positionStep =
                (end->position - begin->position) / output.frameCount;
            for (int i = 0; i < output.frameCount; ++i)
            {
                const double position = begin->position + positionStep * i;
                const bool reachedTarget = speed < 0.0f
                                         ? position <= targetPosition_
                                         : position >= targetPosition_;
                if (!prerollComplete_ && reachedTarget)
                    prerollComplete_ = true;
                if (!prerollComplete_ || !std::isfinite(output.data[i]))
                    continue;
                if (fifoCount_ == fifoCapacity_)
                    break;
                outputFifo_[fifoWrite_] = output.data[i];
                positionFifo_[fifoWrite_] = Wrap(position, windowFrames);
                fifoWrite_ = (fifoWrite_ + 1) % fifoCapacity_;
                ++fifoCount_;
            }
        }

        stretcher_->next(request_);
        request_.reset = false;
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
        RecordMaxCycles(maxGrainCycles_, chunkStartCycles);
#endif
        return fifoCount_ != 0;
    }
#endif

    Bungee::Stretcher<Bungee::Basic>* stretcher_ = nullptr;
#if defined(KARMA_BUNGEE_STREAMING_DIAGNOSTIC)
    Bungee::Stream<Bungee::Basic>* stream_ = nullptr;
    float streamingInput_[streamingBlockFrames_]{};
    float streamingOutput_[streamingBlockFrames_]{};
    std::size_t streamingInputFramesFed_ = 0;
    std::size_t streamingOutputFramesProduced_ = 0;
#else
    float* input_ = nullptr;
    bool ownsInput_ = false;
    std::size_t inputCapacity_ = 0;
    bool prerollComplete_ = false;
    Bungee::Request request_{};
#endif
    volatile uint32_t maxResetCycles_ = 0;
    volatile uint32_t maxGrainCycles_ = 0;
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
    && defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
    uint64_t measuredAnalysisCycles_ = 0;
    uint64_t measuredSynthesisCycles_ = 0;
    bool measureStages_ = false;
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
    volatile uint32_t maxInputCycles_ = 0;
    volatile uint32_t maxAnalysisSynthesisCycles_ = 0;
#endif
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
    static_assert(std::atomic<float>::is_always_lock_free);
    std::atomic<bool> asyncEnabled_{false};
    std::atomic<uint32_t> asyncResetGeneration_{0};
    uint32_t asyncWorkerGeneration_ = UINT32_MAX;
    std::atomic<float> asyncResetPosition_{0.0f};
    std::atomic<float> asyncResetSpeed_{1.0f};
    std::atomic<float> asyncResetPitch_{1.0f};
    std::atomic<uint32_t> asyncParameterSequence_{0};
    std::atomic<uint32_t> asyncRegionFrames_{0};
    std::atomic<float> asyncWindowStart_{0.0f};
    std::atomic<float> asyncWindowFrames_{0.0f};
    std::atomic<float> asyncSpeed_{1.0f};
    std::atomic<float> asyncPitch_{1.0f};
    std::atomic<const float*> asyncBuffer_{nullptr};
    AsyncEntry* asyncQueue_ = nullptr;
    std::atomic<uint32_t> asyncReadIndex_{0};
    std::atomic<uint32_t> asyncWriteIndex_{0};
    std::atomic<uint32_t> asyncUnderruns_{0};
    std::atomic<bool> asyncHasProduced_{false};
#endif
    float outputFifo_[fifoCapacity_]{};
    double positionFifo_[fifoCapacity_]{};
    std::size_t fifoRead_ = 0;
    std::size_t fifoWrite_ = 0;
    std::size_t fifoCount_ = 0;
    double targetPosition_ = 0.0;
#if defined(KARMA_BUNGEE_LOW_RATE_DIAGNOSTIC)
    OutputSample upsampleCurrent_{};
    OutputSample upsampleNext_{};
    double sourceSamplesPerBungeeSample_ = 1.0;
    double upsamplePhase_ = 0.0;
    bool upsampleInitialized_ = false;
#endif
};
}
}
