#include "../third_party/age-of-empires-2-decomp/include/game_window.h"
#include "../third_party/age-of-empires-2-decomp/include/render_manager_input_translate.h"

#include <cstddef>

static_assert(sizeof(MSG) == 28 && offsetof(MSG, lParam) == 12,
              "SLES-50282 messages use 32-bit fields, including lParam");
static_assert(sizeof(InputTableEntry) == 12, "SLES-50282 input table stride");

/* SLES-50282 0x00391C30..0x00391CCC: all 13 entries read by 0x00185160. */
const InputTableEntry D_00391C30[13] = {
    {0x509, 0x515, 0}, {0x508, 0x514, 0}, {0x50A, 0x517, 0},
    {0x50B, 0x516, 0}, {0x201, 0x202, 0}, {0x203, 0, 0},
    {0x207, 0x208, 0}, {0x209, 0, 0}, {0x204, 0x205, 0},
    {0x206, 0, 0}, {0x100, 0x101, 0xD}, {0x100, 0x101, 0x1B},
    {0x100, 0x101, 0x20}
};

int D_004E89C4 = 0;
const InputTableEntry *D_004E89C8 = nullptr;

/* Pending original notification frames; its GS rendering backend is not ported. */
int D_004E8F20 = 0;
