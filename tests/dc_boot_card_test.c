/* The look at the card before the intros: BOOT 142020, 142580, 142A90, 142EE0. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "dc_boot_card.h"
#include "ps2_ui.h"

static int present, room, players, games;
static int io_present(void *c) { (void)c; return present; }
static int io_free(void *c) { (void)c; return room; }
static int io_players(void *c) { (void)c; return players; }
static int io_games(void *c) { (void)c; return games; }
static const dc_boot_card_io_t io = {NULL, io_present, io_free, io_players, io_games};
static int width(const char *text) { return ps2_ui_text_width(2, text); }

static void open_card(dc_boot_card_t *c, int p, int r, int s, int g) {
    present = p; room = r; players = s; games = g;
    dc_boot_card_open(c, &io, 4);
    assert(dc_boot_card_update(c) == 1);
}

int main(int argc, char **argv) {
    dc_boot_card_t c;
    dc_boot_card_layout_t l;
    unsigned sound;
    assert(argc == 3 && ps2_ui_load(argv[1]) == 0 && ps2_ui_select_language(argv[2], 0) == 0);
    /* room for everything, or only for what is not there yet */
    open_card(&c, 1, 74, 0, 0); assert(c.step == DC_BOOT_CARD_DONE);
    open_card(&c, 1, 0, 1, 1); assert(c.step == DC_BOOT_CARD_DONE);
    open_card(&c, 1, 4, 0, 1); assert(c.step == DC_BOOT_CARD_DONE);
    open_card(&c, 1, 70, 1, 0); assert(c.step == DC_BOOT_CARD_DONE);
    /* full: only the sizes that are needed */
    open_card(&c, 1, 73, 0, 0);
    assert(c.step == DC_BOOT_CARD_ASK && c.selected == 0);
    assert(strstr(c.text, "full") && strstr(c.text, "36KB") && strstr(c.text, "2KB\n") &&
           strstr(c.text, "35KB") && strstr(c.text, "Okay?"));
    open_card(&c, 1, 3, 0, 1);
    assert(strstr(c.text, "system") && !strstr(c.text, "game data"));
    open_card(&c, 1, 69, 1, 0);
    assert(!strstr(c.text, "system") && strstr(c.text, "game data"));
    /* it does not answer */
    open_card(&c, 1, -1, 0, 0);
    assert(c.step == DC_BOOT_CARD_ASK && strstr(c.text, "not answer"));
    open_card(&c, 1, 200, -1, 0); assert(c.step == DC_BOOT_CARD_ASK);
    open_card(&c, 1, 200, 0, -1); assert(c.step == DC_BOOT_CARD_ASK);
    /* none: Yes goes on, No and the circle ask for one, and then it looks again */
    open_card(&c, 0, -1, 0, 0);
    assert(strstr(c.text, "No VMU") && strstr(c.text, "35KB"));
    assert(dc_boot_card_update(&c) == 0);
    assert(dc_boot_card_input(&c, 0, 0, 0, &sound) == 0 && sound == 0);
    assert(dc_boot_card_input(&c, 0, 1, 0, &sound) == 1 && sound == 0x4015);
    assert(c.step == DC_BOOT_CARD_DONE && dc_boot_card_update(&c) == 1);
    open_card(&c, 0, -1, 0, 0);
    assert(dc_boot_card_input(&c, 1, 0, 0, &sound) == 1 && sound == 0x40fe && c.selected == 1);
    assert(dc_boot_card_input(&c, 0, 1, 0, &sound) == 1 && c.step == DC_BOOT_CARD_INSERT);
    assert(strstr(c.text, "Put a VMU"));
    assert(dc_boot_card_input(&c, 0, 0, 1, &sound) == 0 && sound == 0); /* 142EE0: not the circle */
    assert(dc_boot_card_input(&c, 0, 1, 0, &sound) == 1 && c.step == DC_BOOT_CARD_CHECK);
    assert(dc_boot_card_update(&c) == 1 && c.step == DC_BOOT_CARD_ASK && c.selected == 0);
    assert(dc_boot_card_input(&c, 0, 0, 1, &sound) == 1 && c.step == DC_BOOT_CARD_INSERT);
    /* put in meanwhile, and taken out */
    present = 1; room = 200;
    assert(dc_boot_card_update(&c) == 1 && c.step == DC_BOOT_CARD_DONE);
    open_card(&c, 1, 0, 0, 0);
    present = 0;
    assert(dc_boot_card_update(&c) == 1 && c.step == DC_BOOT_CARD_ASK && strstr(c.text, "No VMU"));
    /* 142020: in the five languages it fits the screen and the pointer finds the answers */
    for(int language = 0; language < 5; ++language) {
        assert(ps2_ui_select_language(argv[2], language) == 0);
        for(int full = 0; full < 2; ++full) {
            open_card(&c, full, full ? 0 : -1, 0, 0);
            dc_boot_card_layout(&c, ps2_ui_font_height(2), width, &l);
            assert(l.box.x >= 0 && l.box.x + l.box.w <= 640 && l.box.y == 44 &&
                   l.box.y + l.box.h <= 448);
            assert(l.yes.x + l.yes.w == 270 && l.no.x == 370);
            assert(l.no.y + l.no.h <= l.box.y + l.box.h && l.no.x + l.no.w <= l.box.x + l.box.w);
            assert(dc_boot_card_hit(&c, &l, l.yes.x + 1, l.yes.y + 1) == 0);
            assert(dc_boot_card_hit(&c, &l, l.no.x + 1, l.no.y + 1) == 1);
            assert(dc_boot_card_hit(&c, &l, 320, 50) == -1);
        }
        (void)dc_boot_card_input(&c, 0, 0, 1, &sound);
        dc_boot_card_layout(&c, ps2_ui_font_height(2), width, &l);
        assert(dc_boot_card_hit(&c, &l, 320, l.ok.y + 1) == 0);
    }
    printf("dc_boot_card_test: ok\n");
    return 0;
}
