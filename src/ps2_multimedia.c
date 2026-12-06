#include "ps2_multimedia.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ps2_campaign.h"
#include "ps2_ui.h"

#define OVERLAY_BASE 0x1D98000u

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static const uint8_t *at(const uint8_t *image, size_t size, uint32_t address,
                          size_t length) {
    if(address < OVERLAY_BASE || address - OVERLAY_BASE > size ||
       length > size - (address - OVERLAY_BASE))
        return NULL;
    return image + address - OVERLAY_BASE;
}

/* LUI followed by ADDIU, including a signed low half, as compiled in all
 * five original overlays. Validate opcodes instead of assuming EN offsets. */
static uint32_t address_pair(const uint8_t *image, size_t size, size_t hi, size_t lo) {
    uint32_t a, b;
    if(hi + 4 > size || lo + 4 > size)
        return 0;
    a = rd32(image + hi);
    b = rd32(image + lo);
    if((a >> 26) != 15 || (b >> 26) != 9 ||
       ((a >> 16) & 31u) != ((b >> 21) & 31u))
        return 0;
    return ((a & 0xFFFFu) << 16) + (uint32_t)(int32_t)(int16_t)b;
}

static int number(char **cursor, int *out) {
    char *end;
    long value;
    while(**cursor == ' ' || **cursor == '\t')
        ++*cursor;
    errno = 0;
    value = strtol(*cursor, &end, 10);
    if(end == *cursor || errno != 0 || value < INT_MIN || value > INT_MAX)
        return -1;
    *out = (int)value;
    *cursor = end;
    return 0;
}

static int parse_line(ps2_multimedia_t *data, char *line) {
    static const char *const types[] = {"TEXT", "PICT", "SND", "WND", "MULT"};
    ps2_multimedia_event_t *e = &data->events[data->count];
    char *p = line, *type, *quote;
    int values[7], colors[3], kind;
    while(*p == ' ' || *p == '\t' || *p == '\r')
        ++p;
    if(*p == 0 || *p == ';' || *p == '#')
        return 0;
    if(number(&p, &e->id) < 0)
        return -1;
    while(*p == ' ' || *p == '\t')
        ++p;
    type = p;
    while(*p != 0 && *p != ' ' && *p != '\t')
        ++p;
    if(*p == 0)
        return -1;
    *p++ = 0;
    for(kind = 0; kind < 5; ++kind)
        if(strcmp(type, types[kind]) == 0)
            break;
    if(kind == 5)
        return -1;
    for(int i = 0; i < 7; ++i)
        if(number(&p, &values[i]) < 0)
            return -1;
    while(*p == ' ' || *p == '\t')
        ++p;
    if(*p++ != '"')
        return -1;
    e->text = p;
    quote = strchr(p, '"');
    if(quote == NULL)
        return -1;
    *quote = 0;
    p = quote + 1;
    for(int i = 0; i < 3; ++i)
        if(number(&p, &colors[i]) < 0 || colors[i] < 0 || colors[i] > 255)
            return -1;
    while(*p == ' ' || *p == '\t' || *p == '\r')
        ++p;
    /* Native token 14 commits the record without inspecting its text;
     * the original EN Wallace 2 PICT record has an extra "w" here. */
    if(*p != 0) {
        while(*p != 0 && *p != ' ' && *p != '\t' && *p != '\r')
            ++p;
        while(*p == ' ' || *p == '\t' || *p == '\r')
            ++p;
    }
    if(*p != 0 || values[0] < INT16_MIN || values[0] > INT16_MAX ||
       values[1] < INT16_MIN || values[1] > INT16_MAX ||
       values[2] < 0 || values[2] > UINT16_MAX ||
       values[3] < 0 || values[3] > UINT16_MAX ||
       values[4] < 0 || values[5] < 0)
        return -1;
    e->kind = kind;
    e->x = values[0];
    e->y = values[1] - 16;
    e->width = values[2];
    e->height = values[3];
    if((int64_t)e->x + e->width - 1 > 640)
        e->width = 640 - e->x;
    if((int64_t)values[1] + e->height - 1 > 448)
        e->height = 448 - values[1];
    e->start = (uint32_t)values[4];
    e->duration = (uint32_t)values[5];
    e->frame = values[6];
    e->color = (uint32_t)colors[0] | (uint32_t)colors[1] << 8 |
               (uint32_t)colors[2] << 16;
    if(e->color == 0)
        e->color = data->text_color;
    if(kind == PS2_MULT_TEXT || kind == PS2_MULT_PICTURE) {
        if(e->duration < 500)
            return -1;
        e->duration -= 500;
    } else if(kind == PS2_MULT_WINDOW)
        data->end = e->duration;
    ++data->count;
    return 0;
}

void ps2_multimedia_release(ps2_multimedia_t *data) {
    if(data != NULL) {
        free(data->events);
        free(data->script);
        memset(data, 0, sizeof *data);
    }
}

int ps2_multimedia_load(ps2_multimedia_t *out, const char *path,
                        int campaign, int scenario) {
    ps2_multimedia_t data = {0};
    uint8_t *image = NULL, *theme = NULL;
    const uint8_t *p, *table, *sounds;
    FILE *f = NULL;
    long length;
    size_t size, theme_size, capacity = 1;
    uint32_t address, table_address, blob_address, script_size, script_offset;
    int slot = campaign == 8 ? 4 : campaign - 1;
    int index, ok = 0;
    char *line;
    if(out == NULL || path == NULL || slot < 0 || slot > 4 ||
       (campaign != 8 && campaign > 4) || scenario < 1 ||
       scenario > (campaign == 8 ? 7 : 6))
        goto done;
    index = slot * 6 + scenario - 1;
    f = fopen(path, "rb");
    if(f == NULL || fseek(f, 0, SEEK_END) != 0 ||
       (length = ftell(f)) < 0x2000 || length > 1024 * 1024 ||
       fseek(f, 0, SEEK_SET) != 0)
        goto done;
    size = (size_t)length;
    image = malloc(size);
    if(image == NULL || fread(image, 1, size, f) != size)
        goto done;
    table_address = address_pair(image, size, 0x1764, 0x1768);
    blob_address = address_pair(image, size, 0x176C, 0x1774);
    table = at(image, size, table_address, 31 * 8);
    if(table == NULL)
        goto done;
    script_size = rd32(table + index * 8);
    script_offset = rd32(table + index * 8 + 4);
    if(script_size == 0 || blob_address > UINT32_MAX - script_offset)
        goto done;
    p = at(image, size, blob_address + script_offset, script_size);
    if(p == NULL || script_size == UINT32_MAX)
        goto done;
    data.script = malloc((size_t)script_size + 1);
    if(data.script == NULL)
        goto done;
    memcpy(data.script, p, script_size);
    data.script[script_size] = 0;
    address = address_pair(image, size, 0x1DC, 0x1E0);
    p = at(image, size, address + (uint32_t)campaign * 4, 4);
    if(p == NULL)
        goto done;
    p = at(image, size, rd32(p) + (uint32_t)(scenario - 1) * 4, 4);
    if(p == NULL)
        goto done;
    data.pictures_resource = rd32(p);
    address = address_pair(image, size, 0x220, 0x224);
    p = at(image, size, address + (uint32_t)campaign, 1);
    if(p == NULL)
        goto done;
    data.background_resource = *p + 1u;
    p = ps2_ui_ptr(0x391DE0u + (uint32_t)slot * 4, 4);
    if(p == NULL)
        goto done;
    data.palette_resource = rd32(p);
    theme = ps2_campaign_load_resource(data.background_resource - 1, &theme_size);
    if(theme == NULL)
        goto done;
    data.text_color = UINT32_MAX;
    for(size_t i = 0; i + 12 < theme_size; ++i)
        if(memcmp(theme + i, "text_color1 ", 12) == 0) {
            unsigned r, g, b;
            char text[64];
            size_t n = theme_size - i < sizeof text - 1 ? theme_size - i : sizeof text - 1;
            memcpy(text, theme + i, n);
            text[n] = 0;
            if(sscanf(text, "text_color1 %u %u %u", &r, &g, &b) != 3 ||
               r > 255 || g > 255 || b > 255)
                goto done;
            data.text_color = r | g << 8 | b << 16;
            break;
        }
    if(data.text_color == UINT32_MAX)
        goto done;
    for(uint32_t i = 0; i < script_size; ++i)
        capacity += data.script[i] == '\n';
    data.events = calloc(capacity, sizeof *data.events);
    if(data.events == NULL)
        goto done;
    for(line = data.script; line != NULL;) {
        char *next = strchr(line, '\n');
        if(next != NULL)
            *next++ = 0;
        if(parse_line(&data, line) < 0)
            goto done;
        line = next;
    }
    address = address_pair(image, size, 0x8E4, 0x8EC);
    sounds = at(image, size, address, 62 * 4);
    if(sounds == NULL || data.end == 0)
        goto done;
    for(size_t i = 0; i < data.count; ++i) {
        ps2_multimedia_event_t *e = &data.events[i];
        if(e->kind != PS2_MULT_SOUND)
            continue;
        for(unsigned j = 0; j < 62; ++j) {
            uint32_t a = rd32(sounds + j * 4);
            p = at(image, size, a, 1);
            if(p == NULL || memchr(p, 0, size - (a - OVERLAY_BASE)) == NULL)
                goto done;
            if(strcasecmp(e->text, (const char *)p) == 0) {
                e->cue = (uint16_t)(0x3018 + j);
                break;
            }
        }
        if(e->cue == 0)
            goto done;
    }
    *out = data;
    memset(&data, 0, sizeof data);
    ok = 1;
done:
    if(f != NULL)
        fclose(f);
    free(image);
    free(theme);
    ps2_multimedia_release(&data);
    if(!ok)
        fprintf(stderr, "ps2_multimedia: invalid/unavailable original overlay %s (campaign %d/%d)\n",
                path != NULL ? path : "(null)", campaign, scenario);
    return ok ? 0 : -1;
}

int ps2_multimedia_visible(const ps2_multimedia_event_t *e) {
    return e != NULL && (e->kind == PS2_MULT_TEXT || e->kind == PS2_MULT_PICTURE) &&
           e->state >= 1 && e->state <= 3;
}

int ps2_multimedia_update(ps2_multimedia_t *data, uint32_t time) {
    for(size_t i = 0; i < data->count; ++i) {
        ps2_multimedia_event_t *e = &data->events[i];
        uint64_t end = (uint64_t)e->start + e->duration;
        if(e->kind == PS2_MULT_SOUND)
            continue;
        if(time >= e->start && e->state == 0) {
            e->state = e->kind <= PS2_MULT_PICTURE ? 1 : 2;
            e->fade = 0;
        }
        if(time >= end && (e->state == 1 || e->state == 2)) {
            e->state = e->kind <= PS2_MULT_PICTURE ? 3 : 4;
            e->fade = 100;
        }
        if(e->state == 1 && e->fade > 0)
            e->fade = (int)(((uint64_t)(time - e->start) * 10 / 400) * 10 + 1);
        if(e->state == 3 && e->fade < 100)
            e->fade = (uint64_t)time >= end + 400 ? 0
                : 99 - (int)(((time - end) * 10 / 400) * 10);
    }
    return time > data->end;
}

void ps2_multimedia_presented(ps2_multimedia_event_t *e) {
    if(e->state == 1)
        e->fade = 1;
    else if(e->state == 3) {
        if(e->fade == 100)
            e->fade = 99;
        if(e->fade < 1)
            e->state = 4;
    }
}

uint32_t ps2_multimedia_advance(const ps2_multimedia_t *data, uint32_t time) {
    uint32_t next = 0;
    for(size_t i = 0; i < data->count; ++i) {
        const ps2_multimedia_event_t *e = &data->events[i];
        uint64_t end = (uint64_t)e->start + e->duration;
        if(e->kind == PS2_MULT_TEXT && (uint64_t)time >= (uint64_t)e->start + 1000 &&
           time <= end && (next == 0 || end < next))
            next = (uint32_t)end;
    }
    return next != 0 ? next : time;
}
