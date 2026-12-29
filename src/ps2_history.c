#include "ps2_history.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The five overlays load at 1D98000, with the table at 1D99580 (a size and a
 * place for each row) and the texts at 1D99720. */
enum { OVERLAY_BASE = 0x1D98000, TABLE = 0x1580, TEXTS = 0x1720, TEXT_LIMIT = 32768 };

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

int ps2_history_has_text(int row) {
    return row >= 0 && row < PS2_HISTORY_ROWS && row != 13 && row != 32;
}

int ps2_history_open(ps2_history_t *history, const ps2_history_file_t *file) {
    uint8_t head[12], table[PS2_HISTORY_ROWS * 8];
    uint32_t end = 0;
    memset(history, 0, sizeof(*history));
    if(file->read(file->context, 0, head, sizeof head) != 0 || memcmp(head, "MWo3", 4) != 0 ||
       le32(head + 8) != OVERLAY_BASE ||
       file->read(file->context, TABLE, table, sizeof table) != 0) {
        fprintf(stderr, "history: this is not the original overlay\n");
        return -1;
    }
    for(int i = 0; i < PS2_HISTORY_ROWS; ++i) {
        const uint32_t size = le32(table + 8 * i), at = le32(table + 8 * i + 4);
        if((size != 0 && at != end) || size > TEXT_LIMIT || (size != 0) != ps2_history_has_text(i)) {
            fprintf(stderr, "history: wrong place of text %d\n", i);
            memset(history, 0, sizeof(*history));
            return -1;
        }
        history->at[i] = TEXTS + at;
        history->size[i] = size;
        end += size;
    }
    return 0;
}

char *ps2_history_text(const ps2_history_t *history, const ps2_history_file_t *file, int row) {
    char *text;
    if(!ps2_history_has_text(row) || history->size[row] == 0)
        return NULL;
    text = malloc(history->size[row]);
    if(text == NULL ||
       file->read(file->context, history->at[row], text, history->size[row]) != 0) {
        fprintf(stderr, "history: cannot read text %d\n", row);
        free(text);
        return NULL;
    }
    text[history->size[row] - 1] = '\0'; /* 1D990D0 writes over the last one too */
    return text;
}

int ps2_history_picture(ps2_history_picture_t *picture, const ps2_history_file_t *file,
                        uint32_t base, uint32_t size, int row) {
    uint8_t head[8], record[16];
    uint32_t at;
    size_t bytes;
    memset(picture, 0, sizeof(*picture));
    if(row < 0 || row >= PS2_HISTORY_ROWS || size < 8 + 16 * PS2_HISTORY_ROWS ||
       file->read(file->context, base, head, sizeof head) != 0 ||
       le16(head + 4) != PS2_HISTORY_ROWS || le16(head + 6) != 1 ||
       file->read(file->context, base + 8 + 16 * (uint32_t)row, record, sizeof record) != 0) {
        fprintf(stderr, "history: wrong drawings\n");
        return -1;
    }
    at = le32(record);
    picture->w = (int)le16(record + 8);
    picture->h = (int)le16(record + 10);
    picture->stride = (picture->w + 7) & ~7;
    bytes = (size_t)picture->stride * (size_t)picture->h;
    if(picture->w == 0 || picture->h == 0 || picture->w > 640 || picture->h > 448 ||
       at > size || bytes > size - at || (picture->px = malloc(bytes)) == NULL ||
       file->read(file->context, base + at, picture->px, bytes) != 0) {
        fprintf(stderr, "history: cannot read drawing %d\n", row);
        free(picture->px);
        memset(picture, 0, sizeof(*picture));
        return -1;
    }
    return 0;
}
