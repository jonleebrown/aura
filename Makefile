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

.PHONY: all vst aurora libdaisy test test-streaming test-low-rate test-record-playback test-48k-passes test-aligned-grain test-stereo-grain-compare test-stereo-isolation test-deadline-probe test-async test-direct-monitor test-progress-watchdog clean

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
BUNGEE_STALL_DIAGNOSTIC ?= 0
CALLBACK_DEADLINE_DIAGNOSTIC ?= 0
BUNGEE_ASYNC_DIAGNOSTIC ?= 0
BUNGEE_UNIT_PHASE ?= 0
BUNGEE_FAST_ATAN2 ?= 0
BUNGEE_COMPACT_PARTIALS ?= 0
BUNGEE_CMSIS_FFT ?= 0
BUNGEE_CMSIS_VECTORS ?= 0
BUNGEE_INTERNAL_SCRATCH ?= 0
BUNGEE_ALIGNED_GRAIN_COPY ?= 0
ifeq ($(BUNGEE_ALIGNED_GRAIN_COPY),1)
BUNGEE_DEFS += -DKARMA_BUNGEE_ALIGNED_GRAIN_COPY=1
endif
SHORT_LOOP_DIAGNOSTIC ?= 0
INTERNAL_LOOP_DIAGNOSTIC ?= 0
HIGH_SDRAM_LOOP_DIAGNOSTIC ?= 0

vst:
	cmake -S . -B "$(BUILD_DIR)/vst" -DJUCE_SOURCE_DIR="$(abspath $(JUCE_SOURCE_DIR))"
	cmake --build "$(BUILD_DIR)/vst" --config "$(CONFIG)" --target KarmaTestBed_VST3

libdaisy:
	@test -f "$(AURORA_SDK_DIR)/include/aurora.h" || { echo "Aurora SDK not found. Set AURORA_SDK_DIR to its checkout."; exit 1; }
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/libDaisy" GCC_PATH="$(GCC_PATH)"
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/DaisySP" GCC_PATH="$(GCC_PATH)"

aurora: libdaisy
	$(MAKE) -C firmware AURORA_SDK_DIR="$(abspath $(AURORA_SDK_DIR))" GCC_PATH="$(GCC_PATH)" BUILD_DIR="$(BUILD_DIR)" BUNGEE_BYPASS="$(BUNGEE_BYPASS)" CPU_LOAD_DIAGNOSTIC="$(CPU_LOAD_DIAGNOSTIC)" CALLBACK_DEADLINE_DIAGNOSTIC="$(CALLBACK_DEADLINE_DIAGNOSTIC)" AUDIO_BLOCK_SIZE="$(AUDIO_BLOCK_SIZE)" BUNGEE_KNOB_MAPPING="$(BUNGEE_KNOB_MAPPING)" BUNGEE_DIRECT_MONITOR_DURING_RECORDING="$(BUNGEE_DIRECT_MONITOR_DURING_RECORDING)" BUNGEE_STAGE_TIMING_DIAGNOSTIC="$(BUNGEE_STAGE_TIMING_DIAGNOSTIC)" BUNGEE_STALL_DIAGNOSTIC="$(BUNGEE_STALL_DIAGNOSTIC)" BUNGEE_ASYNC_DIAGNOSTIC="$(BUNGEE_ASYNC_DIAGNOSTIC)" BUNGEE_LEFT_ONLY_DIAGNOSTIC="$(BUNGEE_LEFT_ONLY_DIAGNOSTIC)" BUNGEE_SYNTHESIS_HOP_ADJUST="$(BUNGEE_SYNTHESIS_HOP_ADJUST)" BUNGEE_STREAMING_DIAGNOSTIC="$(BUNGEE_STREAMING_DIAGNOSTIC)" BUNGEE_LOW_RATE_DIAGNOSTIC="$(BUNGEE_LOW_RATE_DIAGNOSTIC)" BUNGEE_LOW_RATE_HZ="$(BUNGEE_LOW_RATE_HZ)" BUNGEE_UNIT_PHASE="$(BUNGEE_UNIT_PHASE)" BUNGEE_FAST_ATAN2="$(BUNGEE_FAST_ATAN2)" BUNGEE_COMPACT_PARTIALS="$(BUNGEE_COMPACT_PARTIALS)" BUNGEE_CMSIS_FFT="$(BUNGEE_CMSIS_FFT)" BUNGEE_CMSIS_VECTORS="$(BUNGEE_CMSIS_VECTORS)" BUNGEE_INTERNAL_SCRATCH="$(BUNGEE_INTERNAL_SCRATCH)" BUNGEE_ALIGNED_GRAIN_COPY="$(BUNGEE_ALIGNED_GRAIN_COPY)" SHORT_LOOP_DIAGNOSTIC="$(SHORT_LOOP_DIAGNOSTIC)" INTERNAL_LOOP_DIAGNOSTIC="$(INTERNAL_LOOP_DIAGNOSTIC)" HIGH_SDRAM_LOOP_DIAGNOSTIC="$(HIGH_SDRAM_LOOP_DIAGNOSTIC)"

test-progress-watchdog:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include tests/ProgressWatchdogTests.cpp -o "$(BUILD_DIR)/tests/progress-watchdog-tests"
	"$(BUILD_DIR)/tests/progress-watchdog-tests"

test-deadline-probe:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include tests/CallbackDeadlineProbeTests.cpp -o "$(BUILD_DIR)/tests/deadline-probe-tests"
	"$(BUILD_DIR)/tests/deadline-probe-tests"

test-stereo-isolation:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -DPFFFT_SIMD_DISABLE=1 -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -O2 -Wall -Wextra -Werror -Wno-unused-variable -Wno-unused-parameter -DEIGEN_DONT_VECTORIZE=1 -DKARMA_BUNGEE_DIRECT_MONITOR_DURING_RECORDING=1 -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -c tests/StereoIsolationTests.cpp -o "$(BUILD_DIR)/tests/stereo-isolation.o"
	$(CXX) -std=c++20 -O2 -DEIGEN_DONT_VECTORIZE=1 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/stereo-isolation.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/stereo-isolation"
	"$(BUILD_DIR)/tests/stereo-isolation"

test-aligned-grain:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include tests/AlignedGrainCopyTests.cpp -o "$(BUILD_DIR)/tests/aligned-grain-tests"
	"$(BUILD_DIR)/tests/aligned-grain-tests"

test-stereo-grain-compare:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -DPFFFT_SIMD_DISABLE=1 -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -O2 -DEIGEN_DONT_VECTORIZE=1 -Ishared/include $(BUNGEE_INCLUDES) $(filter-out -DKARMA_BUNGEE_ALIGNED_GRAIN_COPY=1,$(BUNGEE_DEFS)) tests/BungeeStereoRenderTests.cpp $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/stereo-grain-baseline"
	$(CXX) -std=c++20 -O2 -DEIGEN_DONT_VECTORIZE=1 -DKARMA_BUNGEE_ALIGNED_GRAIN_COPY=1 -Ishared/include $(BUNGEE_INCLUDES) $(filter-out -DKARMA_BUNGEE_ALIGNED_GRAIN_COPY=1,$(BUNGEE_DEFS)) tests/BungeeStereoRenderTests.cpp $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/stereo-grain-optimized"
	"$(BUILD_DIR)/tests/stereo-grain-baseline" "$(BUILD_DIR)/tests/stereo-grain-baseline.bin"
	"$(BUILD_DIR)/tests/stereo-grain-optimized" "$(BUILD_DIR)/tests/stereo-grain-optimized.bin"
	cmp "$(BUILD_DIR)/tests/stereo-grain-baseline.bin" "$(BUILD_DIR)/tests/stereo-grain-optimized.bin"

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

test-record-playback:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -DPFFFT_SIMD_DISABLE=1 -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Wno-unused-variable -Wno-unused-parameter -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_BYPASS=1 -DKARMA_BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 -c tests/BungeeRecordPlaybackTests.cpp -o "$(BUILD_DIR)/tests/record-bypass.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Wno-unused-variable -Wno-unused-parameter -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_LOW_RATE_DIAGNOSTIC=1 -DKARMA_BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 -DKARMA_BUNGEE_DIRECT_MONITOR_DURING_RECORDING=1 -c tests/BungeeRecordPlaybackTests.cpp -o "$(BUILD_DIR)/tests/record-low-rate.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/record-bypass.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/record-bypass"
	$(CXX) -std=c++20 -DEIGEN_DONT_VECTORIZE=1 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/record-low-rate.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/record-low-rate"
	python3 tests/compare_record_playback.py "$(BUILD_DIR)/tests/record-bypass" "$(BUILD_DIR)/tests/record-low-rate"

test-48k-passes:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -DPFFFT_SIMD_DISABLE=1 -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Wno-unused-variable -Wno-unused-parameter -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_TEST_MULTIPLE_PASSES=1 -DKARMA_BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 -DKARMA_BUNGEE_DIRECT_MONITOR_DURING_RECORDING=1 -c tests/BungeeRecordPlaybackTests.cpp -o "$(BUILD_DIR)/tests/record-48k-passes.o"
	$(CXX) -std=c++20 -DEIGEN_DONT_VECTORIZE=1 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/record-48k-passes.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/record-48k-passes"
	python3 tests/compare_48k_passes.py "$(BUILD_DIR)/tests/record-48k-passes"

test-async:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_LOW_RATE_DIAGNOSTIC=1 -DKARMA_BUNGEE_ASYNC_DIAGNOSTIC=1 -c tests/BungeeAsyncVoiceTests.cpp -o "$(BUILD_DIR)/tests/BungeeAsyncVoiceTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_LOW_RATE_DIAGNOSTIC=1 -DKARMA_BUNGEE_ASYNC_DIAGNOSTIC=1 "$(BUILD_DIR)/tests/BungeeAsyncVoiceTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/bungee-async-voice-tests"
	"$(BUILD_DIR)/tests/bungee-async-voice-tests"

test-direct-monitor:
	mkdir -p "$(BUILD_DIR)/tests"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/pffft.c" -o "$(BUILD_DIR)/tests/pffft.o"
	$(CC) -c "$(BUNGEE_DIR)/submodules/pffft/fftpack.c" -o "$(BUILD_DIR)/tests/fftpack.o"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_DIRECT_MONITOR_DURING_RECORDING=1 -c tests/BungeeDirectMonitorTests.cpp -o "$(BUILD_DIR)/tests/BungeeDirectMonitorTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/BungeeDirectMonitorTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/bungee-direct-monitor-tests"
	"$(BUILD_DIR)/tests/bungee-direct-monitor-tests"
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Ishared/include $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) -DKARMA_BUNGEE_ASYNC_DIAGNOSTIC=1 -c tests/BungeeDirectMonitorTests.cpp -o "$(BUILD_DIR)/tests/BungeeAsyncMonitorTests.o"
	$(CXX) -std=c++20 $(BUNGEE_INCLUDES) $(BUNGEE_DEFS) "$(BUILD_DIR)/tests/BungeeAsyncMonitorTests.o" $(BUNGEE_SOURCES) "$(BUILD_DIR)/tests/pffft.o" "$(BUILD_DIR)/tests/fftpack.o" -o "$(BUILD_DIR)/tests/bungee-async-monitor-tests"
	"$(BUILD_DIR)/tests/bungee-async-monitor-tests"

clean:
	cmake -E rm -rf build
	$(MAKE) -C firmware clean
