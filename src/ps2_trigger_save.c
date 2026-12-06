#include "ps2_scenario.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const uint8_t *data;
    size_t size, pos;
    int failed;
} trigger_reader_t;

typedef struct {
    uint8_t *data;
    size_t size, pos;
    int failed;
} trigger_writer_t;

static void take(trigger_reader_t *r, void *out, size_t size) {
    if(r->failed)
        return;
    if(size > r->size - r->pos) {
        r->failed = 1;
        return;
    }
    if(size != 0)
        memcpy(out, r->data + r->pos, size);
    r->pos += size;
}

static uint32_t read_word(trigger_reader_t *r) {
    uint8_t b[4] = {0};
    take(r, b, sizeof b);
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 |
           (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static int32_t read_signed(trigger_reader_t *r) {
    uint32_t word = read_word(r);
    int32_t value;
    memcpy(&value, &word, sizeof value);
    return value;
}

static void *read_array(trigger_reader_t *r, int32_t count, size_t element,
                         size_t minimum_bytes) {
    void *result;
    if(r->failed)
        return NULL;
    if(count < 0 || (size_t)count > (r->size - r->pos) / minimum_bytes ||
       (size_t)count > SIZE_MAX / element) {
        r->failed = 1;
        return NULL;
    }
    if(count == 0)
        return NULL;
    result = calloc((size_t)count, element);
    if(result == NULL)
        r->failed = 1;
    return result;
}

static char *read_string(trigger_reader_t *r) {
    int32_t length = read_signed(r);
    char *text = read_array(r, length, 1, 1);
    if(text != NULL) {
        take(r, text, (size_t)length);
        if(text[length - 1] != '\0')
            r->failed = 1;
    }
    return text;
}

static int32_t *read_indices(trigger_reader_t *r, int32_t count) {
    int32_t *indices = read_array(r, count, sizeof *indices, 4);
    for(int32_t i = 0; indices != NULL && i < count && !r->failed; ++i)
        indices[i] = read_signed(r);
    return indices;
}

static int valid_order(const int32_t *order, int32_t count) {
    uint8_t *seen;
    if(count < 0)
        return 0;
    if(order == NULL || count == 0)
        return 1;
    seen = calloc((size_t)count, 1);
    if(seen == NULL)
        return 0;
    for(int32_t i = 0; i < count; ++i) {
        if(order[i] < 0 || order[i] >= count || seen[order[i]]) {
            free(seen);
            return 0;
        }
        seen[order[i]] = 1;
    }
    free(seen);
    return 1;
}

void ps2_scn_triggers_release(ps2_scn_triggers_t *s) {
    if(s == NULL)
        return;
    for(int32_t i = 0; s->triggers != NULL && i < s->count; ++i) {
        ps2_scn_trigger_t *t = &s->triggers[i];
        for(int32_t j = 0; t->effects != NULL && j < t->effect_count; ++j) {
            free(t->effects[j].selected);
            free(t->effects[j].text);
            free(t->effects[j].sound);
        }
        free(t->effects);
        free(t->conditions);
        free(t->effect_order);
        free(t->condition_order);
        free(t->name);
        free(t->description);
    }
    free(s->triggers);
    free(s->order);
    memset(s, 0, sizeof *s);
}

static void read_params(trigger_reader_t *r, int32_t *params, int capacity) {
    int32_t count = read_signed(r);
    if(r->failed || count < 0 || (size_t)count > (r->size - r->pos) / 4) {
        r->failed = 1;
        return;
    }
    for(int i = 0; i < capacity; ++i)
        params[i] = i < count ? read_signed(r) : -1;
    if(count > capacity)
        r->pos += (size_t)(count - capacity) * 4;
}

int ps2_scn_triggers_decode(const uint8_t *data, size_t size,
                             ps2_scn_triggers_t *out, size_t *consumed) {
    ps2_scn_triggers_t parsed = {0};
    trigger_reader_t r = {.data = data, .size = size};
    uint64_t version;
    if(data == NULL || out == NULL || consumed == NULL)
        goto failed;
    _Static_assert(sizeof(double) == sizeof(uint64_t), "native binary64 required");
    version = read_word(&r);
    version |= (uint64_t)read_word(&r) << 32;
    memcpy(&parsed.version, &version, sizeof version);
    take(&r, &parsed.f04, 1);
    parsed.count = read_signed(&r);
    parsed.triggers = read_array(&r, parsed.count, sizeof *parsed.triggers, 38);
    for(int32_t i = 0; i < parsed.count && !r.failed; ++i) {
        ps2_scn_trigger_t *t = &parsed.triggers[i];
        t->enabled = read_signed(&r);
        take(&r, &t->looping, 1);
        t->f10 = read_signed(&r);
        take(&r, &t->f05, 1);
        t->f08 = read_signed(&r);
        t->f38 = read_signed(&r);
        t->description = read_string(&r);
        t->name = read_string(&r);
        t->effect_count = read_signed(&r);
        t->effects = read_array(&r, t->effect_count, sizeof *t->effects, 20);
        for(int32_t j = 0; j < t->effect_count && !r.failed; ++j) {
            ps2_scn_effect_t *e = &t->effects[j];
            e->index = j;
            e->type = read_signed(&r);
            read_params(&r, e->param, PS2_SCN_EFFECT_PARAMS);
            e->text = read_string(&r);
            e->sound = read_string(&r);
            if(e->param[4] > 0)
                e->selected = read_indices(&r, e->param[4]);
        }
        t->effect_order = read_indices(&r, t->effect_count);
        t->condition_count = read_signed(&r);
        t->conditions = read_array(&r, t->condition_count, sizeof *t->conditions, 12);
        for(int32_t j = 0; j < t->condition_count && !r.failed; ++j) {
            ps2_scn_condition_t *c = &t->conditions[j];
            c->index = j;
            c->type = read_signed(&r);
            read_params(&r, c->param, PS2_SCN_COND_PARAMS);
        }
        t->condition_order = read_indices(&r, t->condition_count);
        if(!r.failed && (!valid_order(t->effect_order, t->effect_count) ||
                         !valid_order(t->condition_order, t->condition_count)))
            r.failed = 1;
    }
    parsed.order = read_indices(&r, parsed.count);
    if(r.failed || !valid_order(parsed.order, parsed.count))
        goto failed;
    ps2_scn_triggers_release(out);
    *out = parsed;
    *consumed = r.pos;
    return 0;
failed:
    ps2_scn_triggers_release(&parsed);
    fprintf(stderr, "ps2 trigger save: invalid, truncated or unallocatable trigger block\n");
    return -1;
}

static void emit(trigger_writer_t *w, const void *data, size_t size) {
    if(w->failed)
        return;
    if(size > SIZE_MAX - w->pos ||
       (w->data != NULL && size > w->size - w->pos)) {
        w->failed = 1;
        return;
    }
    if(w->data != NULL && size != 0)
        memcpy(w->data + w->pos, data, size);
    w->pos += size;
}

static void write_word(trigger_writer_t *w, uint32_t value) {
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8),
                        (uint8_t)(value >> 16), (uint8_t)(value >> 24)};
    emit(w, bytes, sizeof bytes);
}

static void write_string(trigger_writer_t *w, const char *text) {
    size_t length = text != NULL ? strlen(text) + 1 : 0;
    if(length > INT32_MAX) {
        w->failed = 1;
        return;
    }
    write_word(w, (uint32_t)length);
    emit(w, text, length);
}

static void write_order(trigger_writer_t *w, const int32_t *order, int32_t count) {
    if(!valid_order(order, count)) {
        w->failed = 1;
        return;
    }
    for(int32_t i = 0; i < count && !w->failed; ++i)
        write_word(w, (uint32_t)(order != NULL ? order[i] : i));
}

static void write_block(trigger_writer_t *w, const ps2_scn_triggers_t *s) {
    uint64_t version;
    memcpy(&version, &s->version, sizeof version);
    write_word(w, (uint32_t)version);
    write_word(w, (uint32_t)(version >> 32));
    emit(w, &s->f04, 1);
    write_word(w, (uint32_t)s->count);
    if(s->count < 0 || (s->count > 0 && s->triggers == NULL)) {
        w->failed = 1;
        return;
    }
    for(int32_t i = 0; i < s->count && !w->failed; ++i) {
        const ps2_scn_trigger_t *t = &s->triggers[i];
        if(t->effect_count < 0 || t->condition_count < 0 ||
           (t->effect_count > 0 && t->effects == NULL) ||
           (t->condition_count > 0 && t->conditions == NULL)) {
            w->failed = 1;
            return;
        }
        write_word(w, (uint32_t)t->enabled);
        emit(w, &t->looping, 1);
        write_word(w, (uint32_t)t->f10);
        emit(w, &t->f05, 1);
        write_word(w, (uint32_t)t->f08);
        write_word(w, (uint32_t)t->f38);
        write_string(w, t->description);
        write_string(w, t->name);
        write_word(w, (uint32_t)t->effect_count);
        for(int32_t j = 0; j < t->effect_count && !w->failed; ++j) {
            const ps2_scn_effect_t *e = &t->effects[j];
            write_word(w, (uint32_t)e->type);
            write_word(w, PS2_SCN_EFFECT_PARAMS);
            for(int k = 0; k < PS2_SCN_EFFECT_PARAMS; ++k)
                write_word(w, (uint32_t)e->param[k]);
            write_string(w, e->text);
            write_string(w, e->sound);
            if(e->param[4] > 0 && e->selected == NULL) {
                w->failed = 1;
                return;
            }
            for(int32_t k = 0; k < e->param[4] && !w->failed; ++k)
                write_word(w, (uint32_t)e->selected[k]);
        }
        write_order(w, t->effect_order, t->effect_count);
        write_word(w, (uint32_t)t->condition_count);
        for(int32_t j = 0; j < t->condition_count && !w->failed; ++j) {
            const ps2_scn_condition_t *c = &t->conditions[j];
            write_word(w, (uint32_t)c->type);
            write_word(w, PS2_SCN_COND_PARAMS);
            for(int k = 0; k < PS2_SCN_COND_PARAMS; ++k)
                write_word(w, (uint32_t)c->param[k]);
        }
        write_order(w, t->condition_order, t->condition_count);
    }
    write_order(w, s->order, s->count);
}

int ps2_scn_triggers_encode(const ps2_scn_triggers_t *s,
                             uint8_t **data, size_t *size) {
    trigger_writer_t w = {0};
    uint8_t *buffer;
    if(s == NULL || data == NULL || size == NULL)
        goto failed;
    write_block(&w, s);
    if(w.failed)
        goto failed;
    buffer = malloc(w.pos);
    if(buffer == NULL)
        goto failed;
    w.data = buffer;
    w.size = w.pos;
    w.pos = 0;
    write_block(&w, s);
    if(w.failed || w.pos != w.size) {
        free(buffer);
        goto failed;
    }
    *data = buffer;
    *size = w.pos;
    return 0;
failed:
    fprintf(stderr, "ps2 trigger save: invalid or unallocatable trigger serialization\n");
    return -1;
}
