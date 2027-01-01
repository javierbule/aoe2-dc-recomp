#ifndef AOE2DC_PS2_NET_GAME_H
#define AOE2DC_PS2_NET_GAME_H

#include "ps2_net_link.h"
#include "ps2_net_match.h"
#include "ps2_rms.h"

/* A game of two consoles from meeting to the end. One makes a game and the
 * other finds it and asks to come in. As in the original setup screen (3752D0)
 * there is no password: the host sees who has come and what it has chosen, may
 * eject it (192950), and nothing starts until the guest is ready (192360) and
 * the host says so. Then both count ten seconds (377B40), make the same random
 * map, start at once and play (ps2_net_match.h). Only for the local network:
 * the link says who is at the other end, never a name or a server. */
enum {
    PS2_NET_PLAY = 0x50454F41,  /* AOEP */
    PS2_NET_HELLO = 0x48454F41, /* AOEH */
    PS2_NET_TALK = 0x54454F41,  /* AOET */
    PS2_NET_LOAD_MS = 180000,   /* to make the map, which leaves no time to answer */
    PS2_NET_LOBBY_MS = 120000,  /* 18A9C0: a silent one is put out before the start */
    PS2_NET_FOUND_MS = 5000,    /* a game that is no longer heard of */
    PS2_NET_COUNTDOWN = 10,     /* seconds */
    PS2_NET_NAME = 16,          /* bytes, the last is 0 */
    PS2_NET_FOUND = 4, PS2_NET_EJECTED = 4,
    PS2_NET_SAID = 4,           /* messages that wait to be heard */
    PS2_NET_LINES = 8,          /* messages that wait to be shown */
    /* 379AE0: what the settings may leave to chance until the game starts. */
    PS2_NET_MAP_ANY = 14, PS2_NET_CIV_ANY = 0,
    PS2_NET_HOST = 1, PS2_NET_GUEST = 2 /* their players */
};

/* What has to be the same on both: only the same program does the same sums. */
typedef struct {
    uint32_t data, elf, program; /* ps2_net_crc of ALL_DATA, AGE2 and this port */
} ps2_net_prints_t;

typedef enum {
    PS2_NET_MEETING,           /* the host waits, the guest looks at `found` */
    PS2_NET_LOBBY,             /* both see each other and the settings */
    PS2_NET_LOADING,           /* make the world, then ps2_net_game_ready */
    PS2_NET_READY,             /* waiting until the other has made it too */
    PS2_NET_PLAYING,
    PS2_NET_ENDED              /* `end` says why; only close is left */
} ps2_net_stage_t;

typedef enum {
    PS2_NET_END_NONE, PS2_NET_END_LINK, PS2_NET_END_LOST,
    PS2_NET_END_LEFT,          /* before playing; in the game see `gone` */
    PS2_NET_END_EJECTED,
    PS2_NET_END_WORLDS,        /* the two maps are not the same */
    PS2_NET_END_SYNC, PS2_NET_END_FAILED
} ps2_net_end_t;

/* Why the two cannot play together. */
typedef enum {
    PS2_NET_REFUSED_NONE, PS2_NET_REFUSED_PROTOCOL, PS2_NET_REFUSED_RULES,
    PS2_NET_REFUSED_DATA, PS2_NET_REFUSED_PROGRAM, PS2_NET_REFUSED_SETUP
} ps2_net_refused_t;

/* 18A980: a saved game of two goes on. Each one has its own half of it, which
 * says the same three things (dc_saves_net_t). id 0: a new game. */
typedef struct {
    uint32_t id, turn, sum;
} ps2_net_saved_t;

/* What each one chooses for itself. */
typedef struct {
    char name[PS2_NET_NAME];   /* Latin-1 */
    uint8_t civ, color, team;  /* as those of ps2_rms_config_t */
} ps2_net_person_t;

typedef struct {
    uint32_t nonce, heard;     /* nonce 0: empty */
    char name[PS2_NET_NAME];
    ps2_net_refused_t refused;
    uint8_t full;              /* another guest is in it */
    ps2_net_saved_t saved;     /* the game that goes on, or id 0 */
    ps2_rms_config_t setup;    /* when it is not refused */
} ps2_net_found_t;

/* 18E020: something said in the setup. */
typedef struct {
    uint32_t number;
    uint8_t player, team;      /* who; only for the same team */
    char text[PS2_NET_ORDER_TEXT + 1];
} ps2_net_line_t;

typedef struct ps2_net_game {
    ps2_net_told_t told;       /* for the match when it starts */
    const ps2_net_link_t *link;
    ps2_net_stage_t stage;
    ps2_net_end_t end;
    ps2_net_refused_t refused; /* the last one that could not come in, and its name */
    char refused_name[PS2_NET_NAME];
    ps2_net_prints_t prints;
    ps2_rms_config_t setup;    /* the host's; the guest has it from LOBBY on */
    ps2_net_saved_t saved;     /* the same */
    ps2_net_person_t person, guest; /* this one; the other */
    ps2_net_found_t found[PS2_NET_FOUND];
    uint32_t ejected[PS2_NET_EJECTED];
    uint8_t self, other, open;
    uint8_t other_ready;
    uint8_t other_knows;       /* that this one is ready */
    uint8_t owes_answer;       /* and it has to be told */
    uint8_t wish, wish_seen;   /* number of the choices of the guest */
    uint8_t count;             /* seconds until it starts, 0 no */
    uint8_t gone;              /* the other left the game: 18C610, "%s resigned." */
    uint8_t next_ejected;
    uint32_t agreed;           /* the settings that the guest is ready for */
    uint32_t nonce, other_nonce, sum, other_sum;
    ps2_net_line_t said[PS2_NET_SAID], line[PS2_NET_LINES];
    uint32_t said_count, line_count; /* ever; the place is the rest */
    uint32_t said_number, heard_number, last_said;
    uint8_t said_waiting, said_answer;
    uint8_t linked;            /* the link can be used: until then nobody is heard */
    uint32_t now, last_hello, last_heard, last_answer, count_from;
    ps2_net_match_t match;
} ps2_net_game_t;

/* Opens the link. setup only for the host, NULL looks for games. nonce: a
 * number that no other game has had, not 0. 1 or -1. */
int ps2_net_game_open(ps2_net_game_t *game, const ps2_net_link_t *link,
                      const ps2_rms_config_t *setup, const ps2_net_person_t *person,
                      const ps2_net_prints_t *prints, uint32_t nonce, uint32_t now_ms);
/* The same with the link that `game` has open, which stays: a new address may
 * take long. If it cannot stay it is opened again. */
int ps2_net_game_again(ps2_net_game_t *game, const ps2_net_link_t *link,
                       const ps2_rms_config_t *setup, const ps2_net_person_t *person,
                       const ps2_net_prints_t *prints, uint32_t nonce, uint32_t now_ms);
/* The host, right after opening: the settings are those of a saved game, which
 * nobody can change, and both load their half of it. 1 or 0. */
int ps2_net_game_restore(ps2_net_game_t *game, const ps2_net_saved_t *saved);
/* Reads and sends without waiting. Every frame, in every stage. */
ps2_net_stage_t ps2_net_game_poll(ps2_net_game_t *game, uint32_t now_ms);

/* The guest: asks to come into one of `found`; with -1 it stops asking. */
int ps2_net_game_join(ps2_net_game_t *game, int which);
/* The guest in the lobby: other choices, and "I'm Ready!", which the next
 * change of the settings takes back. 1, or 0 when it cannot be now. */
int ps2_net_game_choose(ps2_net_game_t *game, const ps2_net_person_t *person);
int ps2_net_game_set_ready(ps2_net_game_t *game, int ready);
/* 1 when the guest is ready for the settings as they are now. */
int ps2_net_game_is_ready(const ps2_net_game_t *game);

/* The host: other settings (its own civilization too; those of the guest are
 * its own), puts the guest out, and starts or stops the countdown. 1 or 0. */
int ps2_net_game_change(ps2_net_game_t *game, const ps2_rms_config_t *setup);
int ps2_net_game_eject(ps2_net_game_t *game);
int ps2_net_game_start(ps2_net_game_t *game, int start);

/* 18E020: a message for the other, which comes in order and once, and is a line
 * here too. After a ';' only for the same team (18DF80). 1; 0 when too many wait
 * or there is nothing to say. */
int ps2_net_game_say(ps2_net_game_t *game, const char *text);

/* The session of LOADING: the same on both but for local_player. */
ps2_campaign_session_t *ps2_net_game_session(const ps2_net_game_t *game,
                                             const ps2_los_tables_t *los_tables,
                                             char *message, size_t message_size);
int ps2_net_game_ready(ps2_net_game_t *game, const struct ps2_live_world *w);

/* As those of the match; 0 also while it has not started. */
int ps2_net_game_order(ps2_net_game_t *game, const ps2_net_order_t *order);
int ps2_net_game_step(ps2_net_game_t *game, struct ps2_live_world *w);

/* The line of the original (ps2_ui_string) for `end`, or 0. */
unsigned ps2_net_game_end_string(const ps2_net_game_t *game);

/* Says goodbye if there is somebody and gives the link back. */
void ps2_net_game_close(ps2_net_game_t *game);

/* 1 when a map can be made of it. What comes from the other passes by here. */
int ps2_net_setup_valid(const ps2_rms_config_t *setup);
/* The same, but the map and the civilizations may still be any. */
int ps2_net_setup_offered(const ps2_rms_config_t *setup);
/* 379AE0: the host, when the count ends. */
void ps2_net_setup_draw(ps2_rms_config_t *setup, uint32_t seed);

#endif
