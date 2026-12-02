#include "ps2_event.h"

#include <stdio.h>
#include <string.h>

static int event_error(const char *message) {
    fprintf(stderr, "ps2_event: %s\n", message);
    return -1;
}

static int pool_valid(const ps2_event_view_t *view) {
    return view != NULL && view->pool != NULL &&
        view->pool_capacity >= PS2_EVENT_POOL_COUNT;
}

static int pool_contains(const ps2_event_view_t *view, const ps2_event_t *event) {
    size_t i;
    for(i = 0; i < PS2_EVENT_POOL_COUNT; ++i)
        if(event == &view->pool[i])
            return 1;
    return 0;
}

int ps2_func_27B6B0(const ps2_event_view_t *view, ps2_event_t **result) {
    size_t i;
    if(!pool_valid(view) || result == NULL)
        return event_error("invalid func_27B6B0 pool/output");
    *result = NULL;
    for(i = 0; i < PS2_EVENT_POOL_COUNT; ++i)
        if(view->pool[i].timestamp == 0) {
            *result = &view->pool[i];
            break;
        }
    return 1;
}

int ps2_func_27B950(const ps2_event_view_t *view, ps2_event_t *event) {
    ps2_event_t *node, *previous, *selected = NULL, *predecessor;
    size_t traversed = 0;
    unsigned count = 0, examined = 0;
    float greatest = 0.0f;
    if(!pool_valid(view) || view->head == NULL || !pool_contains(view, event))
        return event_error("invalid func_27B950 pool/head/event");
    for(node = *view->head; node != NULL; node = node->next) {
        if(++traversed > PS2_EVENT_POOL_COUNT || !pool_contains(view, node))
            return event_error("invalid/unterminated func_27B950 list");
        if(node->kind == 11)
            ++count;
    }
    event->value = 1.0f;
    if(count < 4)
        return 1;

    previous = predecessor = *view->head;
    for(node = *view->head; node != NULL && examined < 3; node = node->next) {
        if(node->kind == 11) {
            ++examined;
            if(node->y < event->y) {
                float difference = event->y - node->y;
                if(!(difference <= greatest)) {
                    predecessor = previous;
                    greatest = difference;
                    selected = node;
                }
            }
        }
        previous = node;
    }
    if(selected != NULL) {
        predecessor->next = selected->next;
        memset(selected, 0, sizeof(*selected));
        return 1;
    }
    *view->head = event->next;
    memset(event, 0, sizeof(*event));
    return 0;
}

int ps2_func_27B700(const ps2_event_view_t *view, uint32_t kind,
                    float x, float y, uint32_t argument) {
    ps2_event_t *event;
    float value;
    if(view == NULL || view->gate == NULL)
        return event_error("missing func_27B700 owner gate");
    if(*view->gate <= 0)
        return 0;
    if(ps2_func_27B6B0(view, &event) < 0)
        return -1;
    if(event == NULL)
        return 0;
    memset(event, 0, sizeof(*event));
    if(view->head == NULL)
        return event_error("missing func_27B700 owner head");
    event->next = *view->head;
    event->gate = *view->gate;
    if(view->world_time == NULL)
        return event_error("missing func_27B700 actual world time");
    event->timestamp = *view->world_time;
    event->kind = (uint8_t)kind;
    event->x = x;
    event->y = y;
    if(argument < UINT32_C(0x80000000))
        value = (float)(int32_t)argument;
    else {
        value = (float)(int32_t)((argument >> 1) | (argument & 1));
        value = value + value;
    }
    event->value = value;
    *view->head = event;
    if(event->kind == 11)
        if(ps2_func_27B950(view, event) < 0)
            return -1;
    return 1;
}
