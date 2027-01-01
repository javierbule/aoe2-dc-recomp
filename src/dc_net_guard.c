#include "dc_net_guard.h"

#include <arch/arch.h>
#include <arch/irq.h>
#include <dc/biosfont.h>
#include <kos/dbgio.h>
#include <stdint.h>

extern const uint8_t dc_net_guard_table[];
extern volatile uint32_t dc_net_guard_back;
static uint32_t vectors;
static unsigned priority;
static int on;

/* The other face of the same: KOS changes the priority of its timer when it
 * changes thread, the emulator numbers again what is pending, and a bit that
 * its network thread puts back then means the end of a DMA of the SH4 that
 * nobody started, for ever. Nothing here waits for those interrupts: that of
 * the PVR tells its end through Holly. */
void dc_net_guard_start(void) {
    const irq_mask_t old = irq_disable();
    if(!on) {
        priority = irq_get_priority(IRQ_SRC_DMAC);
        irq_set_priority(IRQ_SRC_DMAC, IRQ_PRIO_MASKED);
        __asm__ volatile("stc vbr,%0" : "=r"(vectors));
        __asm__ volatile("ldc %0,vbr" : : "r"(dc_net_guard_table));
        on = 1;
    }
    irq_restore(old);
}

void dc_net_guard_stop(void) {
    const irq_mask_t old = irq_disable();
    if(on) {
        __asm__ volatile("ldc %0,vbr" : : "r"(vectors));
        irq_set_priority(IRQ_SRC_DMAC, priority);
        on = 0;
    }
    irq_restore(old);
}

unsigned dc_net_guard_count(void) { return dc_net_guard_back; }

/* That same emulator may put a second one before the first instruction of the
 * first, that is lost then: nobody knows where the program was. It says so and
 * starts the console again, from the only stack that is surely good. */
void dc_net_guard_lost(void);
void dc_net_guard_lost(void) {
    static const char *const say[] = {"The network adapter has failed.", "Restarting..."};
    uint16_t *screen = (uint16_t *)(0xa5000000u + (*(volatile uint32_t *)0xa05f8050u & 0x7ffffcu));
    dbgio_write_str("net guard: an interrupt over another, the program is lost\n");
    for(int i = 0; i < 640 * 480; ++i)
        screen[i] = 0;
    for(int i = 0; i < 2; ++i)
        bfont_draw_str(screen + 640 * (200 + 30 * i) + 120, 640, true, say[i]);
    for(int fields = 0; fields < 240; ++fields) { /* no clock without interrupts */
        while((*(volatile uint32_t *)0xa05f810cu & 0x3ff) != 0)
            ;
        while((*(volatile uint32_t *)0xa05f810cu & 0x3ff) == 0)
            ;
    }
    arch_reboot();
}

/* It looks for interrupts before each piece between two jumps, when the cycles
 * of that piece end its slice: so the first one is as short as it can be, and
 * after it another may come anywhere and finds all as it was. */
__asm__(
".macro VECTOR at\n"
"    mov.l 1f,r1\n"
"    stc spc,r2\n"
"    mov.l r2,@r1\n"
"    stc ssr,r2\n"
"    mov.l r2,@(4,r1)\n"
"    mov.l 2f,r0\n"
"    jmp @r0\n"
"    nop\n"
".align 2\n"
"1: .long _guard_kept\n"
"2: .long _irq_vma_table+\\at\n"
".endm\n"
".text\n"
".align 5\n"
".globl _dc_net_guard_table\n"
"_dc_net_guard_table:\n"
".org _dc_net_guard_table+0x100\n"
"    VECTOR 0x100\n"
".org _dc_net_guard_table+0x400\n"
"    VECTOR 0x400\n"
".org _dc_net_guard_table+0x600\n"
/* r15 waits in SGR. A frame: r0, SGR, SPC, SSR, r1, r2, r3, SPC and SSR to put back. */
"    mov.l 1f,r15\n"
"    mov.l @r15,r15\n"
"    add #-20,r15\n"
"    stc.l ssr,@-r15\n"
"    stc.l spc,@-r15\n"
"    stc.l sgr,@-r15\n"
"    mov.l r0,@-r15\n"
"    mov.l 1f,r0\n"
"    mov.l r15,@r0\n"
"    bra 9f\n"
"    nop\n"
"9:\n"
"    mov.l r1,@(16,r15)\n"
"    mov.l r2,@(20,r15)\n"
"    mov.l r3,@(24,r15)\n"
"    mov.l @(12,r15),r1\n"
"    mov.l @(8,r15),r0\n"
"    mov.l 2f,r2\n"
"    cmp/eq r0,r2\n"
"    bt _guard_lost\n"
"    mov.l @(8,r15),r0\n"
"    mov.l 2f,r2\n"
"    sub r2,r0\n"
"    shlr8 r0\n"
"    shlr r0\n"
"    tst r0,r0\n"
"    bt _guard_own\n"
"    mov.l @(8,r15),r0\n"
"    mov.l 3f,r2\n"
"    sub r2,r0\n"
"    shlr8 r0\n"
"    tst r0,r0\n"
"    bt _guard_out\n"
"    mov r1,r2\n"
"    shll2 r2\n"
"    shll r2\n"
"    shll r2\n"
"    bt _guard_in\n"
"    mov r1,r0\n"
"    shlr2 r0\n"
"    shlr2 r0\n"
"    and #15,r0\n"
"    cmp/eq #15,r0\n"
"    bt _guard_plain\n"
/* One that is true, to KOS as if nothing had been here. */
"    mov.l 5f,r2\n"
"    mov.l @(8,r15),r0\n"
"    mov.l r0,@r2\n"
"    mov.l r1,@(4,r2)\n"
"    ldc r0,spc\n"
"    ldc r1,ssr\n"
"    mov r15,r0\n"
"    add #36,r0\n"
"    mov.l 1f,r2\n"
"    mov.l r0,@r2\n"
"    mov.l 4f,r0\n"
"    mov.l @(4,r15),r15\n"
"    jmp @r0\n"
"    nop\n"
".align 2\n"
"1: .long _guard_frame\n"
"2: .long _dc_net_guard_table+0x600\n"
"3: .long _irq_force_return+8\n"
"4: .long _irq_vma_table+0x600\n"
"5: .long _guard_kept\n"
"_guard_lost:\n"
"    mov.l 1f,r15\n"
"    mov.l 2f,r0\n"
"    jmp @r0\n"
"    nop\n"
".align 2\n"
"1: .long _guard_frames\n"
"2: .long _dc_net_guard_lost\n"
/* To this code itself, that keeps in its frame all that it needs. */
"_guard_own:\n"
"    mov.l 8f,r2\n"
"    bra 1f\n"
"    nop\n"
/* To any code that had the interrupts off. */
"_guard_plain:\n"
"    mov.l 7f,r2\n"
"1:\n"
"    mov.l @r2,r0\n"
"    add #1,r0\n"
"    mov.l r0,@r2\n"
"    bra 2f\n"
"    nop\n"
"2:\n"
"    mov.l 6f,r0\n"
"    mov r15,r1\n"
"    add #36,r1\n"
"    mov.l r1,@r0\n"
"    mov.l @(8,r15),r0\n"
"    ldc r0,spc\n"
"    mov.l @(12,r15),r0\n"
"    ldc r0,ssr\n"
"    mov.l @r15,r0\n"
"    mov.l @(16,r15),r1\n"
"    mov.l @(20,r15),r2\n"
"    mov.l @(24,r15),r3\n"
"    mov.l @(4,r15),r15\n"
"    rte\n"
"    nop\n"
/* To KOS on its way out, that has SPC and SSR ready from the context. */
"_guard_out:\n"
"    mov.l 9f,r2\n"
"    mov.l @r2,r2\n"
"    mov.l @r2,r0\n"
"    mov.l r0,@(28,r15)\n"
"    mov.l @(24,r2),r0\n"
"    bra 3f\n"
"    mov.l r0,@(32,r15)\n"
/* To KOS on its way in, that has not saved them yet. */
"_guard_in:\n"
"    mov.l 5f,r2\n"
"    mov.l @r2,r0\n"
"    mov.l r0,@(28,r15)\n"
"    mov.l @(4,r2),r0\n"
"    mov.l r0,@(32,r15)\n"
"3:\n"
"    mov.l 7f,r2\n"
"    mov.l @r2,r0\n"
"    add #1,r0\n"
"    mov.l r0,@r2\n"
"    bra 4f\n"
"    nop\n"
/* It does not use r3 in either, and its next SR brings back the rest. */
"4:\n"
"    mov.l 6f,r0\n"
"    mov r15,r1\n"
"    add #36,r1\n"
"    mov.l r1,@r0\n"
"    mov.l @(28,r15),r0\n"
"    ldc r0,spc\n"
"    mov.l @(32,r15),r0\n"
"    ldc r0,ssr\n"
"    mov.l @(12,r15),r0\n"
"    shlr r0\n"
"    mov.l @(8,r15),r3\n"
"    mov.l @r15,r0\n"
"    mov.l @(16,r15),r1\n"
"    mov.l @(20,r15),r2\n"
"    mov.l @(4,r15),r15\n"
"    jmp @r3\n"
"    nop\n"
".align 2\n"
"5: .long _guard_kept\n"
"6: .long _guard_frame\n"
"7: .long _dc_net_guard_back\n"
"8: .long _dc_net_guard_nested\n"
"9: .long _irq_srt_addr\n"
/* Nothing of others in what is taken for its own. */
".org _dc_net_guard_table+0x800\n"
".data\n"
".align 2\n"
".globl _dc_net_guard_back\n"
"_dc_net_guard_back: .long 0\n"
".globl _dc_net_guard_nested\n"
"_dc_net_guard_nested: .long 0\n"
/* SPC and SSR of the interrupt under way, for the one that comes on top. */
"_guard_kept: .long 0,0\n"
"_guard_frame: .long _guard_frames\n"
".space 1024\n"
"_guard_frames: .long 0\n"
".text\n");
