#include <stdint.h>
#include <string.h>

// Alignment-safe replacement for CMSIS arm_bitreversal_32 (also used by host tests).
void arm_bitreversal_32(uint32_t *data, uint16_t length, const uint16_t *table)
{
	unsigned char *bytes = (unsigned char *)data;
	for (uint16_t i = 0; i < length; i += 2)
	{
		uint32_t a[2], b[2];
		memcpy(a, bytes + table[i], sizeof(a));
		memcpy(b, bytes + table[i + 1], sizeof(b));
		memcpy(bytes + table[i], b, sizeof(b));
		memcpy(bytes + table[i + 1], a, sizeof(a));
	}
}
