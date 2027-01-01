#ifndef AOE2DC_PS2_MATH_H
#define AOE2DC_PS2_MATH_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Original SDK float-to-word conversions through decoder 122A50.
 * Truncate finite values, saturate overflow/infinity, and return zero for
 * NaN; unsigned also maps negative inputs to zero. Not EE cvt.w.s. */
int32_t ps2_func_123350_rest(float value);
/* Nearly every value: a cut toward zero, one instruction on the SH-4. */
static inline int32_t ps2_func_123350(float value) {
    return value > -2147483648.0f && value < 2147483648.0f ? (int32_t)value
                                                           : ps2_func_123350_rest(value);
}
uint32_t ps2_func_1233E0(float value);

/* Original4096-phase lookups, borrowing the2048 floats at4D3320.
 * All phase bits wrap through the original masks; cosine shifts by1024.
 * 1=written; -1=diagnosed missing backing/output. No generated sine table. */
int ps2_func_33D530(const float half_sine[2048], int32_t phase, float *out);
int ps2_func_33D560(const float half_sine[2048], int32_t phase, float *out);

/* Complete axis-angle rotation builder and3x4 matrix/vector transform.
 * The axis is not normalized. Matrix translation words are written zero
 * by the builder and ignored by the transform. Inputs may alias output:
 * all axis/vector/matrix inputs are read before output stores.
 * The builder borrows the actual half-sine table and SDK123350 conversion.
 * 1=written; -1=diagnosed missing input/output. */
int ps2_func_1D7ED0(float out[12], const float axis[3], float angle,
                    const float half_sine[2048]);
int ps2_func_1D8000(float out[3], const float matrix[12], const float vector[3]);

/* Original inclusive rectangle sorting/clipping, word and signed-halfword
 * outputs respectively. Limits remain full signed words in both variants.
 * Pointers may alias: preserve the original sequential reads and writes.
 * A miss returns0 AFTER sorting, with no clipping writes. Unsorted limits
 * are not normalized. 1=clipped/intersecting; -1=diagnosed NULL output. */
int ps2_func_314DC0(int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1,
                    int32_t min_x, int32_t min_y, int32_t max_x, int32_t max_y);
int ps2_func_314EA0(int16_t *x0, int16_t *y0, int16_t *x1, int16_t *y1,
                    int32_t min_x, int32_t min_y, int32_t max_x, int32_t max_y);

#ifdef __cplusplus
}
#endif

#endif
