#include "aurora/dsp/CmsisFft.h"
#include "arm_math.h"
#include "arm_common_tables.h"
#include <stdlib.h>

void *aurora_cmsis_fft_create(int length)
{
	arm_rfft_fast_instance_f32 *instance = calloc(1, sizeof(*instance));
	if (!instance)
		return NULL;
	instance->fftLenRFFT = length;
	instance->Sint.fftLen = length / 2;
	switch (length)
	{
#define AURORA_FFT_SIZE(N, HALF) \
	case N: \
		instance->Sint.bitRevLength = ARMBITREVINDEXTABLE_##HALF##_TABLE_LENGTH; \
		instance->Sint.pBitRevTable = armBitRevIndexTable##HALF; \
		instance->Sint.pTwiddle = twiddleCoef_##HALF; \
		instance->pTwiddleRFFT = (float *)twiddleCoef_rfft_##N; \
		break
		AURORA_FFT_SIZE(32, 16);
		AURORA_FFT_SIZE(64, 32);
		AURORA_FFT_SIZE(128, 64);
		AURORA_FFT_SIZE(256, 128);
		AURORA_FFT_SIZE(512, 256);
		AURORA_FFT_SIZE(1024, 512);
		AURORA_FFT_SIZE(2048, 1024);
		AURORA_FFT_SIZE(4096, 2048);
#undef AURORA_FFT_SIZE
	default:
		free(instance);
		return NULL;
	}
	return instance;
}

void aurora_cmsis_fft_destroy(void *instance) { free(instance); }

void aurora_cmsis_fft_run(void *instance, float *input, float *output, int inverse)
{
	arm_rfft_fast_f32(instance, input, output, inverse);
}
