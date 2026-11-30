TARGET = Karma
APP_TYPE = BOOT_SRAM
CPP_SOURCES = main.cpp
C_SOURCES += $(AURORA_SDK_DIR)/libs/libDaisy/Middlewares/Third_Party/FatFs/src/option/ccsbcs.c
C_SOURCES += ../shared/src/CmsisFft.c
C_SOURCES += ../shared/src/CmsisBitReverse.c

AURORA_SDK_DIR ?= ../../lib/Aurora-SDK
AUDIO_BLOCK_SIZE ?= 256
CALLBACK_DEADLINE_DIAGNOSTIC ?= 0
NATIVE_TRANSIENT_RESET ?= 0
NATIVE_TRANSIENT_ADAPTIVE ?= 0
NATIVE_PIN_UNITY ?= 0
NATIVE_MAX_FFT ?= 1024
CPU_LOAD_DIAGNOSTIC ?= 0
C_INCLUDES += -I$(AURORA_SDK_DIR)/include/
C_INCLUDES += -I$(abspath ../shared/include)

ifneq ($(filter-out 0 1,$(NATIVE_TRANSIENT_RESET) $(NATIVE_TRANSIENT_ADAPTIVE) $(NATIVE_PIN_UNITY) $(CPU_LOAD_DIAGNOSTIC) $(CALLBACK_DEADLINE_DIAGNOSTIC)),)
$(error Native and diagnostic flags must be 0 or 1)
endif
ifeq ($(NATIVE_TRANSIENT_RESET),1)
C_DEFS += -DKARMA_NATIVE_TRANSIENT_RESET=1
endif
ifneq ($(filter-out 1024 2048,$(NATIVE_MAX_FFT)),)
$(error NATIVE_MAX_FFT must be 1024 or 2048)
endif
C_DEFS += -DKARMA_NATIVE_MAX_FFT=$(NATIVE_MAX_FFT)
ifeq ($(NATIVE_MAX_FFT),2048)
LDFLAGS += -T$(abspath native-axi-ram.lds)
endif
ifeq ($(NATIVE_PIN_UNITY),1)
C_DEFS += -DKARMA_NATIVE_PIN_UNITY=1
endif
ifeq ($(NATIVE_TRANSIENT_ADAPTIVE),1)
ifneq ($(NATIVE_TRANSIENT_RESET),1)
$(error NATIVE_TRANSIENT_ADAPTIVE requires NATIVE_TRANSIENT_RESET=1)
endif
C_DEFS += -DKARMA_NATIVE_TRANSIENT_ADAPTIVE=1
endif
ifeq ($(filter $(AUDIO_BLOCK_SIZE),96 256),)
$(error AUDIO_BLOCK_SIZE must be 96 or 256)
endif
C_DEFS += -DKARMA_AUDIO_BLOCK_SIZE=$(AUDIO_BLOCK_SIZE)
ifeq ($(CALLBACK_DEADLINE_DIAGNOSTIC),1)
ifneq ($(CPU_LOAD_DIAGNOSTIC),1)
$(error CALLBACK_DEADLINE_DIAGNOSTIC requires CPU_LOAD_DIAGNOSTIC=1)
endif
C_DEFS += -DKARMA_CALLBACK_DEADLINE_DIAGNOSTIC=1
endif
ifeq ($(CPU_LOAD_DIAGNOSTIC),1)
C_DEFS += -DKARMA_CPU_LOAD_DIAGNOSTIC=1
endif
CMSIS_DSP = $(AURORA_SDK_DIR)/libs/libDaisy/Drivers/CMSIS/DSP
C_SOURCES += $(CMSIS_DSP)/Source/TransformFunctions/arm_cfft_f32.c
C_SOURCES += $(CMSIS_DSP)/Source/TransformFunctions/arm_cfft_radix8_f32.c
C_SOURCES += $(CMSIS_DSP)/Source/TransformFunctions/arm_rfft_fast_f32.c
C_SOURCES += $(CMSIS_DSP)/Source/CommonTables/arm_common_tables.c
CPP_STANDARD = -std=gnu++20

LIBDAISY_DIR = $(AURORA_SDK_DIR)/libs/libDaisy/
DAISYSP_DIR = $(AURORA_SDK_DIR)/libs/DaisySP/
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

include $(SYSTEM_FILES_DIR)/Makefile

CPPFLAGS += -fwrapv
