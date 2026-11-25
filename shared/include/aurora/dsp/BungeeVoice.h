#pragma once

#include <bungee/Bungee.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>

#ifndef KARMA_BUNGEE_SYNTHESIS_HOP_ADJUST
#define KARMA_BUNGEE_SYNTHESIS_HOP_ADJUST -1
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
        delete stretcher_;
        if (ownsInput_)
            delete[] input_;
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
        stretcher_ = new (std::nothrow) Bungee::Stretcher<Bungee::Basic>(
            {sampleRate, sampleRate}, 1, KARMA_BUNGEE_SYNTHESIS_HOP_ADJUST);
        if (stretcher_ == nullptr)
            return false;
        inputCapacity_ = static_cast<std::size_t>(stretcher_->maxInputFrameCount());
        if (inputScratch != nullptr
            && inputScratchCapacity >= inputCapacity_)
            input_ = inputScratch;
        else
        {
            input_ = new (std::nothrow) float[inputCapacity_];
            ownsInput_ = true;
        }
        return input_ != nullptr;
#endif
    }

    void Reset(double position, float speed, float pitch)
    {
        if (stretcher_ == nullptr)
            return;
        targetPosition_ = position;
        request_.position = position;
        request_.speed = speed;
        request_.pitch = pitch;
        request_.reset = true;
        request_.resampleMode = resampleMode_autoInOut;
        stretcher_->preroll(request_);
        fifoRead_ = fifoWrite_ = fifoCount_ = 0;
        prerollComplete_ = false;
    }

    bool Pop(const float* buffer,
             std::size_t regionFrames,
             double windowStart,
             double windowFrames,
             float speed,
             float pitch,
             OutputSample& output)
    {
        output = OutputSample{};
        if (stretcher_ == nullptr || input_ == nullptr || regionFrames == 0
            || windowFrames < 1.0)
            return false;
        if (fifoCount_ == 0
            && !MakeChunk(buffer, regionFrames, windowStart, windowFrames,
                          speed, pitch))
            return false;
        if (fifoCount_ == 0)
            return false;

        output.sample = outputFifo_[fifoRead_];
        output.position = positionFifo_[fifoRead_];
        fifoRead_ = (fifoRead_ + 1) % fifoCapacity_;
        --fifoCount_;
        return true;
    }

  private:
    static constexpr std::size_t fifoCapacity_ = 4096;

    static double Wrap(double position, double length)
    {
        position -= std::floor(position / length) * length;
        return position < 0.0 ? position + length : position;
    }

    bool MakeChunk(const float* buffer,
                   std::size_t regionFrames,
                   double windowStart,
                   double windowFrames,
                   float speed,
                   float pitch)
    {
        request_.speed = speed;
        request_.pitch = pitch;
        const Bungee::InputChunk chunk = stretcher_->specifyGrain(request_);
        const int count = chunk.end - chunk.begin;
        if (count <= 0 || static_cast<std::size_t>(count) > inputCapacity_)
        {
            stretcher_->next(request_);
            request_.reset = false;
            return false;
        }

        for (int i = 0; i < count; ++i)
        {
            const double loopPosition = Wrap(
                static_cast<double>(chunk.begin + i), windowFrames);
            const double sourcePosition = Wrap(windowStart + loopPosition,
                                               static_cast<double>(regionFrames));
            const std::size_t first = static_cast<std::size_t>(sourcePosition);
            const std::size_t second = (first + 1) % regionFrames;
            const float fraction = static_cast<float>(sourcePosition - first);
            input_[i] = buffer[first] + (buffer[second] - buffer[first]) * fraction;
        }

        stretcher_->analyseGrain(input_, 1);
        Bungee::OutputChunk output{};
        stretcher_->synthesiseGrain(output);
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
        return fifoCount_ != 0;
    }

    Bungee::Stretcher<Bungee::Basic>* stretcher_ = nullptr;
    float* input_ = nullptr;
    bool ownsInput_ = false;
    std::size_t inputCapacity_ = 0;
    float outputFifo_[fifoCapacity_]{};
    double positionFifo_[fifoCapacity_]{};
    std::size_t fifoRead_ = 0;
    std::size_t fifoWrite_ = 0;
    std::size_t fifoCount_ = 0;
    double targetPosition_ = 0.0;
    bool prerollComplete_ = false;
    Bungee::Request request_{};
};
}
}
