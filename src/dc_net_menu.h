#ifndef AOE2DC_DC_NET_MENU_H
#define AOE2DC_DC_NET_MENU_H

#include "ps2_net_game.h"
#include "ps2_net_modem.h"
#include "ps2_ui.h"

/* The screens before a game of two: how the consoles are joined, the games
 * there are (1916D0, 191380), and the setup that both see (377F70). It only
 * keeps and draws; the main menu opens the settings and the saved games. */

enum { DC_NET_MENU_ITEMS = 18, DC_NET_MENU_SEARCH_MS = 5000, DC_NET_MENU_NOTE_MS = 5000,
       DC_NET_MENU_LINES = 48 };
/* A message that the original does not have (dc_net_menu_text). */
enum { DC_NET_MENU_NO_MEMORY = 1,
       DC_NET_MENU_MODEM = 16 }; /* and the ps2_net_modem_status_t */

typedef enum {
    DC_NET_MENU_WAY,     /* network adapter, cable or modem: only of this console */
    DC_NET_MENU_GAMES,   /* 9631 */
    DC_NET_MENU_SETUP,   /* 9639 */
    DC_NET_MENU_EJECT,   /* 9672, over the setup */
    DC_NET_MENU_MESSAGE, /* over the step where it goes after */
    DC_NET_MENU_PHONE,   /* the number to call */
    DC_NET_MENU_CALL,    /* until the line is open */
    DC_NET_MENU_KEEP,    /* 50103, over the setup: whether to save the settings */
    DC_NET_MENU_ANEW     /* 3112, the same: whether to go back to the first ones */
} dc_net_menu_step_t;

/* What the main menu has to do now; it puts DC_NET_MENU_STAY back. */
typedef enum {
    DC_NET_MENU_STAY, DC_NET_MENU_CLOSED,
    DC_NET_MENU_SETTINGS,  /* open the settings; dc_net_menu_set_setup if they are accepted */
    DC_NET_MENU_SAVED,     /* choose a saved game; dc_net_menu_restore */
    DC_NET_MENU_WRITE,     /* open the keyboard of the screen for `text` */
    DC_NET_MENU_HALF,      /* find this console's half; dc_net_menu_half */
    DC_NET_MENU_SAVE,      /* `setup`, in the card with the player; dc_net_menu_tell if not */
    DC_NET_MENU_RESET,     /* 37EA10: dc_net_menu_set_setup with the first settings */
    DC_NET_MENU_PLAY       /* PS2_NET_LOADING */
} dc_net_menu_result_t;

enum { DC_NET_WAY_LAN, DC_NET_WAY_CABLE, DC_NET_WAY_MODEM, DC_NET_WAYS };
typedef struct {
    void *context;
    ps2_net_link_t link[DC_NET_WAYS]; /* they outlive the game */
    /* Why it does not work: a message (9617, 9618 when it is not there). */
    unsigned (*reason)(void *context, int way);
    /* Of the modem: whom to call, "" to wait for a call, before the link opens;
     * what it is doing now; and the number of the last time. */
    void (*dial)(void *context, const char *number);
    ps2_net_modem_status_t (*doing)(void *context);
    const char *number;
    const char *card;         /* where the player is saved, NULL there is none */
} dc_net_menu_links_t;

typedef struct {
    ps2_net_game_t *game;     /* of the caller; opened and closed here */
    dc_net_menu_links_t links;
    ps2_net_prints_t prints;
    ps2_net_person_t person;
    ps2_rms_config_t setup;   /* for the next game made here */
    dc_net_menu_step_t step, after;
    dc_net_menu_result_t result;
    int way, selected;
    int asked;                /* the game of the list that was asked for, or -1 */
    uint8_t made;             /* it was the host once: `setup` is worth keeping (377F70) */
    int have_half;            /* of the saved game: 0 not looked for, 1, -1 */
    unsigned message, note;   /* note: a line of the setup, for a while */
    char name[PS2_NET_NAME];  /* for the %s of the message */
    uint32_t now, since, note_since, seen, nonce;
    uint8_t count;
    /* 377F70: what is being written, and what has been said. */
    char text[PS2_NET_ORDER_TEXT + 1];
    unsigned cursor;
    uint32_t heard;           /* lines of the game that are here already */
    int line_count, scroll;   /* rows up from the last one */
    uint8_t rows[DC_NET_MENU_LINES];
    char line[DC_NET_MENU_LINES][PS2_NET_ORDER_TEXT + PS2_NET_NAME + 32];
    char number[PS2_NET_MODEM_NUMBER];
    uint8_t doing;            /* ps2_net_modem_status_t, since `since` */
} dc_net_menu_t;

/* setup: that of dc_net_menu_fix_setup. */
void dc_net_menu_open(dc_net_menu_t *menu, ps2_net_game_t *game, const dc_net_menu_links_t *links,
                      const ps2_net_prints_t *prints, const char *name,
                      const ps2_rms_config_t *setup, uint32_t seed, uint32_t now_ms);
/* Closes the game too, unless it is the one to play. */
void dc_net_menu_close(dc_net_menu_t *menu);

/* Settings for two people of what the menu of one has. What is left to chance
 * stays so until the game starts. */
void dc_net_menu_fix_setup(ps2_rms_config_t *setup);

void dc_net_menu_set_setup(dc_net_menu_t *menu, const ps2_rms_config_t *setup);
/* The host goes on with a saved game; NULL when none was good (9719). */
void dc_net_menu_restore(dc_net_menu_t *menu, const ps2_rms_config_t *setup,
                         const ps2_net_saved_t *saved);
/* The map could not be made: the other is told, and it says why. */
void dc_net_menu_fail(dc_net_menu_t *menu, unsigned message);
/* A message over the setup, which goes on. */
void dc_net_menu_tell(dc_net_menu_t *menu, unsigned message);
void dc_net_menu_half(dc_net_menu_t *menu, int found);

/* 1 while the keys write the message. And 377F70: it is sent and cleared. */
int dc_net_menu_writes(const dc_net_menu_t *menu);
void dc_net_menu_send(dc_net_menu_t *menu);
void dc_net_menu_stop_writing(dc_net_menu_t *menu);
/* A key of a real keyboard for the number: 1 when it is of use. */
int dc_net_menu_phone_key(dc_net_menu_t *menu, int code);

/* direction -1, or 0..3 for up, down, left, right. 1 when it must be drawn. */
int dc_net_menu_input(dc_net_menu_t *menu, int direction, int accept, int back);
int dc_net_menu_hit(const dc_net_menu_t *menu, int x, int y);
/* Every frame, also under other screens. 1 when it must be drawn. */
int dc_net_menu_update(dc_net_menu_t *menu, uint32_t now_ms);

typedef struct {
    void *context;
    ps2_surface_t surface;
    int (*list)(void *context);    /* 55110 */
    int (*setup)(void *context);   /* the screen of the game settings */
    int (*panel)(void *context);   /* 55105 at 157,129 */
    int (*button)(void *context, int x, int y, int w, int h, const char *text, int focused);
    void (*text)(void *context, int x, int y, int w, int h, const char *text, int align);
    /* One row of a wrapped text, in the colours of the setup. */
    void (*line)(void *context, int font, int x, int y, int w, const char *text, int row);
    void (*edit)(void *context, int x, int y, int w, int h, const char *text, unsigned cursor,
                 int focused);
    void (*color)(void *context, int x, int y, int w, int h, int color, int focused);
    void (*summary)(void *context, const ps2_rms_config_t *setup);
    const char *(*civ)(int civ);
    const char *(*mode)(int mode);
    const char *(*map)(int map);
} dc_net_menu_draw_t;
int dc_net_menu_draw(const dc_net_menu_t *menu, const dc_net_menu_draw_t *draw);

/* 31001 speaks of i.LINK, which this console does not have. */
const char *dc_net_menu_help(void);
const char *dc_net_menu_text(unsigned message);

#endif
