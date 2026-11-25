TARGET = Karma
APP_TYPE = BOOT_SRAM
CPP_SOURCES = main.cpp
CPP_SOURCES += $(wildcard ../lib/bungee/src/*.cpp)
C_SOURCES += $(AURORA_SDK_DIR)/libs/libDaisy/Middlewares/Third_Party/FatFs/src/option/ccsbcs.c
C_SOURCES += ../lib/bungee/submodules/pffft/pffft.c
C_SOURCES += ../lib/bungee/submodules/pffft/fftpack.c

AURORA_SDK_DIR ?= ../../lib/Aurora-SDK
C_INCLUDES += -I$(AURORA_SDK_DIR)/include/
C_INCLUDES += -I$(abspath ../shared/include)
C_INCLUDES += -I$(abspath ../lib/bungee)
C_INCLUDES += -I$(abspath ../lib/bungee/submodules/eigen)
C_INCLUDES += -I$(abspath ../lib/bungee/submodules/pffft)
C_DEFS += -DEIGEN_DONT_PARALLELIZE=1 -Deigen_assert=BUNGEE_ASSERT1 -DBUNGEE_SELF_TEST=0 -DBUNGEE_VERSION=\"0.0.0\"
ifeq ($(BUNGEE_BYPASS),1)
C_DEFS += -DKARMA_DIRECT_BUFFER_TEST=1
endif
CPP_STANDARD = -std=gnu++20

LIBDAISY_DIR = $(AURORA_SDK_DIR)/libs/libDaisy/
DAISYSP_DIR = $(AURORA_SDK_DIR)/libs/DaisySP/
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

include $(SYSTEM_FILES_DIR)/Makefile
