TARGET = Karma
APP_TYPE = BOOT_SRAM
CPP_SOURCES = main.cpp
CPP_SOURCES += $(wildcard ../lib/bungee/src/*.cpp)
C_SOURCES += $(AURORA_SDK_DIR)/libs/libDaisy/Middlewares/Third_Party/FatFs/src/option/ccsbcs.c
C_SOURCES += ../lib/bungee/submodules/pffft/pffft.c
C_SOURCES += ../lib/bungee/submodules/pffft/fftpack.c

AURORA_SDK_DIR ?= ../../lib/Aurora-SDK
BUNGEE_SYNTHESIS_HOP_ADJUST ?= -1
C_INCLUDES += -I$(AURORA_SDK_DIR)/include/
C_INCLUDES += -I$(abspath ../shared/include)
C_INCLUDES += -I$(abspath ../lib/bungee)
C_INCLUDES += -I$(abspath ../lib/bungee/submodules/eigen)
C_INCLUDES += -I$(abspath ../lib/bungee/submodules/pffft)
C_DEFS += -DEIGEN_DONT_PARALLELIZE=1 -Deigen_assert=BUNGEE_ASSERT1 -DBUNGEE_SELF_TEST=0 -DBUNGEE_VERSION=\"0.0.0\"
ifeq ($(filter $(BUNGEE_SYNTHESIS_HOP_ADJUST),-1 0 1),)
$(error BUNGEE_SYNTHESIS_HOP_ADJUST must be -1, 0, or 1)
endif
C_DEFS += -DKARMA_BUNGEE_SYNTHESIS_HOP_ADJUST=$(BUNGEE_SYNTHESIS_HOP_ADJUST)
ifeq ($(BUNGEE_BYPASS),1)
C_DEFS += -DKARMA_BUNGEE_BYPASS=1
endif
ifeq ($(CPU_LOAD_DIAGNOSTIC),1)
C_DEFS += -DKARMA_CPU_LOAD_DIAGNOSTIC=1
endif
ifeq ($(BUNGEE_LEFT_ONLY_DIAGNOSTIC),1)
C_DEFS += -DKARMA_BUNGEE_LEFT_ONLY_DIAGNOSTIC=1
endif
CPP_STANDARD = -std=gnu++20

LIBDAISY_DIR = $(AURORA_SDK_DIR)/libs/libDaisy/
DAISYSP_DIR = $(AURORA_SDK_DIR)/libs/DaisySP/
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

include $(SYSTEM_FILES_DIR)/Makefile
