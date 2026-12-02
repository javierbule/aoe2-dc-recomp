/* Genuine SLES-50282 AGE2.ELF leaf decompilations & CodeWarrior <-> GCC Itanium ABI bridge. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "ps2_math.h"

#define memset ps2_decl_memset
#include "base_list.h"
#undef memset

/* Backing storage for upstream src/core/base_list.cpp (FreeNode binary-searches 0..4200). */
ListNode s_node_pool[4201];
void *__vt__8BaseList = 0;

/* Static 64-slot arena (stride 136, in-use byte at +0x40) matching 0x366AF0 binary search. */
static uint8_t s_pool_366af0[64][136];

extern "C" {

/* 0x1522C0: lwl/lwr + swl/swr 4-byte unaligned copy */
void func_001522C0(void *dst, const void *src) {
    memcpy(dst, src, 4);
}
void func_1522C0(void *dst, const void *src) {
    memcpy(dst, src, 4);
}

/* 0x123350: Metrowerks IEEE-754 float -> int32 with saturation */
int func_00123350(float x) {
    return ps2_func_123350(x);
}
int func_123350(float x) {
    return func_00123350(x);
}

/* 0x117AF8: R5900 128-bit quadword memcpy */
void *func_00117AF8(void *dst, const void *src, size_t n) {
    return memcpy(dst, src, n);
}
void *func_117AF8(void *dst, const void *src, size_t n) {
    return memcpy(dst, src, n);
}

/* 0x26AD20: test uint16_t flag mask at +0x3E */
int func_0026AD20(void *self, int mask) {
    uint16_t flags;
    memcpy(&flags, (const char *)self + 0x3E, sizeof(flags));
    return (flags & (uint16_t)mask) != 0 ? 1 : 0;
}
int func_26AD20(void *self, int mask) {
    return func_0026AD20(self, mask);
}

/* 0x26AD60: clear uint16_t flag mask at +0x3E */
void func_0026AD60(void *self, int mask) {
    uint16_t flags;
    memcpy(&flags, (const char *)self + 0x3E, sizeof(flags));
    flags = (uint16_t)(flags & ~(uint16_t)mask);
    memcpy((char *)self + 0x3E, &flags, sizeof(flags));
}
void func_26AD60(void *self, int mask) {
    func_0026AD60(self, mask);
}

/* 0x332E60: bounds-checked pointer table lookup (count at +0x9CF4, table at +0xB0) */
void *func_00332E60(void *self, int idx) {
    int count;
    void *entry;
    if (self == 0 || idx < 0)
        return 0;
    memcpy(&count, (const char *)self + 0x9CF4, sizeof(count));
    if (idx >= count)
        return 0;
    memcpy(&entry, (const char *)self + 0xB0 + (size_t)idx * sizeof(void *), sizeof(entry));
    return entry;
}
void *func_332E60(void *self, int idx) { return func_00332E60(self, idx); }
void *func_332e60(void *self, int idx) { return func_00332E60(self, idx); }

/* 0x366AF0: bounded binary search pool slot release (returns 0 if outside pool) */
int func_00366AF0(void *pool_ref, void *item) {
    int low = 0, high = 63;
    (void)pool_ref;
    while (low <= high) {
        int mid = (low + high) >> 1;
        void *slot = (void *)&s_pool_366af0[mid][0];
        if (item == slot) {
            s_pool_366af0[mid][0x40] = 0;
            return 1;
        }
        if ((uintptr_t)item < (uintptr_t)slot)
            high = mid - 1;
        else
            low = mid + 1;
    }
    return 0;
}
int func_366AF0(void *pool_ref, void *item) { return func_00366AF0(pool_ref, item); }
int func_366af0(void *pool_ref, void *item) { return func_00366AF0(pool_ref, item); }

/* ---- CodeWarrior C++ mangled symbol forwarders -> GCC Itanium BaseList methods ---- */

void Reset__8BaseListFi(BaseList *self, int val) { self->Reset(val); }
void Clear__8BaseListFv(BaseList *self) { self->Clear(); }
ListNode *AllocNode__8BaseListFv(BaseList *self) { return self->AllocNode(); }
void FreeNode__8BaseListFP8ListNode(BaseList *self, ListNode *n) { self->FreeNode(n); }
void Load__8BaseListFPv(BaseList *self, void *s) { self->Load(s); }
void Action__8BaseListFv(BaseList *self) { self->Action(); }
void Save__8BaseListFPv(BaseList *self, void *s) { self->Save(s); }
void Free__8BaseListFv(BaseList *self) { self->Free(); }

void DeleteHead__8BaseListFv(BaseList *self) { self->DeleteHead(); }
void func_139580(BaseList *self) { self->DeleteHead(); }
void func_00139580(BaseList *self) { self->DeleteHead(); }

void AddHead__8BaseListFPv(BaseList *self, void *item) { self->AddHead(item); }
void AddTail__8BaseListFPv(BaseList *self, void *item) { self->AddTail(item); }
void *RemoveHead__8BaseListFv(BaseList *self) { return self->RemoveHead(); }
void PushHead__8BaseListFPv(BaseList *self, void *item) { self->PushHead(item); }
int HasItems__8BaseListFv(BaseList *self) { return self->HasItems(); }
int Contains__8BaseListFi(BaseList *self, int type) { return self->Contains(type); }
void *GetHeadItem__8BaseListFv(BaseList *self) { return self->GetHeadItem(); }
void *FindItem__8BaseListFi(BaseList *self, int type) { return self->FindItem(type); }
int GetHeadItemField30__8BaseListFv(BaseList *self) { return self->GetHeadItemField30(); }
void Broadcast__8BaseListFi(BaseList *self, int msg) { self->Broadcast(msg); }
void Broadcast4__8BaseListFiii(BaseList *self, int a, int b, int c) { self->Broadcast4(a, b, c); }
int Update__8BaseListFv(BaseList *self) { return self->Update(); }
int Update2__8BaseListFv(BaseList *self) { return self->Update2(); }

/* Self-test entry point called from dc_kcet_hal.c / host tests. */
int dc_verify_abi_bridge(void) {
    BaseList *list = (BaseList *)calloc(1, sizeof(BaseList));
    WorldObj world;
    uint8_t dummy_u[0x80];
    uint32_t src_w = 0x12345678u, dst_w = 0u;
    int rc = -1;

    if (list == 0)
        return -1;
    func_001522C0(&dst_w, &src_w);
    if (dst_w != 0x12345678u)
        goto done;
    if (func_00123350(42.9f) != 42 || func_00123350(-17.8f) != -17)
        goto done;

    memset(dummy_u, 0, sizeof(dummy_u));
    *(uint16_t *)(dummy_u + 0x3E) = 0x0180u;
    if (func_0026AD20(dummy_u, 0x0080) != 1 || func_0026AD20(dummy_u, 0x0004) != 0)
        goto done;
    func_0026AD60(dummy_u, 0x0080);
    if (func_0026AD20(dummy_u, 0x0080) != 0 || func_0026AD20(dummy_u, 0x0100) != 1)
        goto done;

    memset(&world, 0, sizeof(world));
    world.field_39 = 1;
    Reset__8BaseListFi(list, 0);
    list->m_field4 = &world;
    if (HasItems__8BaseListFv(list) != 0)
        goto done;
    {
        ListNode *n = AllocNode__8BaseListFv(list);
        if (n == 0)
            goto done;
        n->item = dummy_u;
        n->next = 0;
        list->m_head = n;
        if (HasItems__8BaseListFv(list) != 1 || GetHeadItem__8BaseListFv(list) != dummy_u)
            goto done;
        if (RemoveHead__8BaseListFv(list) != dummy_u || HasItems__8BaseListFv(list) != 0)
            goto done;
    }
    rc = 0;
done:
    free(list);
    return rc;
}

} /* extern "C" */
