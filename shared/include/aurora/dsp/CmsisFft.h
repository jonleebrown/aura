#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
// Real FFT wrapper over CMSIS-DSP arm_rfft_fast_f32. Lengths 32..4096.
void *aurora_cmsis_fft_create(int length);
void aurora_cmsis_fft_destroy(void *instance);
void aurora_cmsis_fft_run(void *instance, float *input, float *output, int inverse);
#ifdef __cplusplus
}
#endif
