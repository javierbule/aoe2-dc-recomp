#include "dc_saves.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

_Static_assert(sizeof(dc_saves_view_t) + sizeof(dc_saves_net_t) <= PS2_LIVE_SAVE_UI_SIZE, "no room in the save");

static int blocks_for(size_t size) {
    return (int)((size + DC_SAVES_PACKAGE + DC_SAVES_BLOCK - 1) / DC_SAVES_BLOCK);
}

dc_saves_view_t dc_saves_view(const ps2_live_save_info_t *info) {
    dc_saves_view_t view;
    memcpy(&view, info->ui, sizeof view);
    return view;
}

void dc_saves_set_view(ps2_live_save_info_t *info, float camera_x, float camera_y) {
    dc_saves_view_t view = {.camera_x = camera_x, .camera_y = camera_y};
    time_t now = time(NULL);
    const struct tm *t = localtime(&now);
    if(t != NULL) {
        view.year = (uint8_t)(t->tm_year % 100);
        view.month = (uint8_t)(t->tm_mon + 1);
        view.day = (uint8_t)t->tm_mday;
        view.hour = (uint8_t)t->tm_hour;
        view.minute = (uint8_t)t->tm_min;
        view.second = (uint8_t)t->tm_sec;
    }
    memset(info->ui, 0, sizeof info->ui);
    memcpy(info->ui, &view, sizeof view);
}

dc_saves_net_t dc_saves_net(const ps2_live_save_info_t *info) {
    dc_saves_net_t net;
    memcpy(&net, info->ui + sizeof(dc_saves_view_t), sizeof net);
    return net;
}

void dc_saves_set_net(ps2_live_save_info_t *info, uint32_t id, int32_t turn, uint32_t sum,
                      int player) {
    const dc_saves_net_t net = {.id = id, .turn = (uint32_t)turn, .sum = sum,
                                .player = (uint8_t)player};
    memcpy(info->ui + sizeof(dc_saves_view_t), &net, sizeof net);
}

uint32_t dc_saves_played_ms(const ps2_live_save_info_t *info) {
    const dc_saves_view_t view = dc_saves_view(info);
    const uint32_t high = dc_saves_net(info).played;
    return (high << 16 | (uint32_t)view.played[1] << 8 | view.played[0]) * 1000u;
}

void dc_saves_set_played(ps2_live_save_info_t *info, uint32_t ms) {
    dc_saves_view_t view = dc_saves_view(info);
    dc_saves_net_t net = dc_saves_net(info);
    const uint32_t seconds = ms / 1000u;
    view.played[0] = (uint8_t)seconds;
    view.played[1] = (uint8_t)(seconds >> 8);
    net.played = (uint8_t)(seconds >> 16);
    memcpy(info->ui, &view, sizeof view);
    memcpy(info->ui + sizeof view, &net, sizeof net);
}

void dc_saves_label(const ps2_live_save_info_t *info, int date, char *out, size_t size) {
    static const unsigned campaigns[5] = {0x8877, 0x8895, 0x88B3, 0x88D1, 0x894A};
    static const unsigned modes[3] = {9226, 9228, 9227};
    const dc_saves_view_t view = dc_saves_view(info);
    int length;
    if(info->campaign >= 0 && info->campaign < 5)
        length = snprintf(out, size, "%s %s%d", ps2_ui_string(campaigns[info->campaign]),
                          ps2_ui_string(9221), (int)info->scenario + 1);
    else
        length = snprintf(out, size, "%s %s",
                          ps2_ui_string(modes[info->rms.game_mode >= 0 && info->rms.game_mode < 3
                                              ? info->rms.game_mode : 0]),
                          ps2_ui_string(ps2_rms_map_text(info->rms.map_index)));
    if(date && length >= 0 && (size_t)length < size)
        snprintf(out + length, size - (size_t)length, " %02d/%02d/%02d %02d:%02d:%02d",
                 view.year, view.month, view.day, view.hour, view.minute, view.second);
}

/* ------------------------------------------------------------------------
 * Work on the card.
 * ------------------------------------------------------------------------ */

static void say(dc_saves_t *s, unsigned message, int leave) {
    s->step = DC_SAVES_MESSAGE;
    s->message = message;
    s->leave = leave;
    s->selected = 0;
}

static void work(dc_saves_t *s, dc_saves_step_t step) {
    s->step = step;
    s->shown = 0;
}

static int newer(const dc_saves_entry_t *a, const dc_saves_entry_t *b) {
    if(a->valid != b->valid)
        return a->valid;
    int order = a->valid ? memcmp(a->info.ui, b->info.ui, 6) : 0; /* the date */
    return order != 0 ? order > 0 : strcmp(a->name, b->name) > 0;
}

static int read_entries(dc_saves_t *s) {
    char (*names)[DC_SAVES_NAME] = calloc(DC_SAVES_LIMIT, sizeof *names);
    int blocks[DC_SAVES_LIMIT];
    dc_saves_entry_t *entries = NULL;
    int count = -1;
    if(names != NULL)
        count = s->io->list(s->io->context, names, blocks, DC_SAVES_LIMIT);
    if(count >= 0)
        entries = calloc((size_t)count + 1u, sizeof *entries);
    if(entries == NULL) {
        free(names);
        return -1;
    }
    for(int i = 0; i < count; ++i) {
        dc_saves_entry_t entry = {0};
        uint8_t head[DC_SAVES_HEAD];
        size_t size = 0;
        int at = i;
        snprintf(entry.name, sizeof entry.name, "%s", names[i]);
        entry.blocks = blocks[i];
        entry.valid = s->io->head(s->io->context, names[i], head, &size) == 0 &&
                      ps2_live_save_peek(head, size, &entry.info) == 0;
        for(; at > 0 && newer(&entry, &entries[at - 1]); --at)
            entries[at] = entries[at - 1];
        entries[at] = entry;
    }
    free(names);
    free(s->entries);
    s->entries = entries;
    s->count = count;
    return 0;
}

static void check(dc_saves_t *s) {
    s->free_blocks = s->io->free_blocks(s->io->context, s->place);
    if(s->free_blocks < 0) {
        s->count = 0;
        say(s, 50112, 1);
    } else if(read_entries(s) < 0) {
        s->count = 0;
        say(s, 50118, 1);
    } else if(s->count == 0 && s->mode != DC_SAVES_SAVE) {
        say(s, 50137, 1);
    } else {
        s->step = DC_SAVES_LIST;
        s->selected = s->first = 0;
    }
}

/* A failure is because of the card, if it is no longer there. */
static void failed(dc_saves_t *s, unsigned message) {
    char place[3];
    say(s, s->io->free_blocks(s->io->context, place) < 0 ? 50112 : message, 0);
}

/* The file on the card is still the one of the list. */
static int same_file(dc_saves_t *s, const dc_saves_entry_t *entry) {
    ps2_live_save_info_t info;
    uint8_t head[DC_SAVES_HEAD];
    size_t size = 0;
    int valid;
    if(s->io->head(s->io->context, entry->name, head, &size) < 0)
        return !entry->valid;
    valid = ps2_live_save_peek(head, size, &info) == 0;
    return valid == entry->valid && (!valid || memcmp(&info, &entry->info, sizeof info) == 0);
}

/* Takes back a file that was not written well, and never another game that
 * has the same name on a card that was put in meanwhile. */
static void discard(dc_saves_t *s, const char *name) {
    ps2_live_save_info_t info;
    uint8_t head[DC_SAVES_HEAD];
    size_t size = 0;
    if(s->io->head(s->io->context, name, head, &size) == 0 &&
       ps2_live_save_peek(head, size, &info) == 0 && memcmp(&info, &s->info, sizeof info) != 0)
        return;
    (void)s->io->remove(s->io->context, name);
}

/* The new file gets its own name and is read again before the old one goes, so
 * that at every moment the card has a complete game. */
static void write_game(dc_saves_t *s) {
    const dc_saves_entry_t *old = s->target >= 0 ? &s->entries[s->target] : NULL;
    char (*names)[DC_SAVES_NAME] = calloc(DC_SAVES_LIMIT, sizeof *names);
    char name[DC_SAVES_NAME] = "", title[64];
    int blocks[DC_SAVES_LIMIT], count = -1;
    uint8_t *again = NULL;
    size_t size = 0;
    int same;
    s->free_blocks = s->io->free_blocks(s->io->context, s->place);
    if(names != NULL)
        count = s->io->list(s->io->context, names, blocks, DC_SAVES_LIMIT);
    if(s->free_blocks < 0 || count < 0 || (old != NULL && !same_file(s, old))) {
        free(names);
        failed(s, 50118);
        return;
    }
    for(int slot = 0, used; slot < DC_SAVES_LIMIT && name[0] == '\0'; ++slot) {
        char candidate[DC_SAVES_NAME];
        snprintf(candidate, sizeof candidate, "AOE2SAVE_%02d", slot);
        used = 0;
        for(int i = 0; i < count; ++i)
            used |= strcmp(names[i], candidate) == 0;
        if(!used)
            memcpy(name, candidate, sizeof name);
    }
    free(names);
    if(name[0] == '\0') {
        say(s, 50130, 0);
        return;
    }
    if(s->need_blocks > s->free_blocks) {
        say(s, 50127, 0);
        return;
    }
    dc_saves_label(&s->info, 0, title, sizeof title);
    if(s->io->write(s->io->context, name, title, s->data, s->size) < 0) {
        discard(s, name);
        failed(s, 50125);
        return;
    }
    same = s->io->read(s->io->context, name, &again, &size) == 0 && size == s->size &&
           memcmp(again, s->data, size) == 0;
    free(again);
    if(!same) {
        discard(s, name);
        failed(s, 50125);
        return;
    }
    if(old != NULL && same_file(s, old) && s->io->remove(s->io->context, old->name) < 0)
        fprintf(stderr, "saves: the replaced game is still on the card\n");
    s->step = DC_SAVES_DONE;
    s->message = 50150;
    s->done_ms = 0;
}

static void read_game(dc_saves_t *s) {
    ps2_live_save_info_t info;
    uint8_t *data = NULL;
    size_t size = 0;
    if(s->io->read(s->io->context, s->entries[s->target].name, &data, &size) < 0) {
        failed(s, 50126);
        return;
    }
    if(ps2_live_save_check(data, size, &info) < 0) {
        fprintf(stderr, "saves: %s\n", ps2_live_save_last_error());
        free(data);
        say(s, 50132, 0);
        return;
    }
    if(memcmp(&info, &s->entries[s->target].info, sizeof info) != 0) {
        free(data);
        say(s, 50126, 0); /* another card */
        return;
    }
    free(s->data);
    s->data = data;
    s->size = size;
    s->info = info;
    s->step = DC_SAVES_DONE;
    s->message = 50151;
    s->done_ms = 0;
}

static void delete_game(dc_saves_t *s) {
    if(!same_file(s, &s->entries[s->target]) ||
       s->io->remove(s->io->context, s->entries[s->target].name) < 0) {
        failed(s, 50118);
        return;
    }
    check(s);
    if(s->count == 0 && s->free_blocks >= 0)
        s->result = DC_SAVES_CLOSED;
}

/* ------------------------------------------------------------------------
 * The screens.
 * ------------------------------------------------------------------------ */

void dc_saves_open(dc_saves_t *s, dc_saves_mode_t mode, const dc_saves_io_t *io,
                   uint8_t *data, size_t size) {
    memset(s, 0, sizeof *s);
    s->mode = mode;
    s->io = io;
    s->data = data;
    s->size = size;
    s->target = -1;
    s->free_blocks = -1;
    s->need_blocks = blocks_for(size);
    if(mode == DC_SAVES_SAVE && (data == NULL || ps2_live_save_peek(data, size, &s->info) < 0))
        say(s, 50143, 1);
    else
        work(s, DC_SAVES_CHECKING);
}

void dc_saves_open_message(dc_saves_t *s, dc_saves_mode_t mode, const dc_saves_io_t *io,
                           unsigned message) {
    memset(s, 0, sizeof *s);
    s->mode = mode;
    s->io = io;
    s->free_blocks = -1;
    say(s, message, 1);
}

void dc_saves_close(dc_saves_t *s) {
    free(s->data);
    free(s->entries);
    memset(s, 0, sizeof *s);
    s->result = DC_SAVES_CLOSED;
}

/* Rows of the list: the games, "New" when saving, and "Cancel". */
static int list_new(const dc_saves_t *s) {
    return s->mode == DC_SAVES_SAVE ? s->count : -1;
}

static int list_last(const dc_saves_t *s) {
    return s->count + (s->mode == DC_SAVES_SAVE);
}

int dc_saves_works(const dc_saves_t *s) {
    return s->result == DC_SAVES_OPEN && s->shown && s->step >= DC_SAVES_CHECKING &&
           s->step <= DC_SAVES_DELETING;
}

int dc_saves_update(dc_saves_t *s, uint32_t now_ms) {
    if(s->result != DC_SAVES_OPEN)
        return 0;
    if(s->step == DC_SAVES_DONE) {
        /* 340C30: the result is shown for one second. */
        if(s->done_ms == 0)
            s->done_ms = now_ms | 1u;
        else if(now_ms - s->done_ms >= 1000u)
            s->result = s->mode == DC_SAVES_LOAD ? DC_SAVES_LOADED : DC_SAVES_CLOSED;
        return s->result != DC_SAVES_OPEN;
    }
    if(s->step < DC_SAVES_CHECKING || s->step > DC_SAVES_DELETING)
        return 0;
    if(!s->shown) { /* first the message, then the work */
        s->shown = 1;
        return 0;
    }
    if(s->step == DC_SAVES_CHECKING)
        check(s);
    else if(s->step == DC_SAVES_READING)
        read_game(s);
    else if(s->step == DC_SAVES_WRITING)
        write_game(s);
    else
        delete_game(s);
    return 1;
}

static int asking(const dc_saves_t *s) {
    return s->step >= DC_SAVES_ASK_LOAD && s->step <= DC_SAVES_ASK_DELETE;
}

static void choose(dc_saves_t *s) {
    if(s->selected == list_last(s)) {
        s->result = DC_SAVES_CLOSED;
        return;
    }
    s->target = s->selected == list_new(s) ? -1 : s->selected;
    if(s->mode == DC_SAVES_SAVE && s->target < 0) {
        s->step = DC_SAVES_ASK_NEW;
        s->selected = 0;
    } else if(s->mode == DC_SAVES_SAVE) {
        s->step = DC_SAVES_ASK_OVER;
        s->selected = 1;
    } else if(s->mode == DC_SAVES_DELETE) {
        s->step = DC_SAVES_ASK_DELETE;
        s->selected = 1;
    } else if(!s->entries[s->target].valid) {
        say(s, 50132, 0);
    } else {
        s->step = DC_SAVES_ASK_LOAD;
        s->selected = 0;
    }
}

int dc_saves_input(dc_saves_t *s, int direction, int accept, int back) {
    if(s->result != DC_SAVES_OPEN)
        return 0;
    if(s->step == DC_SAVES_LIST) {
        if(back)
            s->selected = list_last(s);
        if(back || accept) {
            choose(s);
            return 1;
        }
        if(direction < 0)
            return 0;
        s->selected += direction == 0 || direction == 2 ? -1 : 1;
        if(s->selected < 0)
            s->selected = list_last(s);
        else if(s->selected > list_last(s))
            s->selected = 0;
        if(s->selected < s->count) {
            if(s->selected < s->first)
                s->first = s->selected;
            if(s->selected >= s->first + DC_SAVES_ROWS)
                s->first = s->selected - DC_SAVES_ROWS + 1;
        }
        return 1;
    }
    if(s->step == DC_SAVES_MESSAGE) {
        if(!accept && !back)
            return 0;
        if(s->leave)
            s->result = DC_SAVES_CLOSED;
        else
            work(s, DC_SAVES_CHECKING);
        return 1;
    }
    if(!asking(s))
        return 0;
    if(back || (accept && s->selected == 1)) {
        s->step = DC_SAVES_LIST;
        s->selected = s->target < 0 ? list_new(s) : s->target;
        return 1;
    }
    if(accept) {
        work(s, s->step == DC_SAVES_ASK_LOAD ? DC_SAVES_READING
                : s->step == DC_SAVES_ASK_DELETE ? DC_SAVES_DELETING : DC_SAVES_WRITING);
        return 1;
    }
    if(direction < 0)
        return 0;
    s->selected = 1 - s->selected;
    return 1;
}

static int inside(int x, int y, int left, int top, int width, int height) {
    return x >= left && x < left + width && y >= top && y < top + height;
}

int dc_saves_hit(const dc_saves_t *s, int x, int y) {
    if(s->step == DC_SAVES_MESSAGE)
        return inside(x, y, 265, 301, 114, 26) ? 0 : -1;
    if(asking(s))
        return inside(x, y, 186, 301, 114, 26) ? 0 : inside(x, y, 340, 301, 114, 26) ? 1 : -1;
    if(s->step != DC_SAVES_LIST)
        return -1;
    if(inside(x, y, 72, 94, 500, DC_SAVES_ROWS * 18)) {
        int row = (y - 94) / 18 + s->first;
        return row < s->count ? row : -1;
    }
    if(s->mode == DC_SAVES_SAVE &&
       inside(x, y, 74, 340, ps2_ui_text_width(2, ps2_ui_string(9214)) + 2, 22))
        return list_new(s);
    return inside(x, y, 56, 384, 128, 26) ? list_last(s) : -1;
}

static void one_line(char *text) {
    size_t length = strlen(text);
    for(char *p = text; *p != '\0'; ++p)
        if(*p == '\n' || *p == '\r')
            *p = ' ';
    while(length > 0 && text[length - 1] == ' ')
        text[--length] = '\0';
}

static void entry_label(const dc_saves_t *s, int index, int lines, char *out, size_t size) {
    const dc_saves_entry_t *entry = &s->entries[index];
    if(!entry->valid) {
        snprintf(out, size, "%s", ps2_ui_string(50132));
        out[strcspn(out, "\r\n")] = '\0';
        return;
    }
    dc_saves_label(&entry->info, 1, out, size);
    if(!lines && ps2_ui_text_width(2, out) > 496) /* without the seconds */
        out[strlen(out) - 3] = '\0';
    if(lines) { /* 341040 puts the date on its own line */
        char *slash = strrchr(out, '/');
        if(slash != NULL && slash - out >= 6 && slash[-6] == ' ')
            slash[-6] = '\n';
    }
}

static void dialog_text(const dc_saves_t *s, unsigned *title, char *out, size_t size) {
    char name[96] = "", place[96];
    const unsigned saving = 9411, screen = s->mode == DC_SAVES_SAVE ? 9411
                          : s->mode == DC_SAVES_LOAD ? 9471 : 9417;
    if(asking(s) && s->target >= 0)
        entry_label(s, s->target, 1, name, sizeof name);
    *title = screen;
    switch(s->step) {
    case DC_SAVES_ASK_LOAD:
        snprintf(out, size, ps2_ui_string(50102), name);
        break;
    case DC_SAVES_ASK_NEW:
        *title = saving;
        dc_saves_label(&s->info, 0, place, sizeof place);
        snprintf(out, size, ps2_ui_string(50119), place);
        break;
    case DC_SAVES_ASK_OVER:
        *title = saving;
        dc_saves_label(&s->info, 0, place, sizeof place);
        snprintf(out, size, ps2_ui_string(50103), place, name);
        break;
    case DC_SAVES_ASK_DELETE:
        snprintf(out, size, ps2_ui_string(50104), name, (s->entries[s->target].blocks + 1) / 2);
        break;
    case DC_SAVES_CHECKING:
        *title = 0;
        snprintf(out, size, "%s", ps2_ui_string(50110));
        break;
    case DC_SAVES_READING:
        snprintf(out, size, "%s%s", ps2_ui_string(50100), ps2_ui_string(50111));
        break;
    case DC_SAVES_WRITING:
        snprintf(out, size, "%s%s", ps2_ui_string(50101), ps2_ui_string(50111));
        break;
    case DC_SAVES_DELETING:
        snprintf(out, size, "%s%s", ps2_ui_string(50120), ps2_ui_string(50111));
        break;
    default:
        if(s->message == 50127) {
            int length = snprintf(out, size, "%s\n", ps2_ui_string(50127));
            if(length > 0 && (size_t)length < size)
                snprintf(out + length, size - (size_t)length, ps2_ui_string(50129),
                         (s->need_blocks + 1) / 2);
        } else
            snprintf(out, size, "%s", ps2_ui_string(s->message));
        break;
    }
}

int dc_saves_draw(const dc_saves_t *s, const dc_saves_draw_t *draw) {
    static const unsigned titles[3] = {9290, 9276, 9216}, prompts[3] = {50108, 50106, 50135};
    ps2_surface_t surface = draw->surface;
    const int list = s->step == DC_SAVES_LIST;
    char text[512], room[128];
    unsigned title;
    int top = 176;
    if(draw->screen(draw->context) < 0)
        return -1;
    ps2_ui_draw_native_text_box(&surface, 2, 232, 26, 174, 22, ps2_ui_string(titles[s->mode]),
                                PS2_ALIGN_CENTER, 0xffffff);
    if(s->free_blocks >= 0) {
        snprintf(room, sizeof room, ps2_ui_string(50146), s->free_blocks / 2);
        snprintf(text, sizeof text, "VMU %s: %s", s->place, room);
    } else
        snprintf(text, sizeof text, "VMU: %s", ps2_ui_string(50147));
    one_line(text);
    ps2_ui_draw_native_text_box(&surface, 2, 72, 56, 500, 22, text, PS2_ALIGN_LEFT, 0xffffff);
    for(int row = 0; row < DC_SAVES_ROWS && row + s->first < s->count; ++row) {
        entry_label(s, row + s->first, 0, text, sizeof text);
        ps2_ui_draw_native_text_box(&surface, ps2_ui_text_width(2, text) > 500 ? 3 : 2, 72,
                                    94 + row * 18, 500, 18, text, PS2_ALIGN_LEFT,
                                    list && s->selected == row + s->first ? 0x15cad7 : 0xffffff);
    }
    if(s->mode == DC_SAVES_SAVE)
        ps2_ui_draw_native_text_box(&surface, 2, 74, 340, 400, 22, ps2_ui_string(9214),
                                    PS2_ALIGN_LEFT, list && s->selected == list_new(s)
                                    ? 0x01cfca : 0xb0d0d9);
    ps2_ui_draw_native_wrapped_text_box(&surface, 2, 200, 384, 360, 50,
                                        ps2_ui_string(prompts[s->mode]), PS2_ALIGN_LEFT, 0xb0d0d9);
    if(draw->button(draw->context, 56, 384, 128, 26, 4002, list && s->selected == list_last(s)) < 0)
        return -1;
    if(list)
        return 0;
    if(draw->panel(draw->context) < 0)
        return -1;
    dialog_text(s, &title, text, sizeof text);
    if(!ps2_ui_text_box_fits(2, 298, 122, text)) {
        /* The panel is smaller than the original's: the longest messages run
         * on and take the place of the title. */
        one_line(text);
        title = 0;
        top = 144;
    }
    if(title != 0)
        ps2_ui_draw_native_text_box(&surface, 2, 170, 144, 298, 24, ps2_ui_string(title),
                                    PS2_ALIGN_CENTER, 0xffffff);
    ps2_ui_draw_native_wrapped_text_box(&surface, 2, 170, top, 298, 298 - top, text, PS2_ALIGN_CENTER,
                                        0xffffff);
    if(s->step == DC_SAVES_MESSAGE)
        return draw->button(draw->context, 265, 301, 114, 26, 4001, 1);
    if(asking(s) &&
       (draw->button(draw->context, 186, 301, 114, 26, 4001, s->selected == 0) < 0 ||
        draw->button(draw->context, 340, 301, 114, 26, 4002, s->selected == 1) < 0))
        return -1;
    return 0;
}

#ifdef _arch_dreamcast
#include <dc/maple.h>
#include <dc/maple/vmu.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>

static maple_device_t *vmu(void) {
    return maple_enum_type(0, MAPLE_FUNC_MEMCARD);
}

static int vmu_free(void *context, char place[3]) {
    maple_device_t *card = vmu();
    (void)context;
    if(card == NULL)
        return -1;
    place[0] = (char)('A' + card->port);
    place[1] = (char)('0' + card->unit);
    place[2] = '\0';
    return vmufs_free_blocks(card);
}

static int vmu_ours(const vmu_dir_t *file) {
    return file->filetype == 0x33 && memcmp(file->filename, "AOE2SAVE_", 9) == 0;
}

static int vmu_list(void *context, char (*names)[DC_SAVES_NAME], int *blocks, int limit) {
    maple_device_t *card = vmu();
    vmu_dir_t *files = NULL;
    int count = 0, found = 0;
    (void)context;
    if(card == NULL || vmufs_readdir(card, &files, &count) < 0)
        return -1;
    for(int i = 0; i < count && found < limit; ++i)
        if(vmu_ours(&files[i])) {
            memcpy(names[found], files[i].filename, DC_SAVES_NAME - 1);
            names[found][DC_SAVES_NAME - 1] = '\0';
            blocks[found++] = files[i].filesize;
        }
    free(files);
    return found;
}

/* Only the first block: reading all the games takes many seconds. */
static int vmu_head(void *context, const char *name, uint8_t *out, size_t *size) {
    maple_device_t *card = vmu();
    vmu_dir_t *files = NULL;
    vmu_hdr_t header;
    uint8_t block[DC_SAVES_BLOCK];
    int count = 0, first = -1;
    (void)context;
    if(card == NULL || vmufs_readdir(card, &files, &count) < 0)
        return -1;
    for(int i = 0; i < count; ++i)
        if(vmu_ours(&files[i]) && strncmp(files[i].filename, name, DC_SAVES_NAME - 1) == 0)
            first = files[i].firstblk;
    free(files);
    if(first < 0 || vmu_block_read(card, (uint16_t)first, block) < 0)
        return -1;
    memcpy(&header, block, sizeof header);
    if(strncmp(header.app_id, "AOE2DC", sizeof header.app_id) != 0 || header.icon_cnt != 0 ||
       header.data_len <= 0)
        return -1;
    *size = (size_t)header.data_len < DC_SAVES_HEAD ? (size_t)header.data_len : DC_SAVES_HEAD;
    memcpy(out, block + DC_SAVES_PACKAGE, *size);
    return 0;
}

static int vmu_read(void *context, const char *name, uint8_t **data, size_t *size) {
    maple_device_t *card = vmu();
    vmu_pkg_t package;
    void *raw = NULL;
    int length = 0;
    (void)context;
    if(card == NULL || vmufs_read(card, name, &raw, &length) != 0 || raw == NULL ||
       length < (int)sizeof(vmu_hdr_t) || vmu_pkg_parse(raw, (size_t)length, &package) < 0 ||
       strncmp(package.app_id, "AOE2DC", sizeof package.app_id) != 0 || package.data_len <= 0) {
        free(raw);
        return -1;
    }
    /* The same memory, without the header. */
    *size = (size_t)package.data_len;
    memmove(raw, package.data, *size);
    *data = raw;
    return 0;
}

static int vmu_write(void *context, const char *name, const char *title, const uint8_t *data,
                     size_t size) {
    maple_device_t *card = vmu();
    vmu_pkg_t package = {0};
    uint8_t *raw = NULL;
    int length, result;
    (void)context;
    if(card == NULL)
        return -1;
    snprintf(package.desc_short, sizeof package.desc_short, "AOE2DC Game");
    snprintf(package.desc_long, sizeof package.desc_long, "%s", title);
    for(char *p = package.desc_long; *p != '\0'; ++p)
        if((uint8_t)*p >= 0x80u) /* the console expects Japanese text here */
            *p = '?';
    snprintf(package.app_id, sizeof package.app_id, "AOE2DC");
    package.data = data;
    package.data_len = (int)size;
    if(vmu_pkg_build(&package, &raw, &length) < 0)
        return -1;
    result = vmufs_write(card, name, raw, length, 0);
    free(raw);
    if(result != 0)
        fprintf(stderr, "saves: VMU write failed (%d)\n", result);
    return result == 0 ? 0 : -1;
}

static int vmu_remove(void *context, const char *name) {
    maple_device_t *card = vmu();
    (void)context;
    return card != NULL && vmufs_delete(card, name) == 0 ? 0 : -1;
}

const dc_saves_io_t *dc_saves_vmu(void) {
    static const dc_saves_io_t io = {NULL, vmu_free, vmu_list, vmu_head, vmu_read, vmu_write,
                                     vmu_remove};
    return &io;
}
#endif
