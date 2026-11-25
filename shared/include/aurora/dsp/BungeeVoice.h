#pragma once

#include <bungee/Bungee.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>

namespace aurora
{
namespace dsp
{
// Small pull adapter for Bungee's granular API. Each looper side owns a mono
// stretcher so its speed and pitch can be controlled independently.
class BungeeVoice
{
  public:
    // At 48 kHz and Bungee's default synthesis hop, Basic requests at most
    // 16385 input frames for its supported pitch range.
    static constexpr std::size_t MaxInputFramesAt48k = 16385;

    bool Initialize(int sampleRate,
                    float* inputScratch = nullptr,
                    std::size_t inputScratchCapacity = 0)
    {
#if defined(KARMA_DIRECT_BUFFER_TEST)
        (void)sampleRate;
        (void)inputScratch;
        (void)inputScratchCapacity;
        return true;
#else
        stretcher_ = new (std::nothrow) Bungee::Stretcher<Bungee::Basic>(
            {sampleRate, sampleRate}, 1);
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
        request_.position = position;
        request_.speed = speed;
        request_.pitch = pitch;
        request_.reset = true;
        request_.resampleMode = resampleMode_autoInOut;
        stretcher_->preroll(request_);
        fifoRead_ = fifoWrite_ = fifoCount_ = 0;
        fallbackFramesRemaining_ = 0;
        primed_ = false;
        discardPrerollChunk_ = true;
    }

    float Pop(const float* buffer,
              std::size_t regionFrames,
              double windowStart,
              double windowFrames,
              float speed,
              float pitch,
              float fallback)
    {
        if (stretcher_ == nullptr || input_ == nullptr || regionFrames == 0
            || windowFrames < 1.0)
            return fallback;
        if (fallbackFramesRemaining_ > 0)
        {
            --fallbackFramesRemaining_;
            return fallback;
        }
        if (!primed_)
        {
            request_.speed = speed;
            request_.pitch = pitch;
            request_.reset = true;
            primed_ = true;
        }
        if (fifoCount_ == 0 && !MakeChunk(buffer, regionFrames, windowStart,
                                          windowFrames, speed, pitch))
        {
            if (fallbackFramesRemaining_ > 0)
                --fallbackFramesRemaining_;
            return fallback;
        }
        const float sample = outputFifo_[fifoRead_];
        fifoRead_ = (fifoRead_ + 1) % fifoCapacity_;
        --fifoCount_;
        return sample;
    }

  private:
    static constexpr std::size_t fifoCapacity_ = 4096;

    static double Wrap(double position, double length)
    {
        position -= static_cast<double>(static_cast<int64_t>(position / length)) * length;
        while (position < 0.0)
            position += length;
        while (position >= length)
            position -= length;
        return position;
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
            return false;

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
        const bool outputHasValidStart =
            output.request[Bungee::OutputChunk::begin] != nullptr
            && std::isfinite(
                output.request[Bungee::OutputChunk::begin]->position);
        if (!outputHasValidStart || discardPrerollChunk_)
        {
            if (outputHasValidStart)
                discardPrerollChunk_ = false;
            fallbackFramesRemaining_ = static_cast<std::size_t>(
                output.frameCount > 0 ? output.frameCount : 1);
            stretcher_->next(request_);
            request_.reset = false;
            return false;
        }
        if (output.frameCount < 0
            || static_cast<std::size_t>(output.frameCount) > fifoCapacity_)
            return false;
        for (int i = 0; i < output.frameCount; ++i)
            if (!std::isfinite(output.data[i]))
            {
                fallbackFramesRemaining_ =
                    static_cast<std::size_t>(output.frameCount);
                stretcher_->next(request_);
                request_.reset = false;
                return false;
            }
        if (static_cast<std::size_t>(output.frameCount) > fifoCapacity_ - fifoCount_)
            return false;
        for (int i = 0; i < output.frameCount; ++i)
        {
            outputFifo_[fifoWrite_] = output.data[i];
            fifoWrite_ = (fifoWrite_ + 1) % fifoCapacity_;
            ++fifoCount_;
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
    std::size_t fifoRead_ = 0;
    std::size_t fifoWrite_ = 0;
    std::size_t fifoCount_ = 0;
    std::size_t fallbackFramesRemaining_ = 0;
    Bungee::Request request_{};
    bool primed_ = false;
    bool discardPrerollChunk_ = false;
};
}
}
