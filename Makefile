JUCE_SOURCE_DIR ?= ../lib/JUCE-9.0.4-osx
AURORA_SDK_DIR ?= lib/Aurora-SDK
GCC_PATH ?= /Library/DaisyToolchain/0.1.2/arm/bin
BUILD_DIR ?= build
CONFIG ?= Release
BUNGEE_DIR ?= lib/bungee
BUNGEE_SOURCES = $(wildcard $(BUNGEE_DIR)/src/*.cpp)
BUNGEE_INCLUDES = -I$(BUNGEE_DIR) -I$(BUNGEE_DIR)/submodules/eigen -I$(BUNGEE_DIR)/submodules/pffft
BUNGEE_DEFS = -DEIGEN_DONT_PARALLELIZE=1 -Deigen_assert=BUNGEE_ASSERT1 -DBUNGEE_SELF_TEST=0 -DBUNGEE_VERSION=\"0.0.0\" -DKARMA_BUNGEE_SYNTHESIS_HOP_ADJUST=$(BUNGEE_SYNTHESIS_HOP_ADJUST)

.PHONY: all vst aurora libdaisy test clean

all: aurora

CPU_LOAD_DIAGNOSTIC ?= 0
BUNGEE_SYNTHESIS_HOP_ADJUST ?= -1

vst:
	cmake -S . -B "$(BUILD_DIR)/vst" -DJUCE_SOURCE_DIR="$(abspath $(JUCE_SOURCE_DIR))"
	cmake --build "$(BUILD_DIR)/vst" --config "$(CONFIG)" --target KarmaTestBed_VST3

libdaisy:
	@test -f "$(AURORA_SDK_DIR)/include/aurora.h" || { echo "Aurora SDK not found. Set AURORA_SDK_DIR to its checkout."; exit 1; }
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/libDaisy" GCC_PATH="$(GCC_PATH)"
	$(MAKE) -C "$(AURORA_SDK_DIR)/libs/DaisySP" GCC_PATH="$(GCC_PATH)"

aurora: libdaisy
	$(MAKE) -C firmware AURORA_SDK_DIR="$(abspath $(AURORA_SDK_DIR))" GCC_PATH="$(GCC_PATH)" BUILD_DIR="$(BUILD_DIR)" BUNGEE_BYPASS="$(BUNGEE_BYPASS)" CPU_LOAD_DIAGNOSTIC="$(CPU_LOAD_DIAGNOSTIC)" BUNGEE_LEFT_ONLY_DIAGNOSTIC="$(BUNGEE_LEFT_ONLY_DIAGNOSTIC)" BUNGEE_SYNTHESIS_HOP_ADJUST="$(BUNGEE_SYNTHESIS_HOP_ADJUST)"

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

clean:
	cmake -E rm -rf build
	$(MAKE) -C firmware clean
