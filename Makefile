JUCE_SOURCE_DIR ?= ../lib/JUCE-9.0.4-osx
AURORA_SDK_DIR ?= lib/Aurora-SDK
GCC_PATH ?= /Library/DaisyToolchain/0.1.2/arm/bin
BUILD_DIR ?= build
CONFIG ?= Release

.PHONY: all vst aurora libdaisy test test-speed-controls test-native-record-controls test-native-stft test-native-vocoder test-native-transients test-native-stereo test-native-passes test-deadline-probe test-progress-watchdog clean

all: aurora

CPU_LOAD_DIAGNOSTIC ?= 0
AUDIO_BLOCK_SIZE ?= 256
CALLBACK_DEADLINE_DIAGNOSTIC ?= 0
NATIVE_TRANSIENT_RESET ?= 0
NATIVE_TRANSIENT_ADAPTIVE ?= 0
NATIVE_PIN_UNITY ?= 0
NATIVE_MAX_FFT ?= 1024

vst:
	cmake -S . -B "$(BUILD_DIR)/vst" -DJUCE_SOURCE_DIR="$(abspath $(JUCE_SOURCE_DIR))"
	cmake --build "$(BUILD_DIR)/vst" --config "$(CONFIG)" --target KarmaTestBed_VST3

libdaisy:
	@test -f "$(AURORA_SDK_DIR)/include/aurora.h" || { echo "Aurora SDK not found. Set AURORA_SDK_DIR to its checkout."; exit 1; }
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/libDaisy" GCC_PATH="$(GCC_PATH)"
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/DaisySP" GCC_PATH="$(GCC_PATH)"

aurora: libdaisy
	$(MAKE) -C firmware AURORA_SDK_DIR="$(abspath $(AURORA_SDK_DIR))" GCC_PATH="$(GCC_PATH)" BUILD_DIR="$(BUILD_DIR)" NATIVE_TRANSIENT_RESET="$(NATIVE_TRANSIENT_RESET)" NATIVE_TRANSIENT_ADAPTIVE="$(NATIVE_TRANSIENT_ADAPTIVE)" NATIVE_PIN_UNITY="$(NATIVE_PIN_UNITY)" NATIVE_MAX_FFT="$(NATIVE_MAX_FFT)" CPU_LOAD_DIAGNOSTIC="$(CPU_LOAD_DIAGNOSTIC)" CALLBACK_DEADLINE_DIAGNOSTIC="$(CALLBACK_DEADLINE_DIAGNOSTIC)" AUDIO_BLOCK_SIZE="$(AUDIO_BLOCK_SIZE)"

CMSIS_ROOT = $(AURORA_SDK_DIR)/libs/libDaisy/Drivers/CMSIS
CMSIS_DSP = $(CMSIS_ROOT)/DSP
NATIVE_STFT_CFLAGS = -O2 -DARM_MATH_CM0 -Ishared/include -isystem $(CMSIS_ROOT)/Include -isystem $(CMSIS_DSP)/Include
NATIVE_CXXFLAGS = -std=c++20 -O2 -Wall -Wextra -Werror -Ishared/include
NATIVE_OBJS = "$(BUILD_DIR)/tests/native-stft/cfft.o" "$(BUILD_DIR)/tests/native-stft/radix8.o" "$(BUILD_DIR)/tests/native-stft/rfft.o" "$(BUILD_DIR)/tests/native-stft/tables.o" "$(BUILD_DIR)/tests/native-stft/bitreverse.o" "$(BUILD_DIR)/tests/native-stft/backend.o"

test-speed-controls:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CXX) $(NATIVE_CXXFLAGS) tests/SpeedControlTests.cpp -o "$(BUILD_DIR)/tests/speed-controls"
	"$(BUILD_DIR)/tests/speed-controls"

test-native-stft:
	mkdir -p "$(BUILD_DIR)/tests/native-stft"
	$(CC) $(NATIVE_STFT_CFLAGS) -c "$(CMSIS_DSP)/Source/TransformFunctions/arm_cfft_f32.c" -o "$(BUILD_DIR)/tests/native-stft/cfft.o"
	$(CC) $(NATIVE_STFT_CFLAGS) -c "$(CMSIS_DSP)/Source/TransformFunctions/arm_cfft_radix8_f32.c" -o "$(BUILD_DIR)/tests/native-stft/radix8.o"
	$(CC) $(NATIVE_STFT_CFLAGS) -c "$(CMSIS_DSP)/Source/TransformFunctions/arm_rfft_fast_f32.c" -o "$(BUILD_DIR)/tests/native-stft/rfft.o"
	$(CC) $(NATIVE_STFT_CFLAGS) -c "$(CMSIS_DSP)/Source/CommonTables/arm_common_tables.c" -o "$(BUILD_DIR)/tests/native-stft/tables.o"
	$(CC) $(NATIVE_STFT_CFLAGS) -c shared/src/CmsisBitReverse.c -o "$(BUILD_DIR)/tests/native-stft/bitreverse.o"
	$(CC) $(NATIVE_STFT_CFLAGS) -c shared/src/CmsisFft.c -o "$(BUILD_DIR)/tests/native-stft/backend.o"
	$(CXX) $(NATIVE_CXXFLAGS) tests/NativeStftTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/tests"
	"$(BUILD_DIR)/tests/native-stft/tests"

test-native-vocoder: test-native-stft
	$(CXX) $(NATIVE_CXXFLAGS) tests/NativeVocoderVoiceTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/vocoder-tests"
	"$(BUILD_DIR)/tests/native-stft/vocoder-tests"

test-native-transients: test-native-stft
	$(CXX) $(NATIVE_CXXFLAGS) -DKARMA_NATIVE_TRANSIENT_RESET=1 tests/NativeVocoderVoiceTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/vocoder-transients"
	"$(BUILD_DIR)/tests/native-stft/vocoder-transients"
	$(CXX) $(NATIVE_CXXFLAGS) -DKARMA_NATIVE_TRANSIENT_RESET=1 tests/NativeTransientTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/transient-tests"
	"$(BUILD_DIR)/tests/native-stft/transient-tests"
	$(CXX) $(NATIVE_CXXFLAGS) tests/KarmaConfigTests.cpp -o "$(BUILD_DIR)/tests/karma-config-tests"
	"$(BUILD_DIR)/tests/karma-config-tests"

test-native-stereo: test-native-stft
	$(CXX) $(NATIVE_CXXFLAGS) tests/StereoIsolationTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/stereo-tests"
	"$(BUILD_DIR)/tests/native-stft/stereo-tests"
	$(CXX) $(NATIVE_CXXFLAGS) tests/NativeLooperControlTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/controls-tests"
	"$(BUILD_DIR)/tests/native-stft/controls-tests"

test-native-record-controls: test-native-stft
	$(CXX) $(NATIVE_CXXFLAGS) tests/RecordControlTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/record-controls"
	"$(BUILD_DIR)/tests/native-stft/record-controls"

test-native-passes: test-native-stft
	$(CXX) $(NATIVE_CXXFLAGS) -DKARMA_TEST_MULTIPLE_PASSES=1 tests/RecordPlaybackPassesTests.cpp $(NATIVE_OBJS) -o "$(BUILD_DIR)/tests/native-stft/record-passes"
	python3 tests/compare_48k_passes.py "$(BUILD_DIR)/tests/native-stft/record-passes"

test-progress-watchdog:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include tests/ProgressWatchdogTests.cpp -o "$(BUILD_DIR)/tests/progress-watchdog-tests"
	"$(BUILD_DIR)/tests/progress-watchdog-tests"

test-deadline-probe:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include tests/CallbackDeadlineProbeTests.cpp -o "$(BUILD_DIR)/tests/deadline-probe-tests"
	"$(BUILD_DIR)/tests/deadline-probe-tests"

test: test-speed-controls test-native-stft test-native-vocoder test-native-transients test-native-stereo test-native-record-controls test-native-passes test-progress-watchdog test-deadline-probe

clean:
	cmake -E rm -rf build
	$(MAKE) -C firmware clean
