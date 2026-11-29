#include "aurora.h"
#include "aurora/dsp/KarmaControlState.h"
#include "aurora/dsp/StereoLooper.h"
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
#include "aurora/dsp/ProgressWatchdog.h"
#endif
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
#include "aurora/dsp/CallbackDeadlineProbe.h"
#endif
#include "LoopWavStore.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cerrno>
#include <cstdio>

#ifndef KARMA_AUDIO_BLOCK_SIZE
#define KARMA_AUDIO_BLOCK_SIZE 96
#endif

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
#if defined(KARMA_CPU_LOAD_DIAGNOSTIC)
CpuLoadMeter cpuLoadMeter;
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
constexpr uint32_t coreClockHz = 480000000U;
aurora::dsp::ProgressWatchdog progressWatchdog(coreClockHz / 10U);
#endif
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
constexpr uint32_t deadlineBudgetCycles = 480000000U / 48000U * KARMA_AUDIO_BLOCK_SIZE;
constexpr uint32_t deadlineBlocks = (2U * 48000U + KARMA_AUDIO_BLOCK_SIZE - 1U)
                                  / KARMA_AUDIO_BLOCK_SIZE;
aurora::dsp::CallbackDeadlineProbe deadlineProbe(deadlineBudgetCycles, deadlineBlocks);
#endif
// USB loop persistence is parked for later experimentation; keep all USB
// storage access disabled in the normal firmware.
constexpr bool usbPersistenceEnabled = false;
constexpr bool usbErrorLoggingEnabled = false;
constexpr std::size_t sampleRate = 48000;
#if defined(KARMA_SHORT_LOOP_DIAGNOSTIC)
constexpr std::size_t maxLoopSamples = sampleRate / 2;
#else
constexpr std::size_t maxLoopSamples = 40U * sampleRate;
#endif
#if defined(KARMA_BUNGEE_INTERNAL_SCRATCH)
#define BUNGEE_SCRATCH_SECTION __attribute__((section(".bungee_input"), aligned(32)))
#else
#define BUNGEE_SCRATCH_SECTION DSY_SDRAM_BSS
#endif
float bungeeInputScratchLeft[
    aurora::dsp::BungeeVoice::MaxInputFramesAt48k] BUNGEE_SCRATCH_SECTION;
float bungeeInputScratchRight[
    aurora::dsp::BungeeVoice::MaxInputFramesAt48k] BUNGEE_SCRATCH_SECTION;
#undef BUNGEE_SCRATCH_SECTION
std::size_t workingLoopSamples = 0;
#if defined(KARMA_INTERNAL_LOOP_DIAGNOSTIC)
#define LOOP_BUFFER_SECTION __attribute__((section(".bungee_input"), aligned(32)))
#else
#define LOOP_BUFFER_SECTION DSY_SDRAM_BSS
#endif
float loopBufferLeft[maxLoopSamples] LOOP_BUFFER_SECTION;
float loopBufferRight[maxLoopSamples] LOOP_BUFFER_SECTION;
#undef LOOP_BUFFER_SECTION
aurora::dsp::StereoLooper looper;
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
bool shift_record_was_active = false;
uint32_t shift_record_samples = 0;
bool empty_buffer_record_was_active = false;
uint32_t empty_buffer_record_samples = 0;
bool captured_window_pending = false;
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

struct ErrorLogEntry
{
    uint32_t uptimeMs = 0;
    int32_t code = 0;
    char source[20]{};
    char operation[40]{};
};

constexpr std::size_t errorLogQueueCapacity = 8;
ErrorLogEntry errorLogQueue[errorLogQueueCapacity]{};
std::size_t errorLogRead = 0;
std::size_t errorLogWrite = 0;
std::size_t errorLogCount = 0;
uint32_t errorLogDropped = 0;
uint32_t errorLogRetryAt = 0;
bool usbHostInitialized = false;
bool usbMassStorageActive = false;
bool errorLogFilePrepared = false;
FRESULT errorLogLastFatFsResult = FR_OK;
constexpr std::size_t sdramHeapCapacity = 8U * 1024U * 1024U;
#if defined(KARMA_HIGH_SDRAM_LOOP_DIAGNOSTIC)
constexpr std::size_t sdramLoopDiagnosticPadding =
    (40U * sampleRate - sampleRate / 2) * sizeof(float);
#else
constexpr std::size_t sdramLoopDiagnosticPadding = 0;
#endif
uint8_t sdramHeap[sdramHeapCapacity + sdramLoopDiagnosticPadding] DSY_SDRAM_BSS;
uintptr_t sdramHeapCurrent = 0;
bool sdramHeapEnabled = false;

void EnableSdramHeap()
{
    sdramHeapCurrent = reinterpret_cast<uintptr_t>(sdramHeap);
    sdramHeapEnabled = true;
}

bool PrepareErrorLogFile();
void FlushErrorLog();
void ProcessUsbHost();
void UpdateUsbDiagnosticLed();

using ControlState = aurora::dsp::KarmaControlState;
using LooperParameters = aurora::dsp::StereoLooper::ChannelParameters;
#if defined(KARMA_BUNGEE_KNOB_MAPPING)
constexpr bool bungeeKnobMappingEnabled = true;
#else
constexpr bool bungeeKnobMappingEnabled = false;
#endif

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
    parameters.regionLength = fullLength
                            ? 1.0f
                            : static_cast<float>(workingLoopSamples)
                                  / static_cast<float>(maxLoopSamples);
    if constexpr (bungeeKnobMappingEnabled)
    {
        parameters.speed = fullLength
                         ? 1.0f
                         : controlState.GetBlurSpeedMode()
                                   == ControlState::BlurSpeedMode::Quantized
                             ? ControlState::MapQuantizedBlurSpeed(
                                   controls.controls[ControlState::Blur])
                             : ControlState::MapBlurSpeed(
                                   controls.controls[ControlState::Blur]);
        parameters.pitch = ControlState::MapPitchRatio(
            controls.controls[ControlState::Reflect]);
    }
    else
    {
        parameters.speed = 1.0f;
        parameters.pitch = 1.0f;
    }
    parameters.inputLevel = ClampControl(
        controls.controls[ControlState::Mix]);
    parameters.loopLevel = ClampControl(
        controls.controls[ControlState::Atmosphere]);
    // In LR mode these controls are offsets from each channel's saved level,
    // and CV can contribute to the mapped value. The physical knob stops must
    // still provide an unambiguous input/loop mute in every side mode.
    constexpr float levelMuteThreshold = 0.02f;
    if (hardware.GetKnobValue(KNOB_MIX) <= levelMuteThreshold)
        parameters.inputLevel = 0.0f;
    if (hardware.GetKnobValue(KNOB_ATMOSPHERE) <= levelMuteThreshold)
        parameters.loopLevel = 0.0f;
    // Degrade and Drop Out remain bypassed. Mix and Atmosphere set the
    // independent input and loop return levels.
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

void QueueErrorLog(const char* source, const char* operation, int32_t code)
{
    if (errorLogCount == errorLogQueueCapacity)
    {
        ++errorLogDropped;
        return;
    }

    auto& entry = errorLogQueue[errorLogWrite];
    entry.uptimeMs = HAL_GetTick();
    entry.code = code;
    std::snprintf(entry.source, sizeof(entry.source), "%s", source);
    std::snprintf(entry.operation, sizeof(entry.operation), "%s", operation);
    errorLogWrite = (errorLogWrite + 1) % errorLogQueueCapacity;
    ++errorLogCount;
}

bool AppendErrorLogEntry(const ErrorLogEntry& entry)
{
    char path[48]{};
    std::snprintf(path, sizeof(path), "%sKARMA-ERRORS.LOG",
                  fatfs_interface.GetUSBPath());
    FIL file;
    errorLogLastFatFsResult = f_open(&file, path, FA_WRITE | FA_OPEN_APPEND);
    if (errorLogLastFatFsResult != FR_OK)
        return false;

    char line[128]{};
    const int lineLength = std::snprintf(
        line,
        sizeof(line),
        "%lu ms ERROR source=%s operation=%s code=%ld\r\n",
        static_cast<unsigned long>(entry.uptimeMs),
        entry.source,
        entry.operation,
        static_cast<long>(entry.code));
    UINT bytesWritten = 0;
    bool written = lineLength > 0
                && static_cast<std::size_t>(lineLength) < sizeof(line);
    if (written)
    {
        errorLogLastFatFsResult = f_write(&file,
                                          line,
                                          static_cast<UINT>(lineLength),
                                          &bytesWritten);
        written = errorLogLastFatFsResult == FR_OK
               && bytesWritten == static_cast<UINT>(lineLength);
    }
    if (written)
    {
        errorLogLastFatFsResult = f_sync(&file);
        written = errorLogLastFatFsResult == FR_OK;
    }
    const FRESULT closeResult = f_close(&file);
    if (closeResult != FR_OK)
        errorLogLastFatFsResult = closeResult;
    return written && closeResult == FR_OK;
}

bool AppendBootLogEntry(const char* stage)
{
    if (!usbHostInitialized || !usbMassStorageActive || !usb.GetReady())
        return false;
    if (!errorLogFilePrepared)
    {
        if (!PrepareErrorLogFile())
            return false;
        errorLogFilePrepared = true;
    }

    char path[48]{};
    std::snprintf(path, sizeof(path), "%sKARMA-ERRORS.LOG",
                  fatfs_interface.GetUSBPath());
    FIL file;
    errorLogLastFatFsResult = f_open(&file, path, FA_WRITE | FA_OPEN_APPEND);
    if (errorLogLastFatFsResult != FR_OK)
        return false;

    char line[96]{};
    const int lineLength = std::snprintf(
        line, sizeof(line), "%lu ms BOOT stage=%s\r\n",
        static_cast<unsigned long>(HAL_GetTick()), stage);
    UINT bytesWritten = 0;
    bool written = lineLength > 0
                && static_cast<std::size_t>(lineLength) < sizeof(line);
    if (written)
    {
        errorLogLastFatFsResult = f_write(&file,
                                          line,
                                          static_cast<UINT>(lineLength),
                                          &bytesWritten);
        written = errorLogLastFatFsResult == FR_OK
               && bytesWritten == static_cast<UINT>(lineLength);
    }
    if (written)
    {
        errorLogLastFatFsResult = f_sync(&file);
        written = errorLogLastFatFsResult == FR_OK;
    }
    const FRESULT closeResult = f_close(&file);
    if (closeResult != FR_OK)
        errorLogLastFatFsResult = closeResult;
    return written && closeResult == FR_OK;
}

void WaitForUsbLogReady(uint32_t timeoutMs)
{
    const uint32_t started = HAL_GetTick();
    while ((!usbMassStorageActive || !usb.GetReady())
           && HAL_GetTick() - started < timeoutMs)
    {
        ProcessUsbHost();
        System::Delay(10);
    }
    if (usbMassStorageActive && usb.GetReady())
    {
        AppendBootLogEntry("usb-ready");
        FlushErrorLog();
    }
    UpdateUsbDiagnosticLed();
}

bool PrepareErrorLogFile()
{
    char path[48]{};
    std::snprintf(path, sizeof(path), "%sKARMA-ERRORS.LOG",
                  fatfs_interface.GetUSBPath());
    FIL file;
    errorLogLastFatFsResult = f_open(&file, path, FA_WRITE | FA_OPEN_ALWAYS);
    if (errorLogLastFatFsResult != FR_OK)
        return false;
    errorLogLastFatFsResult = f_close(&file);
    return errorLogLastFatFsResult == FR_OK;
}

void UpdateUsbDiagnosticLed()
{
    if (!usbMassStorageActive)
        hardware.SetLed(LED_4, 1.0f, 0.0f, 0.0f);
    else if (!usb.GetReady())
        hardware.SetLed(LED_4, 1.0f, 0.35f, 0.0f);
    else if (errorLogFilePrepared)
        hardware.SetLed(LED_4, 0.0f, 1.0f, 0.0f);
    else if (errorLogLastFatFsResult == FR_NO_FILESYSTEM)
        hardware.SetLed(LED_4, 1.0f, 0.0f, 1.0f);
    else if (errorLogLastFatFsResult == FR_DISK_ERR)
        hardware.SetLed(LED_4, 1.0f, 0.4f, 0.0f);
    else if (errorLogLastFatFsResult == FR_INVALID_NAME)
        hardware.SetLed(LED_4, 1.0f, 1.0f, 1.0f);
    else if (errorLogLastFatFsResult != FR_OK)
        hardware.SetLed(LED_4, 1.0f, 1.0f, 1.0f);
    else
        hardware.SetLed(LED_4, 0.0f, 0.0f, 1.0f);
    hardware.WriteLeds();
}

void FlushErrorLog()
{
    if (!usbErrorLoggingEnabled || !usbHostInitialized
        || !usbMassStorageActive || !usb.GetReady())
        return;

    const uint32_t now = HAL_GetTick();
    if (now < errorLogRetryAt)
        return;
    if (!errorLogFilePrepared)
    {
        if (!PrepareErrorLogFile())
        {
            errorLogRetryAt = HAL_GetTick() + 1000;
            return;
        }
        errorLogFilePrepared = true;
    }
    if (errorLogCount == 0 && errorLogDropped == 0)
        return;

    if (errorLogCount > 0
        && AppendErrorLogEntry(errorLogQueue[errorLogRead]))
    {
        errorLogRead = (errorLogRead + 1) % errorLogQueueCapacity;
        --errorLogCount;
        errorLogRetryAt = 0;
    }
    else if (errorLogCount == 0 && errorLogDropped > 0)
    {
        ErrorLogEntry dropped{};
        dropped.uptimeMs = now;
        dropped.code = static_cast<int32_t>(errorLogDropped);
        std::snprintf(dropped.source, sizeof(dropped.source), "firmware");
        std::snprintf(dropped.operation,
                      sizeof(dropped.operation),
                      "error-log-queue-overflow");
        if (AppendErrorLogEntry(dropped))
        {
            errorLogDropped = 0;
            errorLogRetryAt = 0;
        }
        else
            errorLogRetryAt = now + 1000;
    }
    else
        errorLogRetryAt = now + 1000;
}

void OnUsbHostError(void*)
{
    QueueErrorLog("usb-host", "host-error-callback", 0);
}

void OnUsbHostConnect(void*)
{
    usbMassStorageActive = false;
    errorLogFilePrepared = false;
}

void OnUsbHostClassActive(void*)
{
    usbMassStorageActive = true;
}

void OnUsbHostDisconnect(void*)
{
    usbMassStorageActive = false;
    errorLogFilePrepared = false;
}

void InitializeUsbHost()
{
    if (usbHostInitialized || !(usbErrorLoggingEnabled || usbPersistenceEnabled))
        return;
    hardware.PrepareMedia(OnUsbHostConnect,
                          OnUsbHostDisconnect,
                          OnUsbHostClassActive,
                          OnUsbHostError);
    usbHostInitialized = true;
}

void ProcessUsbHost()
{
    if (!usbHostInitialized)
        return;
    static USBHostHandle::Result previousError = USBHostHandle::Result::OK;
    const auto result = usb.Process();
    if (result != USBHostHandle::Result::OK
        && result != USBHostHandle::Result::BUSY)
    {
        if (result != previousError)
            QueueErrorLog("usb-host",
                          "process",
                          static_cast<int32_t>(result));
        previousError = result;
    }
    else if (result == USBHostHandle::Result::OK)
        previousError = USBHostHandle::Result::OK;
}

void AppendStorageLog(const char* action,
                      LoopWavStore::Result result,
                      const char* operation,
                      FRESULT fatFsResult)
{
    char logPath[32]{};
    std::snprintf(logPath,
                  sizeof(logPath),
                  "%sKARMA.LOG",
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

void FatalStartupError(const char* operation, int32_t code)
{
    QueueErrorLog("startup", operation, code);
    hardware.SetLed(LED_1, 1.0f, 0.0f, 0.0f);
    hardware.WriteLeds();
    while (1)
    {
        if (usbErrorLoggingEnabled || usbPersistenceEnabled)
        {
            InitializeUsbHost();
            ProcessUsbHost();
            FlushErrorLog();
        }
        System::Delay(20);
    }
}

void UpdateLooperInitializationLed(
    void*,
    aurora::dsp::StereoLooper::InitializationStage stage)
{
    switch (stage)
    {
        case aurora::dsp::StereoLooper::InitializationStage::LeftVoiceBegin:
            hardware.SetLed(LED_1, 0.0f, 0.0f, 1.0f);
            break;
        case aurora::dsp::StereoLooper::InitializationStage::LeftVoiceReady:
            hardware.SetLed(LED_1, 0.0f, 1.0f, 1.0f);
            break;
        case aurora::dsp::StereoLooper::InitializationStage::RightVoiceBegin:
            hardware.SetLed(LED_1, 1.0f, 1.0f, 0.0f);
            break;
        case aurora::dsp::StereoLooper::InitializationStage::RightVoiceReady:
            hardware.SetLed(LED_1, 1.0f, 0.0f, 1.0f);
            break;
        case aurora::dsp::StereoLooper::InitializationStage::BufferClearBegin:
            hardware.SetLed(LED_1, 1.0f, 0.5f, 0.0f);
            break;
        case aurora::dsp::StereoLooper::InitializationStage::BufferClearComplete:
            hardware.SetLed(LED_1, 1.0f, 1.0f, 1.0f);
            break;
    }
    hardware.WriteLeds();
}

bool QuiesceAudioForStorage()
{
    storage_io_busy = true;
    const uint32_t start = HAL_GetTick();
    while (!storage_audio_quiesced)
    {
        ProcessUsbHost();
        if (HAL_GetTick() - start > 1000)
        {
            QueueErrorLog("storage", "audio-quiesce-timeout", 0);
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
            QueueErrorLog("loop-file", "set-loaded-loop-region", 0);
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
        QueueErrorLog("loop-file",
                      loopWavStore.LastErrorOperation(),
                      result == LoopWavStore::Result::IoError
                          ? static_cast<int32_t>(loopWavStore.LastFatFsResult())
                          : -static_cast<int32_t>(result));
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
    const bool ready = usbMassStorageActive && usb.GetReady();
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
                      "%sLOOP.WAV",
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
    if (result != LoopWavStore::Result::Ok)
        QueueErrorLog("loop-file",
                      loopWavStore.LastErrorOperation(),
                      static_cast<int32_t>(loopWavStore.LastFatFsResult()));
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
    hardware.SetLed(LED_1, 0.0f, leftSelected ? 1.0f : 0.0f, 0.0f);
    hardware.SetLed(LED_2, 0.0f, leftLoopRestart ? 1.0f : 0.0f, 0.0f);
    hardware.SetLed(LED_3, 0.0f, 0.0f, rightLoopRestart ? 1.0f : 0.0f);
    hardware.SetLed(LED_4, 0.0f, 0.0f, rightSelected ? 1.0f : 0.0f);
}
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
    && defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
void SetProfileLed(Leds led, uint64_t cycles, uint64_t budget)
{
    const unsigned band = aurora::dsp::CallbackLoadBand(cycles, budget);
    hardware.SetLed(led,
                    band >= 2 ? 1.0f : 0.0f,
                    band == 1 || band == 2 ? 1.0f : 0.0f,
                    band == 4 ? 1.0f : 0.0f);
}
#endif
void AudioCallback(AudioHandle::InputBuffer input,
                   AudioHandle::OutputBuffer output,
                   size_t frameCount)
{
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
    const uint32_t callbackStartCycles = DWT->CYCCNT;
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
    progressWatchdog.CallbackStarted(DWT->CYCCNT);
#endif
#if defined(KARMA_CPU_LOAD_DIAGNOSTIC)
    cpuLoadMeter.OnBlockStart();
#endif
    if (storage_io_busy)
    {
        storage_audio_quiesced = true;
        for (size_t frame = 0; frame < frameCount; ++frame)
        {
            output[0][frame] = input[0][frame];
            output[1][frame] = input[1][frame];
        }
#if defined(KARMA_CPU_LOAD_DIAGNOSTIC)
        cpuLoadMeter.OnBlockEnd();
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
        progressWatchdog.CallbackCompleted(DWT->CYCCNT);
#endif
        return;
    }
    storage_audio_quiesced = false;
    hardware.ProcessAllControls();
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

    const bool recordHeld = hardware.GetButton(SW_REVERSE).Pressed()
                         || hardware.GetGateState(GATE_REVERSE);
    const bool eraseHeld = hardware.GetButton(SW_FREEZE).Pressed()
                        || hardware.GetGateState(GATE_FREEZE);
    const bool fullErase = shiftHeld && hardware.GetButton(SW_FREEZE).Pressed();
    const bool shiftRecordActive = shiftHeld && recordHeld;
    const bool emptyBufferRecordActive = workingLoopSamples == 0 && recordHeld;
    const bool wasEmptyBufferRecord = empty_buffer_record_was_active;
    if (emptyBufferRecordActive != empty_buffer_record_was_active)
    {
        if (emptyBufferRecordActive)
            empty_buffer_record_samples = 0;
        else
        {
            workingLoopSamples = empty_buffer_record_samples > 0
                               ? empty_buffer_record_samples
                               : 1;
            captured_window_pending = true;
        }
        empty_buffer_record_was_active = emptyBufferRecordActive;
    }
    if (emptyBufferRecordActive)
    {
        const uint32_t remaining =
            static_cast<uint32_t>(maxLoopSamples) - empty_buffer_record_samples;
        empty_buffer_record_samples += static_cast<uint32_t>(frameCount) < remaining
                                     ? static_cast<uint32_t>(frameCount)
                                     : remaining;
    }
    if (shiftRecordActive != shift_record_was_active)
    {
        if (shiftRecordActive)
            shift_record_samples = 0;
        else if (shift_record_was_active && !wasEmptyBufferRecord)
        {
            workingLoopSamples = shift_record_samples > 0
                               ? shift_record_samples
                               : 1;
            captured_window_pending = true;
        }
        shift_record_was_active = shiftRecordActive;
    }
    if (shiftRecordActive)
    {
        shift_consumed = true;
        const uint32_t remaining = static_cast<uint32_t>(maxLoopSamples) - shift_record_samples;
        shift_record_samples += static_cast<uint32_t>(frameCount) < remaining
                             ? static_cast<uint32_t>(frameCount)
                             : remaining;
    }
    controlState.Update(controlInputs,
                        shiftHeld,
                        hardware.GetKnobValue(KNOB_BLUR));
    if (controlState.ShiftActionTriggeredThisUpdate()
        || shiftRecordActive
        || fullErase)
        shift_consumed = true;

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
    const bool finishCapturedWindow = captured_window_pending && !recordHeld;
    auto leftParameters = MakeLooperParameters(0,
                                                      leftActive,
                                                      recordHeld,
                                                      normalErase,
                                                      fullErase,
                                                      shiftRecordActive
                                                          || emptyBufferRecordActive,
                                                      finishCapturedWindow);
    auto rightParameters = MakeLooperParameters(1,
                                                       rightActive,
                                                       recordHeld,
                                                       normalErase,
                                                       fullErase,
                                                       shiftRecordActive
                                                           || emptyBufferRecordActive,
                                                       finishCapturedWindow);
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
    const bool measureCallback = !deadlineProbe.Finished() && !recordHeld
                             && !fullErase && workingLoopSamples > 0
                             && (leftParameters.loopLevel > 0.02f
                                 || rightParameters.loopLevel > 0.02f);
    if (measureCallback)
    {
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
        if (!deadlineProbe.Started())
            looper.ResetMeasuredStageCycles();
#endif
        deadlineProbe.Start(callbackStartCycles);
    }
    else
        deadlineProbe.Pause();
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
    looper.SetStageMeasurementEnabled(measureCallback);
#endif
    if (deadlineProbe.Finished())
    {
        leftParameters.loopLevel = 0.0f;
        rightParameters.loopLevel = 0.0f;
    }
#endif
    looper.ProcessBlock(input[0],
                        input[1],
                        output[0],
                        output[1],
                        frameCount,
                        leftParameters,
                        rightParameters);
    if (looper.TakeClearCompleted())
    {
        workingLoopSamples = 0;
        looper.StopPlayback();
        loop_end_events = 0;
        clear_loop_led_pulses = true;
    }
    if (finishCapturedWindow)
        captured_window_pending = false;
    loop_end_events |= looper.TakeLoopEndEvents();
    recording_status = looper.IsRecording();
    erasing_status = looper.IsErasing();
    clearing_status = looper.IsClearing();
#if defined(KARMA_CPU_LOAD_DIAGNOSTIC)
    cpuLoadMeter.OnBlockEnd();
#endif
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
    if (measureCallback)
        deadlineProbe.Complete(DWT->CYCCNT);
#endif
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
    progressWatchdog.CallbackCompleted(DWT->CYCCNT);
#endif
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
    SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
#endif
}
}

extern "C" void* _sbrk(std::ptrdiff_t increment)
{
    if (!sdramHeapEnabled)
    {
        errno = ENOMEM;
        return reinterpret_cast<void*>(-1);
    }

    const uintptr_t start = reinterpret_cast<uintptr_t>(sdramHeap);
    const uintptr_t limit = start + sdramHeapCapacity;
    const uintptr_t previous = sdramHeapCurrent;
    if (increment >= 0)
    {
        const uintptr_t amount = static_cast<uintptr_t>(increment);
        if (amount > limit - sdramHeapCurrent)
        {
            errno = ENOMEM;
            return reinterpret_cast<void*>(-1);
        }
        sdramHeapCurrent += amount;
    }
    else
    {
        const uintptr_t amount = static_cast<uintptr_t>(-increment);
        if (amount > sdramHeapCurrent - start)
        {
            errno = ENOMEM;
            return reinterpret_cast<void*>(-1);
        }
        sdramHeapCurrent -= amount;
    }
    return reinterpret_cast<void*>(previous);
}

int main(void)
{
    hardware.Init();
    hardware.SetAudioBlockSize(KARMA_AUDIO_BLOCK_SIZE);
    if (hardware.AudioBlockSize() != KARMA_AUDIO_BLOCK_SIZE)
        FatalStartupError("audio-block-size",
                          static_cast<int32_t>(hardware.AudioBlockSize()));
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
    NVIC_SetPriority(PendSV_IRQn, 0x0F);
#endif
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC) \
    || defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
    CoreDebug->DEMCR =
        CoreDebug->DEMCR | CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL = DWT->CTRL | DWT_CTRL_CYCCNTENA_Msk;
#endif
    hardware.SetLed(LED_1, 0.0f, 0.0f, 1.0f);
    hardware.WriteLeds();

    const auto sdramResult = hardware.seed.sdram_handle.Init();
    if (sdramResult != SdramHandle::Result::OK)
        FatalStartupError("sdram-init", static_cast<int32_t>(sdramResult));
    EnableSdramHeap();
    hardware.SetLed(LED_1, 1.0f, 0.5f, 0.0f);
    hardware.WriteLeds();
    hardware.SetLed(LED_1, 0.0f, 1.0f, 1.0f);
    hardware.WriteLeds();
    AppendBootLogEntry("sdram-ready");
    AppendBootLogEntry("looper-init-begin");
    if (!looper.Initialize(loopBufferLeft,
                           loopBufferRight,
                           maxLoopSamples,
                           0,
                           nullptr,
                           nullptr,
                           0,
                           bungeeInputScratchLeft,
                           bungeeInputScratchRight,
                           aurora::dsp::BungeeVoice::MaxInputFramesAt48k,
                           UpdateLooperInitializationLed,
                           nullptr))
        FatalStartupError("looper-bungee-init", 0);
    AppendBootLogEntry("looper-init-complete");

    hardware.SetLed(LED_1, 1.0f, 0.0f, 1.0f);
    hardware.WriteLeds();
#if defined(KARMA_CPU_LOAD_DIAGNOSTIC)
    cpuLoadMeter.Init(static_cast<float>(sampleRate),
                      static_cast<int>(hardware.AudioBlockSize()));
#endif
    hardware.StartAudio(AudioCallback);

    hardware.SetLed(LED_1, 0.0f, 1.0f, 0.0f);
    hardware.WriteLeds();

    while (1)
    {
#if defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
        const uint32_t interruptState = __get_PRIMASK();
        __disable_irq();
        progressWatchdog.MainProgress(DWT->CYCCNT);
        __set_PRIMASK(interruptState);
#endif
        if (usbErrorLoggingEnabled || usbPersistenceEnabled)
        {
            InitializeUsbHost();
            ProcessUsbHost();
        }
        if (usbErrorLoggingEnabled)
            FlushErrorLog();
        if (usbPersistenceEnabled)
        {
            ServiceLoopStorage();
        }
#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        static uint32_t lastUiUpdate = 0;
        const uint32_t uiNow = HAL_GetTick();
        if (uiNow - lastUiUpdate < 20)
        {
            System::Delay(1);
            continue;
        }
        lastUiUpdate = uiNow;
#endif
        UpdateChannelLeds();
        hardware.SetLed(LED_REVERSE,
                        recording_status ? 1.0f : 0.0f,
                        0.0f,
                        0.0f);
        hardware.SetLed(LED_FREEZE,
                        clearing_status ? 1.0f : 0.0f,
                        0.0f,
                        erasing_status || clearing_status ? 1.0f : 0.0f);
#if defined(KARMA_CPU_LOAD_DIAGNOSTIC)
#if !defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC) \
    && !defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC) \
    && !defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        const float averageCpuLoad = cpuLoadMeter.GetAvgCpuLoad();
        const float maximumCpuLoad = cpuLoadMeter.GetMaxCpuLoad();
        const bool highAverageCpuLoad =
            std::isfinite(averageCpuLoad) && averageCpuLoad >= 0.8f;
#endif
#if defined(KARMA_CALLBACK_DEADLINE_DIAGNOSTIC)
        const bool finished = deadlineProbe.Finished();
        hardware.SetLed(LED_1, 0.0f, finished ? 1.0f : 0.0f, 0.0f);
#if defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
        const uint64_t total = finished ? deadlineProbe.TotalCycles() : 0;
        const uint64_t budget = finished ? deadlineProbe.TotalBudgetCycles() : 0;
        const uint64_t analysisCycles = finished ? looper.MeasuredAnalysisCycles() : 0;
        const uint64_t synthesisCycles = finished ? looper.MeasuredSynthesisCycles() : 0;
        const uint64_t measured = analysisCycles + synthesisCycles;
        SetProfileLed(LED_2, analysisCycles, budget);
        SetProfileLed(LED_3, synthesisCycles, budget);
        SetProfileLed(LED_4, total > measured ? total - measured : 0, budget);
#else
        hardware.SetLed(LED_2, finished && deadlineProbe.OverBudget() ? 1.0f : 0.0f, 0.0f, 0.0f);
        hardware.SetLed(LED_3, finished && deadlineProbe.LongGap() ? 1.0f : 0.0f,
                        finished && deadlineProbe.LongGap() ? 0.35f : 0.0f, 0.0f);
        hardware.SetLed(LED_4, finished && deadlineProbe.HighAverage() ? 1.0f : 0.0f,
                        finished && deadlineProbe.HighAverage() ? 0.35f : 0.0f, 0.0f);
#endif
#elif defined(KARMA_BUNGEE_STALL_DIAGNOSTIC)
        constexpr uint32_t blockBudgetCycles =
            coreClockHz / sampleRate * KARMA_AUDIO_BLOCK_SIZE;
        constexpr uint32_t stageWarningCycles = blockBudgetCycles / 4U;
        const float maximumCpuLoad = cpuLoadMeter.GetMaxCpuLoad();
        hardware.SetLed(LED_1, progressWatchdog.CallbackStalled() ? 1.0f : 0.0f,
                        0.0f, 0.0f);
        hardware.SetLed(LED_2, std::isfinite(maximumCpuLoad)
                                   && maximumCpuLoad >= 1.0f ? 1.0f : 0.0f,
                        0.0f, 0.0f);
        hardware.SetLed(LED_3,
                        looper.MaxBungeeInputCycles() >= stageWarningCycles ? 1.0f : 0.0f,
                        looper.MaxBungeeAnalysisSynthesisCycles() >= stageWarningCycles ? 1.0f : 0.0f,
                        looper.MaxBungeeResetCycles() >= stageWarningCycles ? 1.0f : 0.0f);
        hardware.SetLed(LED_4, progressWatchdog.MainStalled() ? 1.0f : 0.0f,
                        0.0f, 0.0f);
#elif defined(KARMA_BUNGEE_STAGE_TIMING_DIAGNOSTIC)
        constexpr uint64_t coreClockHz = 480000000ULL;
        const uint64_t blockBudgetCycles =
            coreClockHz * hardware.AudioBlockSize() / sampleRate;
        const uint64_t stageWarningCycles = blockBudgetCycles * 8 / 10;
        hardware.SetLed(LED_2,
                        looper.MaxBungeeResetCycles() >= stageWarningCycles
                            ? 1.0f : 0.0f,
                        0.0f,
                        0.0f);
        const bool expensiveGrain =
            looper.MaxBungeeGrainCycles() >= stageWarningCycles;
        hardware.SetLed(LED_3,
                        expensiveGrain ? 1.0f : 0.0f,
                        expensiveGrain ? 0.35f : 0.0f,
                        0.0f);
#elif defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        const bool asyncUnderrun = looper.BungeeAsyncUnderruns() > 0;
        const bool highAverageCpuLoad =
            std::isfinite(cpuLoadMeter.GetAvgCpuLoad())
            && cpuLoadMeter.GetAvgCpuLoad() >= 0.8f;
        hardware.SetLed(LED_2, asyncUnderrun ? 1.0f : 0.0f, 0.0f, 0.0f);
        hardware.SetLed(LED_3,
                        highAverageCpuLoad ? 1.0f : 0.0f,
                        highAverageCpuLoad ? 0.35f : 0.0f,
                        0.0f);
#else
        hardware.SetLed(LED_2,
                        std::isfinite(maximumCpuLoad)
                            && maximumCpuLoad >= 1.0f ? 1.0f : 0.0f,
                        0.0f,
                        0.0f);
        hardware.SetLed(LED_3,
                        highAverageCpuLoad ? 1.0f : 0.0f,
                        highAverageCpuLoad ? 0.35f : 0.0f,
                        0.0f);
#endif
#endif
        hardware.WriteLeds();
#if !defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
        System::Delay(20);
#endif
    }

}

#if defined(KARMA_BUNGEE_ASYNC_DIAGNOSTIC)
extern "C" void PendSV_Handler(void)
{
    looper.ProcessBungeeBackground();
}
#endif
