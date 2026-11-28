JUCE_SOURCE_DIR ?= ../lib/JUCE-9.0.4-osx
AURORA_SDK_DIR ?= lib/Aurora-SDK
GCC_PATH ?= /Library/DaisyToolchain/0.1.2/arm/bin
BUILD_DIR ?= build
CONFIG ?= Release
BUNGEE_DIR ?= lib/bungee
BUNGEE_SOURCES = $(wildcard $(BUNGEE_DIR)/src/*.cpp)
BUNGEE_INCLUDES = -I$(BUNGEE_DIR) -I$(BUNGEE_DIR)/submodules/eigen -I$(BUNGEE_DIR)/submodules/pffft
BUNGEE_INCLUDES += -fwrapv
BUNGEE_DEFS = -DEIGEN_DONT_PARALLELIZE=1 -Deigen_assert=BUNGEE_ASSERT1 -DBUNGEE_SELF_TEST=0 -DBUNGEE_VERSION=\"0.0.0\" -DKARMA_BUNGEE_SYNTHESIS_HOP_ADJUST=$(BUNGEE_SYNTHESIS_HOP_ADJUST) -DKARMA_BUNGEE_LOW_RATE_HZ=$(BUNGEE_LOW_RATE_HZ) -DBUNGEE_UNIT_PHASE=$(BUNGEE_UNIT_PHASE) -DBUNGEE_FAST_ATAN2=$(BUNGEE_FAST_ATAN2) -DBUNGEE_COMPACT_PARTIALS=$(BUNGEE_COMPACT_PARTIALS)

.PHONY: all vst aurora libdaisy test test-streaming test-low-rate test-async clean

all: aurora

CPU_LOAD_DIAGNOSTIC ?= 0
AUDIO_BLOCK_SIZE ?= 96
BUNGEE_KNOB_MAPPING ?= 0
BUNGEE_SYNTHESIS_HOP_ADJUST ?= -1
BUNGEE_STREAMING_DIAGNOSTIC ?= 0
BUNGEE_LOW_RATE_DIAGNOSTIC ?= 0
BUNGEE_LOW_RATE_HZ ?= 24000
BUNGEE_DIRECT_MONITOR_DURING_RECORDING ?= 0
BUNGEE_STAGE_TIMING_DIAGNOSTIC ?= 0
BUNGEE_ASYNC_DIAGNOSTIC ?= 0
BUNGEE_UNIT_PHASE ?= 0
BUNGEE_FAST_ATAN2 ?= 0
BUNGEE_COMPACT_PARTIALS ?= 0
BUNGEE_CMSIS_FFT ?= 0
BUNGEE_CMSIS_VECTORS ?= 0
BUNGEE_INTERNAL_SCRATCH ?= 0

vst:
	cmake -S . -B "$(BUILD_DIR)/vst" -DJUCE_SOURCE_DIR="$(abspath $(JUCE_SOURCE_DIR))"
	cmake --build "$(BUILD_DIR)/vst" --config "$(CONFIG)" --target KarmaTestBed_VST3

libdaisy:
	@test -f "$(AURORA_SDK_DIR)/include/aurora.h" || { echo "Aurora SDK not found. Set AURORA_SDK_DIR to its checkout."; exit 1; }
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/libDaisy" GCC_PATH="$(GCC_PATH)"
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/DaisySP" GCC_PATH="$(GCC_PATH)"

aurora: libdaisy
	$(MAKE) -C firmware AURORA_SDK_DIR="$(abspath $(AURORA_SDK_DIR))" GCC_PATH="$(GCC_PATH)" BUILD_DIR="$(BUILD_DIR)" BUNGEE_BYPASS="$(BUNGEE_BYPASS)" CPU_LOAD_DIAGNOSTIC="$(CPU_LOAD_DIAGNOSTIC)" AUDIO_BLOCK_SIZE="$(AUDIO_BLOCK_SIZE)" BUNGEE_KNOB_MAPPING="$(BUNGEE_KNOB_MAPPING)" BUNGEE_DIRECT_MONITOR_DURING_RECORDING="$(BUNGEE_DIRECT_MONITOR_DURING_RECORDING)" BUNGEE_STAGE_TIMING_DIAGNOSTIC="$(BUNGEE_STAGE_TIMING_DIAGNOSTIC)" BUNGEE_ASYNC_DIAGNOSTIC="$(BUNGEE_ASYNC_DIAGNOSTIC)" BUNGEE_LEFT_ONLY_DIAGNOSTIC="$(BUNGEE_LEFT_ONLY_DIAGNOSTIC)" BUNGEE_SYNTHESIS_HOP_ADJUST="$(BUNGEE_SYNTHESIS_HOP_ADJUST)" BUNGEE_STREAMING_DIAGNOSTIC="$(BUNGEE_STREAMING_DIAGNOSTIC)" BUNGEE_LOW_RATE_DIAGNOSTIC="$(BUNGEE_LOW_RATE_DIAGNOSTIC)" BUNGEE_LOW_RATE_HZ="$(BUNGEE_LOW_RATE_HZ)" BUNGEE_UNIT_PHASE="$(BUNGEE_UNIT_PHASE)" BUNGEE_FAST_ATAN2="$(BUNGEE_FAST_ATAN2)" BUNGEE_COMPACT_PARTIALS="$(BUNGEE_COMPACT_PARTIALS)" BUNGEE_CMSIS_FFT="$(BUNGEE_CMSIS_FFT)" BUNGEE_CMSIS_VECTORS="$(BUNGEE_CMSIS_VECTORS)" BUNGEE_INTERNAL_SCRATCH="$(BUNGEE_INTERNAL_SCRATCH)"

test:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -c tests/BungeeVoiceTests.cpp -o "$(BUILD_DIR)/tests/BungeeVoiceTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/BungeeVoiceTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/bungee-voice-tests"
	"$(BUILD_DIR)/tests/bungee-voice-tests"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_BYPASS=1 -c tests/StereoLooperTests.cpp -o "$(BUILD_DIR)/tests/StereoLooperTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/StereoLooperTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/stereo-looper-tests"
	"$(BUILD_DIR)/tests/stereo-looper-tests"

test-streaming:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_STREAMING_DIAGNOSTIC=1 -c tests/BungeeStreamingVoiceTests.cpp -o "$(BUILD_DIR)/tests/BungeeStreamingVoiceTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_STREAMING_DIAGNOSTIC=1 "$(BUILD_DIR)/tests/BungeeStreamingVoiceTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/bungee-streaming-voice-tests"
	"$(BUILD_DIR)/tests/bungee-streaming-voice-tests"

test-low-rate:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_LOW_RATE_DIAGNOSTIC=1 -c tests/BungeeLowRateVoiceTests.cpp -o "$(BUILD_DIR)/tests/BungeeLowRateVoiceTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_LOW_RATE_DIAGNOSTIC=1 "$(BUILD_DIR)/tests/BungeeLowRateVoiceTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/bungee-low-rate-voice-tests"
	"$(BUILD_DIR)/tests/bungee-low-rate-voice-tests"

test-async:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_LOW_RATE_DIAGNOSTIC=1 -DKARMA_BUNGEE_ASYNC_DIAGNOSTIC=1 -c tests/BungeeAsyncVoiceTests.cpp -o "$(BUILD_DIR)/tests/BungeeAsyncVoiceTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_LOW_RATE_DIAGNOSTIC=1 -DKARMA_BUNGEE_ASYNC_DIAGNOSTIC=1 "$(BUILD_DIR)/tests/BungeeAsyncVoiceTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/bungee-async-voice-tests"
	"$(BUILD_DIR)/tests/bungee-async-voice-tests"

clean:
	cmake -E rm -rf build
	$(MAKE) -C firmware clean
