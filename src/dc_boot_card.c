#include "dc_boot_card.h"

#include <stdio.h>
#include <string.h>

#include "ps2_ui.h"

void dc_boot_card_open(dc_boot_card_t *c, const dc_boot_card_io_t *io, int system_blocks) {
    memset(c, 0, sizeof *c);
    c->io = io;
    c->system_blocks = system_blocks;
}

static void add(dc_boot_card_t *c, const char *before, const char *text) {
    size_t length = strlen(c->text);
    snprintf(c->text + length, sizeof c->text - length, "%s%s", before, text);
}

static void add_kb(dc_boot_card_t *c, const char *before, unsigned id, int blocks) {
    char line[160];
    snprintf(line, sizeof line, ps2_ui_string(id), blocks);
    add(c, before, line);
}

static void ask(dc_boot_card_t *c) {
    c->step = DC_BOOT_CARD_ASK;
    c->selected = 0;
}

/* 142580 */
static void check(dc_boot_card_t *c) {
    int room, system, game;
    c->text[0] = '\0';
    c->present = c->io->present(c->io->context) != 0;
    if(!c->present) {
        add(c, "", ps2_ui_string(50112));
        add_kb(c, "\n\n", 50128, (c->system_blocks + 1) / 2);
        add_kb(c, "\n", 50129, DC_BOOT_CARD_GAME_BLOCKS / 2);
        add(c, "\n\n", ps2_ui_string(50143));
        ask(c);
        return;
    }
    room = c->io->free_blocks(c->io->context);
    system = room < 0 ? -1 : c->io->has_system(c->io->context);
    game = system < 0 ? -1 : c->io->has_game(c->io->context);
    if(game < 0) {
        add(c, "", ps2_ui_string(50118));
        add(c, "\n\n", ps2_ui_string(50143));
        ask(c);
        return;
    }
    system = system ? 0 : c->system_blocks;
    game = game ? 0 : DC_BOOT_CARD_GAME_BLOCKS;
    if(system + game <= room) {
        c->step = DC_BOOT_CARD_DONE;
        return;
    }
    add(c, "", ps2_ui_string(50127));
    add_kb(c, "\n\n", 50140, room / 2);
    if(system != 0)
        add_kb(c, "\n", 50128, (system + 1) / 2);
    if(game != 0)
        add_kb(c, "\n", 50129, game / 2);
    add(c, "\n\n", ps2_ui_string(50148)[0] != '\0' ? ps2_ui_string(50148) : ps2_ui_string(50143));
    ask(c);
}

int dc_boot_card_update(dc_boot_card_t *c) {
    if(c->step == DC_BOOT_CARD_DONE)
        return 1;
    if(c->step != DC_BOOT_CARD_CHECK) {
        if((c->io->present(c->io->context) != 0) == c->present)
            return 0;
        c->step = DC_BOOT_CARD_CHECK; /* put in or taken out: again */
    }
    check(c);
    return 1;
}

int dc_boot_card_input(dc_boot_card_t *c, int side, int accept, int back, unsigned *sound) {
    *sound = 0;
    if(c->step == DC_BOOT_CARD_INSERT) {
        if(!accept)
            return 0;
        *sound = 0x4015;
        c->step = DC_BOOT_CARD_CHECK;
        return 1;
    }
    if(c->step != DC_BOOT_CARD_ASK)
        return 0;
    if(accept || back) {
        *sound = 0x4015;
        if(!accept)
            c->selected = 1;
        if(c->selected == 0) {
            c->step = DC_BOOT_CARD_DONE;
        } else {
            c->step = DC_BOOT_CARD_INSERT;
            snprintf(c->text, sizeof c->text, "%s", ps2_ui_string(50113));
        }
        return 1;
    }
    if(!side)
        return 0;
    *sound = 0x40fe;
    c->selected ^= 1;
    return 1;
}

int dc_boot_card_line(const dc_boot_card_t *c, int index, char *out, size_t size) {
    const char *line = c->text, *end;
    size_t length;
    if(line[0] == '\0' || size == 0)
        return 0;
    for(; index > 0; --index) {
        line = strchr(line, '\n');
        if(line == NULL)
            return 0;
        ++line;
    }
    end = strchr(line, '\n');
    length = end != NULL ? (size_t)(end - line) : strlen(line);
    if(length >= size)
        length = size - 1;
    memcpy(out, line, length);
    out[length] = '\0';
    return 1;
}

/* The second half of 142020: lines in the middle from 60 down, the answers one
 * line below, and the frame 16 around all. */
void dc_boot_card_layout(const dc_boot_card_t *c, int line_height,
                         int (*width)(const char *text), dc_boot_card_layout_t *l) {
    char line[160];
    int widest = 0, height;
    memset(l, 0, sizeof *l);
    l->line_height = line_height;
    for(; dc_boot_card_line(c, l->lines, line, sizeof line); ++l->lines)
        if(width(line) > widest)
            widest = width(line);
    height = l->lines * line_height;
    if(c->step == DC_BOOT_CARD_ASK) {
        const int yes = width(ps2_ui_string(4003)), no = width(ps2_ui_string(4004));
        l->yes = (dc_boot_card_box_t){270 - yes, 60 + height + line_height, yes, line_height};
        l->no = (dc_boot_card_box_t){370, l->yes.y, no, line_height};
        if(widest < (no + 58) * 2)
            widest = (no + 58) * 2;
        height += line_height * 2;
    } else if(c->step == DC_BOOT_CARD_INSERT) {
        const int ok = width(ps2_ui_string(4001));
        l->ok = (dc_boot_card_box_t){320 - ok / 2, 60 + height + line_height, ok, line_height};
        height += line_height * 2;
    }
    if(l->lines > 0)
        l->box = (dc_boot_card_box_t){320 - (widest + 32) / 2, 44, widest + 32, height + 32};
}

static int inside(const dc_boot_card_box_t *b, int x, int y) {
    return x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h;
}

int dc_boot_card_hit(const dc_boot_card_t *c, const dc_boot_card_layout_t *l, int x, int y) {
    if(c->step == DC_BOOT_CARD_INSERT)
        return inside(&l->ok, x, y) ? 0 : -1;
    if(c->step != DC_BOOT_CARD_ASK)
        return -1;
    return inside(&l->yes, x, y) ? 0 : inside(&l->no, x, y) ? 1 : -1;
}
