#include "ps2_math.h"

#include <stdio.h>
#include <string.h>

_Static_assert(sizeof(float) == sizeof(uint32_t), "PS2 float32 word required");

static uint32_t float_word(float value) {
    uint32_t word;
    memcpy(&word, &value, sizeof(word));
    return word;
}

static uint32_t finite_magnitude(uint32_t word, int exponent) {
    uint32_t mantissa = (word & 0x7FFFFFu) | 0x800000u;
    return exponent >= 23 ? mantissa << (exponent - 23) : mantissa >> (23 - exponent);
}

int32_t ps2_func_123350(float value) {
    uint32_t word;
    /* Nearly every value: a cut toward zero, one instruction on the SH-4. */
    if(value > -2147483648.0f && value < 2147483648.0f)
        return (int32_t)value;
    word = float_word(value);
    int exponent = (int)((word >> 23) & 255u) - 127;
    uint32_t magnitude;
    if((word & 0x7FFFFFFFu) > 0x7F800000u || exponent < 0)
        return 0;
    if(exponent >= 31)
        return word >> 31 ? INT32_MIN : INT32_MAX;
    magnitude = finite_magnitude(word, exponent);
    return word >> 31 ? -(int32_t)magnitude : (int32_t)magnitude;
}

uint32_t ps2_func_1233E0(float value) {
    uint32_t word = float_word(value);
    int exponent = (int)((word >> 23) & 255u) - 127;
    if((word >> 31) != 0 || (word & 0x7FFFFFFFu) > 0x7F800000u || exponent < 0)
        return 0;
    if(exponent >= 32)
        return UINT32_MAX;
    return finite_magnitude(word, exponent);
}

static int phase_lookup(const float *half_sine, uint32_t phase, float *out) {
    if(half_sine == NULL || out == NULL) {
        fprintf(stderr, "ps2 math: missing phase lookup backing/output\n");
        return -1;
    }
    float value = half_sine[phase & 0x7FFu];
    *out = phase & 0x800u ? -value : value;
    return 1;
}

int ps2_func_33D530(const float half_sine[2048], int32_t phase, float *out) {
    return phase_lookup(half_sine, (uint32_t)phase, out);
}

int ps2_func_33D560(const float half_sine[2048], int32_t phase, float *out) {
    return phase_lookup(half_sine, (uint32_t)phase + 0x400u, out);
}

int ps2_func_1D7ED0(float out[12], const float axis[3], float angle,
                    const float half_sine[2048]) {
    if(out == NULL || axis == NULL) {
        fprintf(stderr, "ps2 math: missing rotation matrix output/axis\n");
        return -1;
    }
    volatile float scaled = 4096.0f * angle;
    volatile float shifted = 3.1415927410125732421875f + scaled;
    volatile float mapped = shifted / 6.283185482025146484375f;
    float cosine, sine;
    if(ps2_func_33D560(half_sine, ps2_func_123350(mapped), &cosine) < 0)
        return -1;
    volatile float inverse = 1.0f - cosine;
    if(ps2_func_33D530(half_sine, ps2_func_123350(mapped), &sine) < 0)
        return -1;

    float x = axis[0], z = axis[2], y = axis[1];
    volatile float xx = x * x;
    volatile float xx_inverse = inverse * xx;
    out[0] = cosine + xx_inverse;
    volatile float xy = x * y;
    volatile float xy_inverse = xy * inverse;
    volatile float z_sine = z * sine;
    out[1] = xy_inverse - z_sine;
    volatile float yx = xy_inverse + z_sine;
    volatile float xz = x * z;
    volatile float xz_inverse = xz * inverse;
    volatile float x_sine = x * sine;
    volatile float y_sine = y * sine;
    out[2] = xz_inverse + y_sine;
    volatile float yy = y * y;
    out[3] = 0.0f;
    out[4] = yx;
    volatile float yy_inverse = inverse * yy;
    volatile float yz = y * z;
    out[5] = cosine + yy_inverse;
    volatile float yz_inverse = yz * inverse;
    volatile float zz = z * z;
    out[6] = yz_inverse - x_sine;
    volatile float zz_inverse = inverse * zz;
    out[7] = 0.0f;
    out[8] = xz_inverse - y_sine;
    out[9] = yz_inverse + x_sine;
    out[10] = cosine + zz_inverse;
    out[11] = 0.0f;
    return 1;
}

int ps2_func_1D8000(float out[3], const float matrix[12], const float vector[3]) {
    if(out == NULL || matrix == NULL || vector == NULL) {
        fprintf(stderr, "ps2 math: missing matrix transform input/output\n");
        return -1;
    }
    float x = vector[0], y = vector[1], z = vector[2];
    float m00 = matrix[0], m01 = matrix[1], m02 = matrix[2];
    float m10 = matrix[4], m11 = matrix[5], m12 = matrix[6];
    float m20 = matrix[8], m21 = matrix[9], m22 = matrix[10];
    volatile float p10 = m10 * x, p11 = m11 * y, p12 = m12 * z;
    volatile float sum1 = p10 + p11;
    volatile float result1 = sum1 + p12;
    volatile float p20 = m20 * x, p21 = m21 * y, p22 = m22 * z;
    volatile float sum2 = p20 + p21;
    volatile float result2 = sum2 + p22;
    volatile float p00 = m00 * x, p01 = m01 * y, p02 = m02 * z;
    volatile float sum0 = p00 + p01;
    volatile float result0 = sum0 + p02;
    out[0] = result0;
    out[1] = result1;
    out[2] = result2;
    return 1;
}

#define DEFINE_RECTANGLE_CLIP(name, type) \
int name(type *x0, type *y0, type *x1, type *y1, \
            int32_t min_x, int32_t min_y, int32_t max_x, int32_t max_y) { \
    type low, high; \
    if(x0 == NULL || y0 == NULL || x1 == NULL || y1 == NULL) { \
        fprintf(stderr, "ps2 math: missing " #name " rectangle output\n"); \
        return -1; \
    } \
    low = *x0; high = *x1; \
    if(high < low) { *x0 = high; *x1 = low; } \
    low = *y0; high = *y1; \
    if(high < low) { *y0 = high; *y1 = low; } \
    if(*x0 > max_x || *y0 > max_y || *x1 < min_x || *y1 < min_y) \
        return 0; \
    if(*x0 < min_x) *x0 = (type)min_x; \
    if(*x1 > max_x) *x1 = (type)max_x; \
    if(*y0 < min_y) *y0 = (type)min_y; \
    if(*y1 > max_y) *y1 = (type)max_y; \
    return 1; \
}

DEFINE_RECTANGLE_CLIP(ps2_func_314DC0, int32_t)
DEFINE_RECTANGLE_CLIP(ps2_func_314EA0, int16_t)
#undef DEFINE_RECTANGLE_CLIP
