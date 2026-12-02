#include "ps2_event.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    ps2_event_t pool[PS2_EVENT_POOL_COUNT], *head;
    int32_t gate;
    uint32_t time;
    ps2_event_view_t view;
} fixture_t;

static void initialize(fixture_t *f) {
    memset(f, 0, sizeof(*f));
    f->gate = 7;
    f->time = UINT32_MAX;
    f->view = (ps2_event_view_t){
        &f->head, f->pool, PS2_EVENT_POOL_COUNT, &f->gate, &f->time
    };
}

static void link_events(fixture_t *f, size_t count) {
    size_t i;
    f->head = count == 0 ? NULL : f->pool;
    for(i = 0; i < count; ++i) {
        f->pool[i].kind = 11;
        f->pool[i].gate = -5;
        f->pool[i].timestamp = 1;
        f->pool[i].next = i + 1 == count ? NULL : &f->pool[i + 1];
    }
}

static void test_allocator_and_gates(void) {
    fixture_t f;
    ps2_event_t *found = NULL, saved[PS2_EVENT_POOL_COUNT];
    size_t i;
    initialize(&f);
    for(i = 0; i < PS2_EVENT_POOL_COUNT; ++i) {
        f.pool[i].timestamp = 1;
        f.pool[i].gate = 0;
    }
    memcpy(saved, f.pool, sizeof(saved));
    assert(ps2_func_27B6B0(&f.view, &found) == 1 && found == NULL);
    assert(ps2_func_27B700(&f.view, 1, 0, 0, 0) == 0);
    assert(memcmp(saved, f.pool, sizeof(saved)) == 0 && f.head == NULL);
    f.pool[35].timestamp = 0;
    f.pool[35].gate = -1;
    assert(ps2_func_27B6B0(&f.view, &found) == 1 && found == &f.pool[35]);
    assert(ps2_func_27B700(&f.view, 0x1234, -2.0f, 3.0f, UINT32_MAX) == 1);
    assert(f.head == &f.pool[35] && found->kind == 0x34);
    assert(found->timestamp == UINT32_MAX && found->gate == 7);
    assert(found->x == -2 && found->y == 3 && found->value == 4294967296.0f);
    assert(found->reserved[0] == 0 && found->reserved[1] == 0 &&
           found->reserved[2] == 0 && found->next == NULL);
    f.gate = 0;
    f.view.pool = NULL;
    f.view.head = NULL;
    f.view.world_time = NULL;
    assert(ps2_func_27B700(&f.view, 11, 0, 0, 0) == 0);
    f.gate = INT32_MIN;
    assert(ps2_func_27B700(&f.view, 12, 0, 0, 0) == 0);
}

static void test_pruning(void) {
    fixture_t f;
    ps2_event_t zero = {0};
    initialize(&f);
    link_events(&f, 3);
    f.pool[0].y = 10;
    f.pool[1].y = 0;
    f.pool[2].y = -100;
    assert(ps2_func_27B700(&f.view, 0x10B, 8, 20, 0x80000081u) == 1);
    assert(f.head == &f.pool[3] && f.head->kind == 11 && f.head->value == 1);
    assert(f.pool[0].next == &f.pool[2] && f.pool[2].timestamp == 1);
    assert(memcmp(&f.pool[1], &zero, sizeof(zero)) == 0);

    initialize(&f);
    link_events(&f, 4);
    f.pool[0].y = 10;
    f.pool[1].y = 0;
    f.pool[2].y = -100;
    f.pool[3].y = -1000;
    assert(ps2_func_27B700(&f.view, 0x20C, 0, 20, 99) == 1);
    assert(f.head == &f.pool[4] && f.head->kind == 12 && f.head->value == 99);
    assert(f.pool[2].next == &f.pool[3] && f.pool[2].timestamp == 1);
    assert(ps2_func_27B950(&f.view, f.head) == 1);
    assert(f.head->value == 1);
    assert(f.pool[1].next == &f.pool[3]);
    assert(memcmp(&f.pool[2], &zero, sizeof(zero)) == 0);

    initialize(&f);
    link_events(&f, 3);
    assert(ps2_func_27B700(&f.view, 11, 0, 0, 9) == 1);
    assert(f.head == &f.pool[0]);
    assert(memcmp(&f.pool[3], &zero, sizeof(zero)) == 0);
    assert(ps2_func_27B700(&f.view, 12, 0, NAN, 9) == 1);
    assert(isnan(f.head->y) && f.head->value == 9);

    initialize(&f);
    link_events(&f, 3);
    f.pool[0].y = f.pool[1].y = -1;
    f.pool[2].y = -100;
    assert(ps2_func_27B700(&f.view, 11, 0, 1, 9) == 1);
    assert(f.head == &f.pool[3] && f.head->next == &f.pool[1]);
    assert(memcmp(&f.pool[0], &zero, sizeof(zero)) == 0);
}

static void test_zero_time_and_errors(void) {
    fixture_t f;
    ps2_event_t *found;
    initialize(&f);
    f.time = 0;
    assert(ps2_func_27B700(&f.view, 1, 0, 0, 0) == 1);
    assert(ps2_func_27B6B0(&f.view, &found) == 1 && found == f.head);
    assert(ps2_func_27B700(&f.view, 2, 0, 0, 0) == 1);
    assert(f.head->next == f.head);
    assert(ps2_func_27B950(&f.view, f.head) == -1);
    initialize(&f);
    assert(ps2_func_27B700(NULL, 1, 0, 0, 0) == -1);
    assert(ps2_func_27B6B0(&f.view, NULL) == -1);
    f.view.pool_capacity = 35;
    assert(ps2_func_27B6B0(&f.view, &found) == -1);
    f.view.pool_capacity = 36;
    f.view.world_time = NULL;
    f.pool[0].kind = 99;
    assert(ps2_func_27B700(&f.view, 1, 0, 0, 0) == -1);
    assert(f.pool[0].kind == 0 && f.pool[0].gate == 7 && f.head == NULL);
    f.view.head = NULL;
    assert(ps2_func_27B950(&f.view, &f.pool[0]) == -1);
}

int main(void) {
    test_allocator_and_gates();
    test_pruning();
    test_zero_time_and_errors();
    puts("ps2_event_test: allocator/gates, low8, uint32 conversion, first-three "
         "pruning/ties/rejection, NaN, zero-time reuse and errors passed");
    return 0;
}
