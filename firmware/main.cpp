#include "aurora.h"
#include "aurora/dsp/BootUsbWait.h"
#include "aurora/dsp/KarmaControlState.h"
#include "aurora/dsp/RecordingCapture.h"
#include "aurora/dsp/ScreenButtonGate.h"
#include "aurora/dsp/ShiftHoldReset.h"
#include "aurora/dsp/StartupAudioFade.h"
#include "aurora/dsp/StereoLooper.h"
#include "LoopWavStore.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace daisy;
using namespace aurora;

namespace
{
enum StorageStatus : uint8_t
{
    StorageNoFile,
    StorageReading,
    StorageWriting,
    StorageSaved,
    StorageUnsaved,
    StorageError
};

Hardware hardware;
// USB loop persistence is parked; the granular build reads configuration at boot.
constexpr bool usbPersistenceEnabled = false;
constexpr std::size_t sampleRate = 48000;
constexpr std::size_t maxLoopSamples = 40U * sampleRate;
constexpr std::size_t maxRepeatSamples = sampleRate * 2;
std::size_t workingLoopSamples = 0;
float loopBufferLeft[maxLoopSamples] DSY_SDRAM_BSS;
float loopBufferRight[maxLoopSamples] DSY_SDRAM_BSS;
float repeatBufferLeft[maxRepeatSamples] DSY_SDRAM_BSS;
float repeatBufferRight[maxRepeatSamples] DSY_SDRAM_BSS;
aurora::dsp::StereoLooper looper;
aurora::dsp::StartupAudioFade startupAudioFade(sampleRate);
aurora::dsp::KarmaControlState controlState;
volatile bool recording_status = false;
volatile bool erasing_status = false;
volatile bool clearing_status = false;
volatile uint8_t mode_indicator = 0x03;
volatile bool clear_loop_led_pulses = false;
bool control_state_initialized = false;
float filtered_control_inputs[aurora::dsp::KarmaControlState::ControlCount]{};
bool control_input_filter_initialized = false;
bool shift_consumed = false;
bool shift_button_was_pressed = false;
#if defined(KARMA_GRANULAR_EXPERIMENT)
aurora::dsp::ShiftHoldReset shiftHoldReset;
float resetControlAnchor[aurora::dsp::KarmaControlState::ControlCount]{};
float resetKnobAnchor[aurora::dsp::KarmaControlState::ControlCount]{};
float resetCvAnchor[aurora::dsp::KarmaControlState::ControlCount]{};
volatile bool resetConfirmationPending = false;
volatile bool resetCountdownPending = false;
#endif
aurora::dsp::RecordingCapture recordingCapture;
aurora::dsp::ScreenButtonGate screenButtonGate;
LoopWavStore loopWavStore;
volatile bool storage_io_busy = false;
volatile bool storage_audio_quiesced = false;
volatile uint8_t storage_status = StorageNoFile;
volatile uint8_t loop_end_events = 0;
bool storage_load_attempted = false;
bool storage_ram_only_changes = false;
bool storage_blocked = false;
uint32_t storage_status_until = 0;
uint32_t storage_activity_led_until = 0;
bool storage_activity_led_on = false;
uint32_t loop_end_pulse_until[2]{};
char loopFilePath[16]{};

#if defined(KARMA_GRANULAR_EXPERIMENT)
bool bootUsbActive = false;
void OnBootUsbActive(void*) { bootUsbActive = true; }
void OnBootUsbDisconnect(void*) { bootUsbActive = false; }

bool LoadGranularConfig(aurora::dsp::GranularConfig& config)
{
    hardware.PrepareMedia(nullptr, OnBootUsbDisconnect, OnBootUsbActive);
    const uint32_t started = HAL_GetTick();
    bool valid = true;
    aurora::dsp::BootUsbWait wait;
    while (true)
    {
        if (usb.Process() != USBHostHandle::Result::OK)
        {
            valid = false;
            break;
        }
        if (!wait.ShouldWait(HAL_GetTick() - started, usb.GetPresent(),
                             bootUsbActive && usb.GetReady()))
            break;
        System::Delay(10);
    }
    if (valid && (!bootUsbActive || !usb.GetReady()) && usb.GetPresent())
        valid = false;

    if (valid && bootUsbActive && usb.GetReady())
    {
        char path[64]{};
        const int length = std::snprintf(path, sizeof(path), "%sgranular-config.json",
                                         fatfs_interface.GetUSBPath());
        if (length < 0 || static_cast<std::size_t>(length) >= sizeof(path))
            valid = false;
        else
        {
            FIL file;
            const FRESULT opened = f_open(&file, path, FA_READ);
            if (opened == FR_OK)
            {
                char text[1024]{};
                UINT bytesRead = 0;
                const bool sizeOk = f_size(&file) < sizeof(text);
                const FRESULT read = sizeOk
                                   ? f_read(&file, text, sizeof(text) - 1, &bytesRead)
                                   : FR_INVALID_PARAMETER;
                const FRESULT closed = f_close(&file);
                valid = read == FR_OK && closed == FR_OK && bytesRead > 0
                     && std::strlen(text) == bytesRead && config.Parse(text);
            }
            else if (opened != FR_NO_FILE && opened != FR_NO_PATH)
                valid = false;
        }
    }
    if (!usbPersistenceEnabled && usb.Deinit() != USBHostHandle::Result::OK)
        valid = false;
    return valid;
}
#endif

using ControlState = aurora::dsp::KarmaControlState;
using LooperParameters = aurora::dsp::StereoLooper::ChannelParameters;

float ClampControl(float value)
{
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

float ReadControl(int knob, int cv)
{
    return ClampControl(hardware.GetKnobValue(knob) + hardware.GetCvValue(cv));
}

LooperParameters MakeLooperParameters(std::size_t channel,
                                      bool active,
                                      bool record,
                                      bool erase,
                                      bool clearAll,
                                      bool fullLength,
                                      bool finishCapturedWindow)
{
    const auto& controls = controlState.GetChannel(channel);
    LooperParameters parameters;
    parameters.start = fullLength || finishCapturedWindow
                     ? 0.0f
                     : controls.controls[ControlState::Warp]
                           * static_cast<float>(workingLoopSamples)
                           / static_cast<float>(maxLoopSamples);
    parameters.length = fullLength
                      ? 1.0f
                      : finishCapturedWindow
                      ? static_cast<float>(workingLoopSamples)
                            / static_cast<float>(maxLoopSamples)
                      : ControlState::MapTimeRatio(controls.controls[ControlState::Time])
                            * static_cast<float>(workingLoopSamples)
                            / static_cast<float>(maxLoopSamples);
#if defined(KARMA_GRANULAR_EXPERIMENT)
    if (!fullLength && !finishCapturedWindow)
        parameters.length = ControlState::MapGranularLengthFrames(
            controls.controls[ControlState::Time], workingLoopSamples, sampleRate)
            / static_cast<float>(maxLoopSamples);
#endif
    parameters.regionLength = fullLength
                            ? 1.0f
                            : static_cast<float>(workingLoopSamples)
                                  / static_cast<float>(maxLoopSamples);
    parameters.speed = fullLength
                     ? 1.0f
                     : controlState.GetBlurSpeedMode()
                               == ControlState::BlurSpeedMode::Quantized
                         ? ControlState::MapQuantizedBlurSpeed(
                               controls.controls[ControlState::Blur])
                         : ControlState::MapBlurSpeed(
                               controls.controls[ControlState::Blur]);
#if defined(KARMA_GRANULAR_EXPERIMENT)
    if (!fullLength
        && controlState.GetBlurSpeedMode() == ControlState::BlurSpeedMode::Continuous)
        parameters.speed =
            ControlState::MapGranularSpeed(controls.controls[ControlState::Blur]);
#endif
    parameters.mix = ControlState::MapMix(controls.controls[ControlState::Mix]);
    parameters.pan = controls.pan;
#if defined(KARMA_GRANULAR_EXPERIMENT)
    parameters.pitchRatio =
        ControlState::MapGranularPitchRatio(
            controls.controls[ControlState::Reflect]);
    parameters.inputMonitorLevel =
        ControlState::MapGranularLevel(
            ControlState::MapMix(controls.controls[ControlState::Mix]));
    parameters.inputRecordLevel = controls.inputRecordLevel;
    parameters.loopLevel = ControlState::MapGranularLevel(
        controls.controls[ControlState::Atmosphere]);
#else
    parameters.reflect = ControlState::MapDegradeAmount(
        controls.controls[ControlState::Reflect]);
    parameters.reflectMix = controls.crushMix;
    // Reflect controls the paired read-head slip and bit-crush amount.
    parameters.slippage = parameters.reflect;
    parameters.atmosphere = controls.controls[ControlState::Atmosphere];
    for (std::size_t i = 0;
         i < aurora::dsp::KarmaEffects::DropoutProbabilityCount;
         ++i)
        parameters.dropoutProbabilities[i] = parameters.atmosphere * 0.25f;
#endif
    parameters.windowUpdateMode =
        controlState.GetWindowUpdateMode() == ControlState::WindowUpdateMode::Jump
            ? aurora::dsp::StereoLooper::WindowUpdateMode::Jump
            : aurora::dsp::StereoLooper::WindowUpdateMode::Smooth;
    parameters.glitchDuration = controls.glitchDuration;
    parameters.record = active && record && !clearAll;
    parameters.recordFromStart = active && fullLength;
    parameters.finishRecordAtFullWindow = finishCapturedWindow;
    parameters.erase = active && erase;
    parameters.clearAll = clearAll;
    return parameters;
}

bool LooperBusy()
{
    const uint32_t interruptState = __get_PRIMASK();
    __disable_irq();
    const bool busy = looper.IsRecording() || looper.IsErasing()
                   || looper.IsClearing();
    __set_PRIMASK(interruptState);
    return busy;
}

bool HasDirtyRanges()
{
    const uint32_t interruptState = __get_PRIMASK();
    __disable_irq();
    const bool dirty = looper.HasDirtyRange(0) || looper.HasDirtyRange(1);
    __set_PRIMASK(interruptState);
    return dirty;
}

const char* StorageResultName(LoopWavStore::Result result)
{
    switch (result)
    {
        case LoopWavStore::Result::Loaded: return "loaded";
        case LoopWavStore::Result::NoFile: return "no_file";
        case LoopWavStore::Result::Ok: return "ok";
        case LoopWavStore::Result::InvalidFile: return "invalid_file";
        case LoopWavStore::Result::IoError: return "io_error";
    }
    return "unknown";
}

const char* FatFsResultName(FRESULT result)
{
    switch (result)
    {
        case FR_OK: return "FR_OK";
        case FR_DISK_ERR: return "FR_DISK_ERR";
        case FR_INT_ERR: return "FR_INT_ERR";
        case FR_NOT_READY: return "FR_NOT_READY";
        case FR_NO_FILE: return "FR_NO_FILE";
        case FR_NO_PATH: return "FR_NO_PATH";
        case FR_INVALID_NAME: return "FR_INVALID_NAME";
        case FR_DENIED: return "FR_DENIED";
        case FR_EXIST: return "FR_EXIST";
        case FR_INVALID_OBJECT: return "FR_INVALID_OBJECT";
        case FR_WRITE_PROTECTED: return "FR_WRITE_PROTECTED";
        case FR_INVALID_DRIVE: return "FR_INVALID_DRIVE";
        case FR_NOT_ENABLED: return "FR_NOT_ENABLED";
        case FR_NO_FILESYSTEM: return "FR_NO_FILESYSTEM";
        case FR_MKFS_ABORTED: return "FR_MKFS_ABORTED";
        case FR_TIMEOUT: return "FR_TIMEOUT";
        case FR_LOCKED: return "FR_LOCKED";
        case FR_NOT_ENOUGH_CORE: return "FR_NOT_ENOUGH_CORE";
        case FR_TOO_MANY_OPEN_FILES: return "FR_TOO_MANY_OPEN_FILES";
        case FR_INVALID_PARAMETER: return "FR_INVALID_PARAMETER";
    }
    return "FR_UNKNOWN";
}

void AppendStorageLog(const char* action,
                      LoopWavStore::Result result,
                      const char* operation,
                      FRESULT fatFsResult)
{
    char logPath[32]{};
    std::snprintf(logPath,
                  sizeof(logPath),
                  "%s/KARMA.LOG",
                  fatfs_interface.GetUSBPath());
    FIL file;
    if (f_open(&file, logPath, FA_WRITE | FA_OPEN_APPEND) != FR_OK)
        return;

    char line[128]{};
    const int lineLength = std::snprintf(
        line,
        sizeof(line),
        "%lu %s %s op=%s fatfs=%s(%u)\r\n",
        static_cast<unsigned long>(HAL_GetTick()),
        action,
        StorageResultName(result),
        operation,
        FatFsResultName(fatFsResult),
        static_cast<unsigned>(fatFsResult));
    if (lineLength > 0
        && static_cast<std::size_t>(lineLength) < sizeof(line))
    {
        UINT bytesWritten = 0;
        if (f_write(&file,
                    line,
                    static_cast<UINT>(lineLength),
                    &bytesWritten) == FR_OK
            && bytesWritten == static_cast<UINT>(lineLength))
            f_sync(&file);
    }
    f_close(&file);
}

bool QuiesceAudioForStorage()
{
    storage_io_busy = true;
    const uint32_t start = HAL_GetTick();
    while (!storage_audio_quiesced)
    {
        usb.Process();
        if (HAL_GetTick() - start > 1000)
        {
            storage_io_busy = false;
            storage_status = StorageError;
            storage_blocked = true;
            return false;
        }
    }
    return true;
}

void UpdateStorageActivityLed()
{
    const uint32_t now = HAL_GetTick();
    if (now < storage_activity_led_until)
        return;
    storage_activity_led_on = !storage_activity_led_on;
    storage_activity_led_until = now + 150;
    hardware.SetLed(LED_FREEZE,
                    0.0f,
                    storage_activity_led_on ? 1.0f : 0.0f,
                    0.0f);
    hardware.WriteLeds();
}

void ResumeAudioAfterStorage()
{
    storage_audio_quiesced = false;
    storage_io_busy = false;
}

void TakeDirtyRanges(aurora::dsp::StereoLooper::DirtyRange& left,
                     aurora::dsp::StereoLooper::DirtyRange& right)
{
    const uint32_t interruptState = __get_PRIMASK();
    __disable_irq();
    left = looper.TakeDirtyRange(0);
    right = looper.TakeDirtyRange(1);
    __set_PRIMASK(interruptState);
}

void LoadLoopFile()
{
    if (!QuiesceAudioForStorage())
        return;

    storage_status = StorageReading;
    storage_activity_led_on = false;
    storage_activity_led_until = 0;
    UpdateStorageActivityLed();
    std::size_t loadedFrames = 0;
    const auto result = loopWavStore.Load(loopFilePath,
                                           loopBufferLeft,
                                           loopBufferRight,
                                           maxLoopSamples,
                                           loadedFrames,
                                           UpdateStorageActivityLed);
    AppendStorageLog("LOAD",
                     result,
                     loopWavStore.LastErrorOperation(),
                     loopWavStore.LastFatFsResult());
    if (result == LoopWavStore::Result::Loaded)
    {
        if (!looper.SetLoopRegion(0, loadedFrames))
        {
            storage_status = StorageError;
            storage_blocked = true;
        }
        else
        {
            workingLoopSamples = loadedFrames;
            storage_status = StorageSaved;
            storage_status_until = HAL_GetTick() + 1000;
        }
    }
    else if (result == LoopWavStore::Result::NoFile)
        storage_status = StorageNoFile;
    else
    {
        looper.Clear();
        looper.SetLoopRegion(0, 0);
        workingLoopSamples = 0;
        storage_status = StorageError;
        storage_blocked = true;
    }
    ResumeAudioAfterStorage();
}

void ServiceLoopStorage()
{
    const bool ready = usb.GetReady();
    const bool dirty = HasDirtyRanges();
    const bool busy = LooperBusy();

    if (!storage_load_attempted && ready)
    {
        if (busy)
            return;
        storage_load_attempted = true;
        if (storage_ram_only_changes || dirty)
        {
            storage_ram_only_changes = true;
            storage_blocked = true;
            storage_status = StorageUnsaved;
            return;
        }
        const char* volumePath = fatfs_interface.GetUSBPath();
        std::snprintf(loopFilePath,
                      sizeof(loopFilePath),
                      "%s/LOOP.WAV",
                      volumePath);
        LoadLoopFile();
    }

    if (busy || !dirty)
        return;

    if (!ready)
    {
        storage_ram_only_changes = true;
        storage_blocked = true;
        storage_status = StorageUnsaved;
        return;
    }
    if (storage_blocked || !storage_load_attempted)
    {
        storage_status = storage_ram_only_changes
                       ? StorageUnsaved
                       : StorageError;
        return;
    }

    if (!QuiesceAudioForStorage())
        return;
    if (LooperBusy())
    {
        ResumeAudioAfterStorage();
        return;
    }
    aurora::dsp::StereoLooper::DirtyRange leftDirty;
    aurora::dsp::StereoLooper::DirtyRange rightDirty;
    TakeDirtyRanges(leftDirty, rightDirty);
    if (!leftDirty.dirty && !rightDirty.dirty)
    {
        ResumeAudioAfterStorage();
        return;
    }

    storage_status = StorageWriting;
    storage_activity_led_on = false;
    storage_activity_led_until = 0;
    UpdateStorageActivityLed();
    const auto result = loopWavStore.Save(loopFilePath,
                                          loopBufferLeft,
                                          loopBufferRight,
                                          maxLoopSamples,
                                          workingLoopSamples,
                                          leftDirty,
                                          rightDirty,
                                          UpdateStorageActivityLed);
    ResumeAudioAfterStorage();
    AppendStorageLog("SAVE",
                     result,
                     loopWavStore.LastErrorOperation(),
                     loopWavStore.LastFatFsResult());
    if (result == LoopWavStore::Result::Ok)
    {
        storage_status = StorageSaved;
        storage_status_until = HAL_GetTick() + 1000;
    }
    else
    {
        storage_blocked = true;
        storage_status = StorageError;
    }
}

void UpdateModeIndicator()
{
    const auto mode = controlState.GetMode();
    mode_indicator = mode == ControlState::Mode::Left ? 0x01
                   : mode == ControlState::Mode::Right ? 0x02
                   : mode == ControlState::Mode::BothOptions ? 0x0c
                   : mode == ControlState::Mode::LeftOptions ? 0x04
                   : mode == ControlState::Mode::RightOptions ? 0x08
                                                       : 0x03;
}

uint8_t TakeLoopEndEvents()
{
    const uint32_t interruptState = __get_PRIMASK();
    __disable_irq();
    const uint8_t events = loop_end_events;
    loop_end_events = 0;
    __set_PRIMASK(interruptState);
    return events;
}

void UpdateChannelLeds()
{
    const uint32_t now = HAL_GetTick();
    if (clear_loop_led_pulses)
    {
        const uint32_t interruptState = __get_PRIMASK();
        __disable_irq();
        loop_end_pulse_until[0] = 0;
        loop_end_pulse_until[1] = 0;
        loop_end_events = 0;
        clear_loop_led_pulses = false;
        __set_PRIMASK(interruptState);
    }
    const uint8_t events = TakeLoopEndEvents();
    for (std::size_t channel = 0; channel < 2; ++channel)
        if ((events & (1U << channel)) != 0)
            loop_end_pulse_until[channel] = now + 120;

    const bool leftSelected = (mode_indicator & 0x01U) != 0;
    const bool rightSelected = (mode_indicator & 0x02U) != 0;
    const bool leftLoopRestart = now < loop_end_pulse_until[0];
    const bool rightLoopRestart = now < loop_end_pulse_until[1];
    const bool leftOptions = (mode_indicator & 0x04U) != 0;
    const bool rightOptions = (mode_indicator & 0x08U) != 0;
#if defined(KARMA_GRANULAR_EXPERIMENT)
    static uint32_t resetConfirmationStarted = 0;
    static bool resetConfirmationActive = false;
    static uint32_t resetCountdownStarted = 0;
    static bool resetCountdownActive = false;
    const uint32_t interruptState = __get_PRIMASK();
    __disable_irq();
    const bool resetPending = resetConfirmationPending;
    const bool countdownPending = resetCountdownPending;
    resetConfirmationPending = false;
    resetCountdownPending = false;
    __set_PRIMASK(interruptState);
    if (resetPending)
    {
        resetConfirmationStarted = now;
        resetConfirmationActive = true;
    }
    if (countdownPending)
    {
        resetCountdownStarted = now;
        resetCountdownActive = true;
    }
    if (resetCountdownActive && now - resetCountdownStarted >= 120)
        resetCountdownActive = false;
    if (resetConfirmationActive && now - resetConfirmationStarted >= 700)
        resetConfirmationActive = false;
    const bool resetConfirmation = resetConfirmationActive || resetCountdownActive;
#else
    const bool resetConfirmation = false;
#endif
    hardware.SetLed(LED_1, leftOptions ? 1.0f : 0.0f,
                    leftSelected || leftOptions ? 1.0f : 0.0f, 0.0f);
    hardware.SetLed(LED_2, 0.0f, leftLoopRestart || resetConfirmation ? 1.0f : 0.0f, 0.0f);
    hardware.SetLed(LED_3, 0.0f, 0.0f, rightLoopRestart || resetConfirmation ? 1.0f : 0.0f);
    hardware.SetLed(LED_4, rightOptions ? 1.0f : 0.0f, 0.0f,
                    rightSelected ? 1.0f : 0.0f);
}
void AudioCallback(AudioHandle::InputBuffer input,
                   AudioHandle::OutputBuffer output,
                   size_t frameCount)
{
    if (storage_io_busy)
    {
        storage_audio_quiesced = true;
        for (size_t frame = 0; frame < frameCount; ++frame)
        {
            output[0][frame] = input[0][frame];
            output[1][frame] = input[1][frame];
        }
        startupAudioFade.Process(output[0], output[1], frameCount);
        return;
    }
    storage_audio_quiesced = false;
    hardware.ProcessAllControls();
    const float movementKnobs[ControlState::ControlCount] = {
        hardware.GetKnobValue(KNOB_WARP), hardware.GetKnobValue(KNOB_TIME),
        hardware.GetKnobValue(KNOB_BLUR), hardware.GetKnobValue(KNOB_REFLECT),
        hardware.GetKnobValue(KNOB_ATMOSPHERE), hardware.GetKnobValue(KNOB_MIX)};
    const float movementCv[ControlState::ControlCount] = {
        hardware.GetCvValue(CV_WARP), hardware.GetCvValue(CV_TIME),
        hardware.GetCvValue(CV_BLUR), hardware.GetCvValue(CV_REFLECT),
        hardware.GetCvValue(CV_ATMOSPHERE), hardware.GetCvValue(CV_MIX)};
    const float rawControlInputs[ControlState::ControlCount] = {
        ReadControl(KNOB_WARP, CV_WARP),
        ReadControl(KNOB_TIME, CV_TIME),
        ReadControl(KNOB_BLUR, CV_BLUR),
        ReadControl(KNOB_REFLECT, CV_REFLECT),
        ReadControl(KNOB_ATMOSPHERE, CV_ATMOSPHERE),
        ReadControl(KNOB_MIX, CV_MIX)};
    if (!control_input_filter_initialized)
    {
        for (std::size_t control = 0; control < ControlState::ControlCount; ++control)
            filtered_control_inputs[control] = rawControlInputs[control];
        control_input_filter_initialized = true;
    }
    else
    {
        constexpr float controlSmoothingSeconds = 0.02f;
        const float elapsedSeconds = static_cast<float>(frameCount)
                                   / static_cast<float>(sampleRate);
        const float smoothing = 1.0f
                              - std::exp(-elapsedSeconds
                                         / controlSmoothingSeconds);
        for (std::size_t control = 0; control < ControlState::ControlCount; ++control)
            filtered_control_inputs[control] += smoothing
                * (rawControlInputs[control] - filtered_control_inputs[control]);
    }
    float controlInputs[ControlState::ControlCount];
    for (std::size_t control = 0; control < ControlState::ControlCount; ++control)
        controlInputs[control] = filtered_control_inputs[control];
    if (!control_state_initialized)
    {
        controlState.Initialize(controlInputs);
        control_state_initialized = true;
    }

    const bool shiftHeld = hardware.GetButton(SW_SHIFT).Pressed();
    if (shiftHeld && !shift_button_was_pressed)
        shift_consumed = false;

    const bool rawRecordHeld = hardware.GetButton(SW_REVERSE).Pressed()
                         || hardware.GetGateState(GATE_REVERSE);
    const bool rawEraseHeld = hardware.GetButton(SW_FREEZE).Pressed()
                        || hardware.GetGateState(GATE_FREEZE);
    const auto buttons = screenButtonGate.Update(controlState.IsOptionsScreen(),
                                                  rawRecordHeld, rawEraseHeld);
    const bool recordHeld = buttons.record;
    const bool eraseHeld = buttons.erase;
    const bool fullErase = eraseHeld && shiftHeld
                        && hardware.GetButton(SW_FREEZE).Pressed();
    const bool captureBlocked = fullErase || looper.IsClearing();
    const auto capture = recordingCapture.Update(recordHeld,
                                                  shiftHeld,
                                                  captureBlocked,
                                                  frameCount,
                                                  maxLoopSamples,
                                                  workingLoopSamples);
    const bool shiftRecordActive = !captureBlocked && shiftHeld && recordHeld;
    controlState.Update(controlInputs,
                        shiftHeld,
                        hardware.GetKnobValue(KNOB_BLUR),
                        hardware.GetKnobValue(KNOB_MIX),
                        movementKnobs, movementCv);
    if (controlState.ShiftActionTriggeredThisUpdate()
        || shiftRecordActive
        || fullErase
        || (controlState.IsOptionsScreen() && shiftHeld
            && (rawRecordHeld || rawEraseHeld)))
        shift_consumed = true;

#if defined(KARMA_GRANULAR_EXPERIMENT)
    if (shiftHeld && !shift_button_was_pressed)
        for (std::size_t control = 0; control < ControlState::ControlCount; ++control)
        {
            resetControlAnchor[control] = rawControlInputs[control];
            resetKnobAnchor[control] = movementKnobs[control];
            resetCvAnchor[control] = movementCv[control];
        }
    bool resetActivity = shift_consumed || rawRecordHeld || rawEraseHeld;
    if (shiftHeld)
        for (std::size_t control = 0; control < ControlState::ControlCount; ++control)
            if (std::fabs(rawControlInputs[control] - resetControlAnchor[control]) > 0.02f
                || std::fabs(movementKnobs[control] - resetKnobAnchor[control]) > 0.02f
                || std::fabs(movementCv[control] - resetCvAnchor[control]) > 0.02f)
                resetActivity = true;
    if (shiftHeld && resetActivity)
        shift_consumed = true;
    const uint32_t resetNow = HAL_GetTick();
    const bool resetTriggered = shiftHoldReset.Update(shiftHeld, resetActivity, resetNow);
    if (shiftHoldReset.TakePulse())
        resetCountdownPending = true;
    if (resetTriggered)
    {
        controlState.ResetGranularSettings(controlInputs);
        shift_consumed = true;
        resetConfirmationPending = true;
    }
#endif

    if (!shiftHeld && shift_button_was_pressed)
    {
        if (!shift_consumed)
            controlState.CycleMode(controlInputs);
        shift_consumed = false;
    }
    shift_button_was_pressed = shiftHeld;
    UpdateModeIndicator();

    const bool leftActive = controlState.IsChannelActive(0);
    const bool rightActive = controlState.IsChannelActive(1);
    const bool normalErase = eraseHeld && !fullErase;
    const bool finishCapturedWindow = capture.finishCapturedWindow;
    const auto leftParameters = MakeLooperParameters(0,
                                                      leftActive,
                                                      recordHeld && !captureBlocked,
                                                      normalErase,
                                                      fullErase,
                                                      capture.fromStart,
                                                      finishCapturedWindow);
    const auto rightParameters = MakeLooperParameters(1,
                                                       rightActive,
                                                       recordHeld && !captureBlocked,
                                                       normalErase,
                                                       fullErase,
                                                       capture.fromStart,
                                                       finishCapturedWindow);
#if defined(KARMA_GRANULAR_EXPERIMENT)
    for (std::size_t channel = 0; channel < 2; ++channel)
    {
        const auto& controls = controlState.GetChannel(channel);
        looper.SetGranularDuration(channel, controls.grainDurationMs,
                                   controls.grainDurationVariationPercent,
                                   controls.grainDurationChancePercent);
        const float alignment = controls.grainAlignmentEnabled ? controls.grainAlignmentMs : 0.0f;
        if (controls.positionSpreadUsesLoopFraction)
            looper.SetGranularPositionOptionsLoopFraction(channel,
                controls.positionSpreadLoopFraction, alignment, controls.positionSpreadChancePercent);
        else
            looper.SetGranularPositionOptions(channel, controls.positionSpreadMs, alignment,
                                             controls.positionSpreadChancePercent);
        looper.SetGranularOverlapAndInterpolation(channel, controls.grainOverlap,
                                                  controls.grainInterpolation,
                                                  controls.grainOverlapJitterPercent);
        looper.SetGranularPitchSpread(channel, controls.pitchSpreadSemitones,
                                      controls.pitchSpreadChancePercent);
        looper.SetGranularVolumeAndWindow(channel, controls.grainVolumeSpreadPercent,
                                         controls.grainWindowShape);
        looper.SetGranularFrequencyRange(channel, controls.minFrequencyHz,
                                         controls.maxFrequencyHz);
    }
#endif
    looper.ProcessBlock(input[0],
                        input[1],
                        output[0],
                        output[1],
                        frameCount,
                        leftParameters,
                        rightParameters);
    startupAudioFade.Process(output[0], output[1], frameCount);
    if (looper.TakeClearCompleted())
    {
        workingLoopSamples = 0;
        recordingCapture.Reset();
        looper.StopPlayback();
        loop_end_events = 0;
        clear_loop_led_pulses = true;
    }
    if (finishCapturedWindow)
        recordingCapture.Finish();
    loop_end_events |= looper.TakeLoopEndEvents();
    recording_status = looper.IsRecording();
    erasing_status = looper.IsErasing();
    clearing_status = looper.IsClearing();
}
}

int main(void)
{
    hardware.Init();
    if (hardware.seed.sdram_handle.Init() != SdramHandle::Result::OK
        || !looper.Initialize(loopBufferLeft,
                              loopBufferRight,
                              maxLoopSamples,
                              0,
                              repeatBufferLeft,
                              repeatBufferRight,
                              maxRepeatSamples))
    {
        hardware.SetLed(LED_1, 1.0f, 0.0f, 0.0f);
        hardware.WriteLeds();
        while (1)
            System::Delay(250);
    }
    hardware.SetLed(LED_1, 0.0f, 1.0f, 0.0f);
    hardware.WriteLeds();
#if defined(KARMA_GRANULAR_EXPERIMENT)
    controlState.SetGranularControlsEnabled(true);
    aurora::dsp::GranularConfig granularConfig;
    if (!LoadGranularConfig(granularConfig))
    {
        granularConfig = aurora::dsp::GranularConfig{};
        hardware.SetLed(LED_1, 1.0f, 0.0f, 0.0f);
        hardware.WriteLeds();
        System::Delay(2000);
    }
    if (!looper.InitializeGranular(sampleRate, granularConfig))
    {
        hardware.SetLed(LED_1, 1.0f, 0.0f, 0.0f);
        hardware.WriteLeds();
        while (1)
            System::Delay(250);
    }
    controlState.SetGranularDefaults(granularConfig);
    looper.SetGranularEnabled(true);
#endif
#if !defined(KARMA_GRANULAR_EXPERIMENT)
    if (usbPersistenceEnabled)
        hardware.PrepareMedia();
#endif
    hardware.StartAudio(AudioCallback);

    while (1)
    {
        if (usbPersistenceEnabled)
        {
            usb.Process();
            ServiceLoopStorage();
        }
        UpdateChannelLeds();
        hardware.SetLed(LED_REVERSE,
                        recording_status ? 1.0f : 0.0f,
                        0.0f,
                        0.0f);
        hardware.SetLed(LED_FREEZE,
                        clearing_status ? 1.0f : 0.0f,
                        0.0f,
                        erasing_status || clearing_status ? 1.0f : 0.0f);
        hardware.WriteLeds();
        System::Delay(20);
    }
}
