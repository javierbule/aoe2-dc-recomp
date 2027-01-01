#include "dc_net_menu.h"

#include <stdio.h>
#include <string.h>

enum {
    ITEM_NONE, ITEM_CANCEL, ITEM_OK, ITEM_YES, ITEM_NO,
    ITEM_LAN, ITEM_CABLE,
    ITEM_CREATE, ITEM_RESTORE, ITEM_FOUND, /* and the next PS2_NET_FOUND */
    ITEM_START = ITEM_FOUND + PS2_NET_FOUND, ITEM_SETTINGS, ITEM_READY, ITEM_MODE, ITEM_GUEST,
    ITEM_CIV, ITEM_COLOR, ITEM_TEAM, ITEM_CHAT, ITEM_OLDER, ITEM_NEWER,
    ITEM_SAVE, ITEM_RESET, ITEM_MODEM, ITEM_DIAL, ITEM_ANSWER, ITEM_ERASE, ITEM_KEY /* and the next PHONE_KEYS */
};
/* The list of what was said, below the line of the state. */
enum { CHAT_X = 38, CHAT_Y = 284, CHAT_W = 312, CHAT_ROWS = 5, CHAT_FONT = 4,
       EDIT_Y = 358, EDIT_W = 340, EDIT_H = 22, ARROW_X = 354, ARROW_W = 24 };
/* The keys of a telephone. */
enum { PHONE_KEYS = 13, PHONE_X = 221, PHONE_Y = 128, PHONE_W = 60, PHONE_H = 32, PHONE_GAP = 8 };
static const char phone_keys[PHONE_KEYS + 1] = "123456789*0#,";
typedef struct { int id, x, y, w, h; } item_t;

/* Only what the original has no words for. EN, FR, GR, IT, SP (Latin-1). */
static const char *const cable_text[PS2_LANGUAGE_COUNT] = {
    "Serial cable", ("C\xe2" "ble s\xe9rie"), "Serielles Kabel", "Cavo seriale", "Cable serie"};
static const char *const help_text[PS2_LANGUAGE_COUNT] = {
    "Head-to-head games can be played by connecting two consoles with a network adapter, a "
    "serial cable or the modem.",
    "Vous pouvez jouer \xe0 deux en reliant deux consoles avec un adaptateur r\xe9seau, un "
    "c\xe2" "ble s\xe9rie ou le modem.",
    "Zwei Spieler k\xf6nnen gegeneinander antreten, wenn zwei Konsolen \xfc" "ber Netzwerkadapter, "
    "serielles Kabel oder Modem verbunden sind.",
    "\xc8 possibile giocare in due collegando due console con un adattatore di rete, un cavo "
    "seriale o il modem.",
    "Puedes jugar contra otra persona conectando dos consolas con un adaptador de red, un cable "
    "serie o el m\xf3" "dem."};

static const char *const memory_text[PS2_LANGUAGE_COUNT] = {
    "There is not enough free memory for this game.",
    "Il n'y a pas assez de m\xe9moire libre pour cette partie.",
    "F\xfcr dieses Spiel ist nicht genug Speicher frei.",
    "Non c'\xe8 abbastanza memoria libera per questa partita.",
    "No hay bastante memoria libre para esta partida."};
static const char *const address_text[PS2_LANGUAGE_COUNT] = {
    "Preparing the network adapter ... %u s", "Pr\xe9paration de l'adaptateur r\xe9seau ... %u s",
    "Netzwerkadapter wird vorbereitet ... %u s", "Preparazione dell'adattatore di rete ... %u s",
    "Preparando el adaptador de red ... %u s"};

static const char *const modem_text[PS2_LANGUAGE_COUNT] = {
    "Modem", "Modem", "Modem", "Modem", "M\363dem"};
static const char *const number_text[PS2_LANGUAGE_COUNT] = {
    "Telephone number of the other console:", "Num\xe9ro de t\xe9l\xe9phone de l'autre console :",
    "Telefonnummer der anderen Konsole:", "Numero di telefono dell'altra console:",
    "Tel\351fono de la otra consola:"};
static const char *const dial_text[PS2_LANGUAGE_COUNT] = {
    "Call", "Appeler", "Anrufen", "Chiama", "Llamar"};
static const char *const answer_text[PS2_LANGUAGE_COUNT] = {
    "Wait for a call", "Attendre un appel", "Auf Anruf warten", "Attendi una chiamata",
    "Esperar una llamada"};
static const char *const erase_text[PS2_LANGUAGE_COUNT] = {
    "Delete", "Effacer", "L\xf6schen", "Cancella", "Borrar"};
/* By ps2_net_modem_status_t. Those that last have the seconds. */
static const char *const status_text[PS2_NET_MODEM_STATUSES][PS2_LANGUAGE_COUNT] = {
    [PS2_NET_MODEM_STARTING] = {
        "Preparing the modem ... %u s", "Pr\xe9paration du modem ... %u s",
        "Modem wird vorbereitet ... %u s", "Preparazione del modem ... %u s",
        "Preparando el m\xf3" "dem ... %u s"},
    [PS2_NET_MODEM_TONE] = {
        "Waiting for the dial tone ... %u s", "Attente de la tonalit\xe9 ... %u s",
        "Warten auf das Freizeichen ... %u s", "Attesa del segnale di linea ... %u s",
        "Esperando el tono de llamada ... %u s"},
    [PS2_NET_MODEM_DIALING] = {
        "Dialling ... %u s", "Num\xe9rotation ... %u s", "W\xe4hlen ... %u s",
        "Composizione del numero ... %u s", "Marcando ... %u s"},
    [PS2_NET_MODEM_CALLING] = {
        "Calling ... %u s", "Appel en cours ... %u s", "Anruf l\xe4uft ... %u s",
        "Chiamata in corso ... %u s", "Llamando ... %u s"},
    [PS2_NET_MODEM_WAITING] = {
        "Waiting for a call ... %u s", "Attente d'un appel ... %u s",
        "Warten auf einen Anruf ... %u s", "Attesa di una chiamata ... %u s",
        "Esperando una llamada ... %u s"},
    [PS2_NET_MODEM_JOINING] = {
        "The two modems are connecting ... %u s", "Connexion des deux modems ... %u s",
        "Die beiden Modems verbinden sich ... %u s", "Connessione dei due modem ... %u s",
        "Conectando los dos m\xf3" "dems ... %u s"},
    [PS2_NET_MODEM_NO_MODEM] = {
        "No modem has been found in this console.", "Aucun modem n'a \xe9t\xe9 trouv\xe9 dans cette console.",
        "In dieser Konsole wurde kein Modem gefunden.",
        "Non \xe8 stato trovato alcun modem in questa console.",
        "No se ha encontrado ning\xfan m\xf3" "dem en esta consola."},
    [PS2_NET_MODEM_NO_TONE] = {
        "There is no dial tone. Check the telephone cable.",
        "Pas de tonalit\xe9. V\xe9rifiez le c\xe2" "ble t\xe9l\xe9phonique.",
        "Kein Freizeichen. \xdc" "berpr\xfc" "fen Sie das Telefonkabel.",
        "Nessun segnale di linea. Controlla il cavo telefonico.",
        "No hay tono de llamada. Comprueba el cable del tel\xe9" "fono."},
    [PS2_NET_MODEM_BUSY] = {
        "The line is engaged.", "La ligne est occup\xe9" "e.", "Die Leitung ist besetzt.",
        "La linea \xe8 occupata.", "La l\xednea est\xe1 ocupada."},
    [PS2_NET_MODEM_NO_ANSWER] = {
        "Nobody answers.", "Pas de r\xe9ponse.", "Niemand meldet sich.", "Nessuna risposta.",
        "Nadie contesta."},
    [PS2_NET_MODEM_NO_CARRIER] = {
        "The two modems could not connect.", "Les deux modems n'ont pas pu se connecter.",
        "Die beiden Modems konnten sich nicht verbinden.",
        "I due modem non sono riusciti a collegarsi.",
        "Los dos m\xf3" "dems no han podido conectarse."},
    [PS2_NET_MODEM_DROPPED] = {
        "The telephone line has been cut off.", "La communication t\xe9l\xe9phonique a \xe9t\xe9 coup\xe9" "e.",
        "Die Telefonverbindung wurde unterbrochen.", "La comunicazione telefonica \xe8 caduta.",
        "Se ha cortado la llamada."},
    [PS2_NET_MODEM_NO_NUMBER] = {
        "Enter a telephone number.", "Entrez un num\xe9ro de t\xe9l\xe9phone.",
        "Geben Sie eine Telefonnummer ein.", "Inserisci un numero di telefono.",
        "Escribe un n\xfamero de tel\xe9" "fono."}};

static const char *own_text(const char *const texts[PS2_LANGUAGE_COUNT]) {
    const int language = ps2_ui_language();
    return texts[language >= 0 && language < PS2_LANGUAGE_COUNT ? language : 0];
}

const char *dc_net_menu_help(void) { return own_text(help_text); }

const char *dc_net_menu_text(unsigned message) {
    if(message == DC_NET_MENU_NO_MEMORY || message == DC_NET_MENU_MODEM + PS2_NET_MODEM_NO_MEMORY)
        return own_text(memory_text);
    if(message < DC_NET_MENU_MODEM || message >= DC_NET_MENU_MODEM + PS2_NET_MODEM_STATUSES)
        return ps2_ui_string(message);
    message -= DC_NET_MENU_MODEM; /* those without words are over at once */
    return own_text(status_text[status_text[message][0] != NULL ? message : PS2_NET_MODEM_STARTING]);
}

static int is_host(const dc_net_menu_t *m) { return m->game->self == PS2_NET_HOST; }
static int own_slot(const dc_net_menu_t *m) { return m->game->self - 1; }

static void add(item_t *items, int *count, int id, int x, int y, int w, int h) {
    items[(*count)++] = (item_t){id, x, y, w, h};
}

static int chat_rows(const dc_net_menu_t *m) {
    int rows = 0;
    for(int i = 0; i < m->line_count; ++i)
        rows += m->rows[i];
    return rows;
}

/* Why somebody cannot come in is long, and there is nobody to talk with. */
static int shows_list(const dc_net_menu_t *m) {
    return m->game->stage != PS2_NET_MEETING || m->game->refused == PS2_NET_REFUSED_NONE;
}

static int list_items(const dc_net_menu_t *m, item_t items[DC_NET_MENU_ITEMS]) {
    const ps2_net_game_t *g = m->game;
    int n = 0;
    switch(m->step) {
    case DC_NET_MENU_WAY:
        add(items, &n, ITEM_LAN, 140, 150, 360, 34);
        add(items, &n, ITEM_CABLE, 140, 196, 360, 34);
        add(items, &n, ITEM_MODEM, 140, 242, 360, 34);
        add(items, &n, ITEM_CANCEL, 56, 384, 128, 26);
        break;
    case DC_NET_MENU_PHONE:
        for(int i = 0; i < PHONE_KEYS; ++i)
            add(items, &n, ITEM_KEY + i, PHONE_X + (PHONE_W + PHONE_GAP) * (i % 3),
                PHONE_Y + (PHONE_H + PHONE_GAP) * (i / 3), PHONE_W, PHONE_H);
        add(items, &n, ITEM_ERASE, PHONE_X + PHONE_W + PHONE_GAP,
            PHONE_Y + (PHONE_H + PHONE_GAP) * 4, 2 * PHONE_W + PHONE_GAP, PHONE_H);
        add(items, &n, ITEM_CANCEL, 56, 384, 128, 26);
        add(items, &n, ITEM_ANSWER, 200, 384, 220, 26);
        add(items, &n, ITEM_DIAL, 436, 384, 128, 26);
        break;
    case DC_NET_MENU_CALL:
        add(items, &n, ITEM_CANCEL, 56, 384, 128, 26);
        break;
    case DC_NET_MENU_GAMES:
        for(int i = 0; i < PS2_NET_FOUND; ++i)
            if(g->found[i].nonce != 0)
                add(items, &n, ITEM_FOUND + i, 72, 94 + 24 * i, 500, 22);
        add(items, &n, ITEM_CANCEL, 56, 384, 128, 26);
        add(items, &n, ITEM_CREATE, 200, 384, 128, 26);
        add(items, &n, ITEM_RESTORE, 344, 384, 220, 26);
        break;
    case DC_NET_MENU_SETUP:
        if(g->saved.id == 0) {
            const int y = 72 + 27 * own_slot(m);
            add(items, &n, ITEM_CIV, 190, y, 118, 24);
            add(items, &n, ITEM_COLOR, 314, y, 26, 24);
            add(items, &n, ITEM_TEAM, 346, y, 26, 24);
            if(is_host(m)) {
                add(items, &n, ITEM_MODE, 38, 194, 234, 26);
                add(items, &n, ITEM_RESET, 276, 194, 106, 26);
            }
        }
        if(is_host(m)) {
            if(g->stage == PS2_NET_LOBBY)
                add(items, &n, ITEM_GUEST, 24, 99, 162, 24);
            add(items, &n, ITEM_START, 20, 398, 152, 30);
            if(g->saved.id == 0) {
                add(items, &n, ITEM_SETTINGS, 176, 398, 166, 30);
                add(items, &n, ITEM_SAVE, 346, 398, 138, 30);
            }
        } else
            add(items, &n, ITEM_READY, 20, 398, 230, 30);
        add(items, &n, ITEM_CANCEL, 488, 398, 122, 30);
        add(items, &n, ITEM_CHAT, CHAT_X, EDIT_Y, EDIT_W, EDIT_H);
        if(shows_list(m) && m->scroll < chat_rows(m) - CHAT_ROWS)
            add(items, &n, ITEM_OLDER, ARROW_X, CHAT_Y, ARROW_W, 24);
        if(shows_list(m) && m->scroll > 0)
            add(items, &n, ITEM_NEWER, ARROW_X, CHAT_Y + 48, ARROW_W, 24);
        break;
    case DC_NET_MENU_EJECT:
    case DC_NET_MENU_KEEP:
    case DC_NET_MENU_ANEW:
        add(items, &n, ITEM_YES, 186, 301, 114, 26);
        add(items, &n, ITEM_NO, 340, 301, 114, 26);
        break;
    default:
        add(items, &n, ITEM_OK, 265, 301, 114, 26);
        break;
    }
    return n;
}

static void keep_selected(dc_net_menu_t *m) {
    item_t items[DC_NET_MENU_ITEMS];
    const int count = list_items(m, items);
    for(int i = 0; i < count; ++i)
        if(items[i].id == m->selected)
            return;
    m->selected = items[0].id;
    for(int i = 0; i < count; ++i)
        if(items[i].id == ITEM_START || items[i].id == ITEM_READY)
            m->selected = items[i].id;
}

static void go(dc_net_menu_t *m, dc_net_menu_step_t step, int selected) {
    m->step = step;
    m->selected = selected;
    keep_selected(m);
}

static void say(dc_net_menu_t *m, unsigned message, const char *name, dc_net_menu_step_t after) {
    m->message = message;
    m->after = after;
    snprintf(m->name, sizeof m->name, "%s", name[0] != '\0' ? name : ps2_ui_string(9646));
    go(m, DC_NET_MENU_MESSAGE, ITEM_OK);
}

static void note(dc_net_menu_t *m, unsigned text) {
    m->note = text;
    m->note_since = m->now;
}

/* 37A4D0 */
static void add_line(dc_net_menu_t *m, const char *text) {
    const int bottom = m->scroll == 0;
    int rows;
    if(m->line_count == DC_NET_MENU_LINES) {
        memmove(m->rows, m->rows + 1, sizeof m->rows - sizeof *m->rows);
        memmove(m->line, m->line + 1, sizeof m->line - sizeof *m->line);
        --m->line_count;
    }
    snprintf(m->line[m->line_count], sizeof *m->line, "%s", text);
    rows = ps2_ui_text_lines(CHAT_FONT, CHAT_W, text);
    m->rows[m->line_count++] = (uint8_t)(rows < 1 ? 1 : rows > 99 ? 99 : rows);
    if(!bottom) /* who reads what is above goes on reading it */
        m->scroll += rows < 1 ? 1 : rows;
    if(m->scroll > chat_rows(m) - CHAT_ROWS)
        m->scroll = chat_rows(m) > CHAT_ROWS ? chat_rows(m) - CHAT_ROWS : 0;
}

/* 188EA0 */
static void read_lines(dc_net_menu_t *m) {
    const ps2_net_game_t *g = m->game;
    char text[sizeof *m->line];
    if(g->line_count - m->heard > PS2_NET_LINES)
        m->heard = g->line_count - PS2_NET_LINES;
    for(; m->heard != g->line_count; ++m->heard) {
        const ps2_net_line_t *l = &g->line[m->heard % PS2_NET_LINES];
        snprintf(text, sizeof text, "%s%s: %s", l->team ? ps2_ui_string(12108) : "",
                 l->player == g->self ? g->person.name : g->guest.name, l->text);
        add_line(m, text);
    }
}

/* 37A610: what the list says of the countdown. */
static void count_lines(dc_net_menu_t *m) {
    const int now = m->game->count;
    char text[sizeof *m->line];
    if(now == m->count)
        return;
    if(now == 0) {
        if(m->game->stage <= PS2_NET_LOBBY)
            add_line(m, ps2_ui_string(12109));
        return;
    }
    if(now == 1)
        add_line(m, ps2_ui_string(12107));
    else if(m->count == 0 || now == 5) {
        snprintf(text, sizeof text, ps2_ui_string(12106), now);
        add_line(m, text);
    }
    if(m->count == 0) {
        add_line(m, ps2_ui_string(12110));
        add_line(m, ps2_ui_string(12111));
        add_line(m, ps2_ui_string(12118));
    }
}

static uint32_t next_nonce(dc_net_menu_t *m) {
    m->nonce = m->nonce * 1103515245u + 12345u + m->now;
    return m->nonce != 0 ? m->nonce : 1;
}

static void link_failed(dc_net_menu_t *m) {
    unsigned why = 9617;
    ps2_net_game_close(m->game);
    if(m->links.reason != NULL)
        why = m->links.reason(m->links.context, m->way);
    say(m, why, "", m->way == DC_NET_WAY_MODEM ? DC_NET_MENU_PHONE : DC_NET_MENU_WAY);
}

static void clear_chat(dc_net_menu_t *m) {
    m->text[0] = '\0';
    m->cursor = 0;
    m->heard = 0;
    m->line_count = m->scroll = 0;
}

/* The link that is open stays: another address may take a quarter of a minute. */
static int open_game(dc_net_menu_t *m, const ps2_rms_config_t *setup) {
    m->asked = -1;
    m->have_half = 0;
    m->note = 0;
    m->count = 0;
    m->since = m->now;
    clear_chat(m);
    return ps2_net_game_again(m->game, &m->links.link[m->way], setup, &m->person, &m->prints,
                              next_nonce(m), m->now);
}

/* Looks for games, or makes one with m->setup. */
static int begin(dc_net_menu_t *m, int host) {
    m->setup.seed = next_nonce(m);
    m->made |= host != 0;
    if(open_game(m, host ? &m->setup : NULL) < 0) {
        link_failed(m);
        return -1;
    }
    go(m, host ? DC_NET_MENU_SETUP : DC_NET_MENU_GAMES, host ? ITEM_SETTINGS : ITEM_CREATE);
    return 1;
}

static void look(dc_net_menu_t *m) { (void)begin(m, 0); }

/* With no number it waits for the other to call. */
static void call(dc_net_menu_t *m, const char *number) {
    if(m->links.dial == NULL || m->links.doing == NULL)
        return;
    m->way = DC_NET_WAY_MODEM;
    m->links.dial(m->links.context, number);
    if(begin(m, 0) > 0) {
        m->doing = PS2_NET_MODEM_STARTING;
        go(m, DC_NET_MENU_CALL, ITEM_CANCEL);
    }
}

static int press_key(dc_net_menu_t *m, char key) {
    const size_t length = strlen(m->number);
    if(length + 1 >= sizeof m->number)
        return 0;
    m->number[length] = key;
    m->number[length + 1] = '\0';
    return 1;
}

static int erase_key(dc_net_menu_t *m) {
    const size_t length = strlen(m->number);
    if(length > 0)
        m->number[length - 1] = '\0';
    return length > 0;
}

/* 37F7D0: nobody has the colour of a person. */
static void part_colors(ps2_rms_config_t *s, int first) {
    for(int i = first; i < 4; ++i)
        for(int tries = 0, same = 1; same && tries < 8; ++tries) {
            same = 0;
            for(int k = 0; k < i; ++k)
                same |= s->player_color[k] == s->player_color[i];
            if(same)
                s->player_color[i] = (s->player_color[i] + 1) % 8;
        }
}

void dc_net_menu_fix_setup(ps2_rms_config_t *s) {
    int *civs[4] = {&s->player_civ, &s->ai_civ, &s->ai_civ_extra[0], &s->ai_civ_extra[1]};
    for(int i = 0; i < 4; ++i)
        if(*civs[i] < 1 || *civs[i] >= (int)GENIE_CIV_COUNT)
            *civs[i] = PS2_NET_CIV_ANY;
    part_colors(s, 1);
    s->rules = PS2_RULES_CURRENT;
    s->people = 1 << PS2_NET_HOST | 1 << PS2_NET_GUEST;
}

void dc_net_menu_open(dc_net_menu_t *m, ps2_net_game_t *game, const dc_net_menu_links_t *links,
                      const ps2_net_prints_t *prints, const char *name,
                      const ps2_rms_config_t *setup, uint32_t seed, uint32_t now_ms) {
    memset(m, 0, sizeof *m);
    m->game = game;
    m->links = *links;
    m->prints = *prints;
    m->setup = *setup;
    m->nonce = seed;
    m->now = now_ms;
    m->asked = -1;
    snprintf(m->person.name, sizeof m->person.name, "%s",
             name[0] != '\0' ? name : ps2_ui_string(9646));
    if(links->number != NULL)
        snprintf(m->number, sizeof m->number, "%s", links->number);
    m->person.civ = (uint8_t)setup->player_civ;
    m->person.color = (uint8_t)setup->player_color[0];
    m->person.team = (uint8_t)setup->player_team[0];
    go(m, DC_NET_MENU_WAY, ITEM_LAN);
}

void dc_net_menu_close(dc_net_menu_t *m) {
    if(m->result != DC_NET_MENU_PLAY)
        ps2_net_game_close(m->game);
}

void dc_net_menu_set_setup(dc_net_menu_t *m, const ps2_rms_config_t *setup) {
    ps2_rms_config_t s = *setup;
    const ps2_rms_config_t *now = &m->game->setup;
    /* The colour of the guest is its own: it is the others that change. */
    if(m->game->stage == PS2_NET_LOBBY)
        s.player_color[1] = now->player_color[1];
    part_colors(&s, m->game->stage == PS2_NET_LOBBY ? 2 : 1); /* two people may share one */
    s.seed = now->seed;
    s.rules = now->rules;
    s.people = now->people;
    if(ps2_net_game_change(m->game, &s))
        m->setup = m->game->setup;
}

void dc_net_menu_restore(dc_net_menu_t *m, const ps2_rms_config_t *setup,
                         const ps2_net_saved_t *saved) {
    const ps2_rms_config_t own = m->setup;
    if(setup == NULL || saved == NULL || saved->id == 0 || !ps2_net_setup_valid(setup)) {
        say(m, 9719, "", DC_NET_MENU_GAMES);
        return;
    }
    if(open_game(m, setup) < 0) {
        link_failed(m);
        return;
    }
    (void)ps2_net_game_restore(m->game, saved);
    m->setup = own;
    m->have_half = 1;
    go(m, DC_NET_MENU_SETUP, ITEM_START);
}

void dc_net_menu_fail(dc_net_menu_t *m, unsigned message) {
    m->result = DC_NET_MENU_STAY;
    if(open_game(m, NULL) < 0)
        link_failed(m);
    else
        say(m, message, "", DC_NET_MENU_GAMES);
}

void dc_net_menu_tell(dc_net_menu_t *m, unsigned message) {
    if(m->step == DC_NET_MENU_SETUP)
        say(m, message, "", DC_NET_MENU_SETUP);
}

void dc_net_menu_half(dc_net_menu_t *m, int found) {
    m->have_half = found ? 1 : -1;
    if(!found && m->step == DC_NET_MENU_SETUP)
        say(m, 9719, "", DC_NET_MENU_SETUP);
}

/* 377F70: civilization, colour and team of the player here, one more. With the
 * colour of the other both lead one people (2FC350). */
static void change_own(dc_net_menu_t *m, int item, int delta) {
    ps2_rms_config_t s = m->game->setup;
    const int slot = own_slot(m);
    int civ = slot == 0 ? s.player_civ : s.ai_civ, color = s.player_color[slot];
    int team = s.player_team[slot];
    if(!is_host(m) && m->game->wish_seen != m->game->wish) { /* not in the settings yet */
        civ = m->person.civ;
        color = m->person.color;
        team = m->person.team;
    }
    if(item == ITEM_CIV)
        civ = (civ + delta + 14) % 14; /* the last one is any (375000) */
    else if(item == ITEM_TEAM)
        team = (team + delta + 5) % 5;
    else
        for(int tries = 0, taken = 1; taken && tries < 8; ++tries) {
            color = (color + delta + 8) % 8;
            taken = 0;
            for(int i = 0; i < s.player_count; ++i)
                taken |= i > 1 && s.player_color[i] == color; /* the two may share one */
        }
    m->person.civ = (uint8_t)civ;
    m->person.color = (uint8_t)color;
    m->person.team = (uint8_t)team;
    if(!is_host(m)) {
        (void)ps2_net_game_choose(m->game, &m->person);
        return;
    }
    s.player_civ = civ;
    s.player_color[slot] = color;
    s.player_team[slot] = team;
    if(ps2_net_game_change(m->game, &s))
        m->setup = m->game->setup;
}

static void cancel(dc_net_menu_t *m) {
    switch(m->step) {
    case DC_NET_MENU_WAY:
        m->result = DC_NET_MENU_CLOSED;
        break;
    case DC_NET_MENU_GAMES:
        if(m->asked >= 0) { /* it only stops asking */
            m->asked = -1;
            (void)ps2_net_game_join(m->game, -1);
            break;
        }
        ps2_net_game_close(m->game);
        clear_chat(m);
        if(m->way == DC_NET_WAY_MODEM) /* it hangs up */
            go(m, DC_NET_MENU_PHONE, ITEM_DIAL);
        else
            go(m, DC_NET_MENU_WAY, m->way == DC_NET_WAY_LAN ? ITEM_LAN : ITEM_CABLE);
        break;
    case DC_NET_MENU_PHONE:
        go(m, DC_NET_MENU_WAY, ITEM_MODEM);
        break;
    case DC_NET_MENU_CALL:
        ps2_net_game_close(m->game);
        go(m, DC_NET_MENU_PHONE, ITEM_DIAL);
        break;
    case DC_NET_MENU_SETUP:
        if(is_host(m) && m->game->count != 0)
            (void)ps2_net_game_start(m->game, 0);
        else
            look(m);
        break;
    case DC_NET_MENU_EJECT:
        go(m, DC_NET_MENU_SETUP, ITEM_GUEST);
        break;
    case DC_NET_MENU_KEEP:
        go(m, DC_NET_MENU_SETUP, ITEM_SAVE);
        break;
    case DC_NET_MENU_ANEW:
        go(m, DC_NET_MENU_SETUP, ITEM_RESET);
        break;
    default:
        if(m->after == DC_NET_MENU_GAMES)
            look(m);
        else
            go(m, m->after, ITEM_NONE);
        break;
    }
}

int dc_net_menu_writes(const dc_net_menu_t *m) {
    return m->result == DC_NET_MENU_STAY && m->step == DC_NET_MENU_SETUP &&
           m->selected == ITEM_CHAT;
}

void dc_net_menu_send(dc_net_menu_t *m) {
    if(m->text[0] == '\0' || !ps2_net_game_say(m->game, m->text))
        return; /* what cannot go yet stays in its place */
    m->text[0] = '\0';
    m->cursor = 0;
    m->scroll = 0;
}

void dc_net_menu_stop_writing(dc_net_menu_t *m) {
    if(m->step == DC_NET_MENU_SETUP && m->selected == ITEM_CHAT)
        go(m, m->step, is_host(m) ? ITEM_START : ITEM_READY);
}

static void dial_number(dc_net_menu_t *m) {
    if(ps2_net_modem_number_valid(m->number))
        call(m, m->number);
    else
        say(m, DC_NET_MENU_MODEM + PS2_NET_MODEM_NO_NUMBER, "", DC_NET_MENU_PHONE);
}

int dc_net_menu_phone_key(dc_net_menu_t *m, int code) {
    if(m->result != DC_NET_MENU_STAY || m->step != DC_NET_MENU_PHONE)
        return 0;
    if(code == 8)
        return erase_key(m);
    if(code == 13)
        dial_number(m);
    else
        return code > 0 && code < 0x80 && strchr(phone_keys, code) != NULL &&
               press_key(m, (char)code);
    return 1;
}

static void press(dc_net_menu_t *m) {
    ps2_net_game_t *g = m->game;
    const int item = m->selected;
    if(item >= ITEM_KEY && item < ITEM_KEY + PHONE_KEYS) {
        (void)press_key(m, phone_keys[item - ITEM_KEY]);
        return;
    }
    if(item >= ITEM_FOUND && item < ITEM_FOUND + PS2_NET_FOUND) {
        const ps2_net_found_t *f = &g->found[item - ITEM_FOUND];
        if(f->refused != PS2_NET_REFUSED_NONE)
            say(m, 9699, f->name, DC_NET_MENU_GAMES);
        else if(f->full)
            say(m, 12116, f->name, DC_NET_MENU_GAMES);
        else if(ps2_net_game_join(g, item - ITEM_FOUND)) {
            m->asked = item - ITEM_FOUND;
            m->since = m->now;
        }
        return;
    }
    switch(item) {
    case ITEM_LAN:
    case ITEM_CABLE:
        m->way = item == ITEM_LAN ? DC_NET_WAY_LAN : DC_NET_WAY_CABLE;
        look(m);
        break;
    case ITEM_MODEM: go(m, DC_NET_MENU_PHONE, ITEM_KEY); break;
    case ITEM_ERASE: (void)erase_key(m); break;
    case ITEM_ANSWER: call(m, ""); break;
    case ITEM_DIAL: dial_number(m); break;
    case ITEM_CREATE: (void)begin(m, 1); break;
    case ITEM_RESTORE: m->result = DC_NET_MENU_SAVED; break;
    case ITEM_START:
        if(g->count != 0)
            (void)ps2_net_game_start(g, 0);
        else if(g->saved.id == 0 && g->setup.player_count > 2 &&
                (g->setup.map_index == 5 || g->setup.map_index == 11))
            say(m, 2511, "", DC_NET_MENU_SETUP); /* 379440 */
        else if(g->setup.player_count == 2 && g->setup.player_color[0] == g->setup.player_color[1])
            say(m, 0x25C6, "", DC_NET_MENU_SETUP); /* 379440: one people is not a game */
        else if(!ps2_net_game_start(g, 1))
            note(m, 9665);
        break;
    case ITEM_SETTINGS:
        if(g->count == 0)
            m->result = DC_NET_MENU_SETTINGS;
        break;
    case ITEM_SAVE: /* 377F70 */
        if(m->links.card == NULL)
            say(m, 50118, "", DC_NET_MENU_SETUP);
        else if(g->count == 0)
            go(m, DC_NET_MENU_KEEP, ITEM_YES);
        break;
    case ITEM_RESET:
        if(g->count == 0)
            go(m, DC_NET_MENU_ANEW, ITEM_YES);
        break;
    case ITEM_READY:
        if(g->saved.id != 0 && m->have_half != 1)
            say(m, 9719, "", DC_NET_MENU_SETUP);
        else
            (void)ps2_net_game_set_ready(g, g->agreed == 0);
        break;
    case ITEM_MODE: {
        ps2_rms_config_t s = g->setup;
        s.game_mode = (s.game_mode + 1) % 3;
        ps2_rms_fix_mode(&s);
        if(ps2_net_game_change(g, &s))
            m->setup = g->setup;
        break;
    }
    case ITEM_GUEST: go(m, DC_NET_MENU_EJECT, ITEM_NO); break;
    case ITEM_CIV:
    case ITEM_COLOR:
    case ITEM_TEAM: change_own(m, item, 1); break;
    case ITEM_CHAT:
        if(m->text[0] == '\0')
            m->result = DC_NET_MENU_WRITE;
        else
            dc_net_menu_send(m);
        break;
    case ITEM_OLDER: ++m->scroll; break;
    case ITEM_NEWER: --m->scroll; break;
    case ITEM_YES:
        if(m->step == DC_NET_MENU_ANEW) {
            m->result = DC_NET_MENU_RESET;
            go(m, DC_NET_MENU_SETUP, ITEM_RESET);
            break;
        }
        if(m->step == DC_NET_MENU_KEEP) {
            m->result = DC_NET_MENU_SAVE;
            go(m, DC_NET_MENU_SETUP, ITEM_SAVE);
            break;
        }
        (void)ps2_net_game_eject(g);
        go(m, DC_NET_MENU_SETUP, ITEM_SETTINGS);
        break;
    default: cancel(m); break;
    }
}

/* The nearest one that way, as in the other screens (ps2_menu_move). */
static void move(dc_net_menu_t *m, int direction) {
    item_t items[DC_NET_MENU_ITEMS], from = {0};
    const int count = list_items(m, items);
    int best = 0;
    for(int i = 0; i < count; ++i)
        if(items[i].id == m->selected)
            from = items[i];
    for(int i = 0; i < count; ++i) {
        const int dx = items[i].x + items[i].w / 2 - from.x - from.w / 2;
        const int dy = items[i].y + items[i].h / 2 - from.y - from.h / 2;
        const int along = direction == 0 ? -dy : direction == 1 ? dy : direction == 2 ? -dx : dx;
        const int across = direction < 2 ? dx : dy;
        const int score = along + 2 * (across < 0 ? -across : across);
        if(along > 0 && (best == 0 || score < best)) {
            best = score;
            m->selected = items[i].id;
        }
    }
}

int dc_net_menu_input(dc_net_menu_t *m, int direction, int accept, int back) {
    if(m->result != DC_NET_MENU_STAY)
        return 0;
    keep_selected(m);
    if(back)
        cancel(m);
    else if(accept)
        press(m);
    else if(direction >= 0)
        move(m, direction);
    else
        return 0;
    return 1;
}

int dc_net_menu_hit(const dc_net_menu_t *m, int x, int y) {
    item_t items[DC_NET_MENU_ITEMS];
    const int count = list_items(m, items);
    for(int i = 0; i < count; ++i)
        if(x >= items[i].x && x < items[i].x + items[i].w && y >= items[i].y &&
           y < items[i].y + items[i].h)
            return items[i].id;
    return -1;
}

static uint32_t mix(uint32_t sum, uint32_t value) { return (sum ^ value) * 16777619u; }

/* Everything that the screen shows and the other or the time can change. */
static uint32_t shown(const dc_net_menu_t *m) {
    const ps2_net_game_t *g = m->game;
    uint32_t sum = mix(mix(2166136261u, m->step), m->message);
    sum = mix(mix(mix(sum, m->note), (uint32_t)m->selected), (uint32_t)(m->asked + 1));
    sum = mix(mix(sum, m->now - m->since >= DC_NET_MENU_SEARCH_MS), (uint32_t)m->have_half);
    sum = mix(mix(mix(sum, m->heard), (uint32_t)m->line_count), (uint32_t)m->scroll);
    sum = mix(mix(sum, g->linked), g->linked ? 0 : (m->now - m->since) / 1000);
    sum = mix(mix(mix(sum, g->stage), g->count), (uint32_t)ps2_net_game_is_ready(g));
    sum = mix(mix(mix(sum, g->refused), g->agreed), m->doing);
    for(int i = 0; i < PS2_NET_FOUND; ++i) {
        const ps2_net_found_t *f = &g->found[i];
        sum = mix(mix(mix(sum, f->nonce), f->refused), f->full);
        sum = mix(sum, (uint32_t)f->setup.game_mode << 8 | (uint32_t)f->setup.map_index);
    }
    sum = ps2_net_crc(sum, (const uint8_t *)g->guest.name, sizeof g->guest.name);
    /* memset when it was opened, and only whole copies after. */
    return ps2_net_crc(sum, (const uint8_t *)&g->setup, sizeof g->setup);
}

int dc_net_menu_update(dc_net_menu_t *m, uint32_t now_ms) {
    ps2_net_game_t *g = m->game;
    const uint32_t before = m->seen;
    const int linked = g->linked;
    ps2_net_stage_t stage;
    m->now = now_ms;
    if(!g->open || m->step == DC_NET_MENU_WAY)
        return 0;
    stage = ps2_net_game_poll(g, now_ms);
    if(stage == PS2_NET_ENDED) {
        if(g->end == PS2_NET_END_LINK)
            link_failed(m);
        else {
            const unsigned why = ps2_net_game_end_string(g);
            if(open_game(m, NULL) < 0) /* under the message it looks already */
                link_failed(m);
            else
                say(m, why != 0 ? why : 12117, "", DC_NET_MENU_GAMES);
        }
        if(m->result == DC_NET_MENU_SETTINGS || m->result == DC_NET_MENU_WRITE ||
           m->result == DC_NET_MENU_SAVE || m->result == DC_NET_MENU_RESET)
            m->result = DC_NET_MENU_STAY;
    } else if(m->step == DC_NET_MENU_CALL) {
        const uint8_t doing = (uint8_t)m->links.doing(m->links.context);
        if(g->linked)
            go(m, DC_NET_MENU_GAMES, ITEM_CREATE);
        else if(doing != m->doing)
            m->since = now_ms;
        m->doing = doing;
    } else if(stage == PS2_NET_LOADING)
        m->result = DC_NET_MENU_PLAY;
    else if(stage == PS2_NET_LOBBY && m->step == DC_NET_MENU_GAMES) {
        m->asked = -1;
        go(m, DC_NET_MENU_SETUP, ITEM_READY);
        if(g->saved.id != 0) {
            m->have_half = -1;
            m->result = DC_NET_MENU_HALF;
        }
    } else if(m->step == DC_NET_MENU_GAMES && m->asked >= 0 &&
              now_ms - m->since >= DC_NET_MENU_SEARCH_MS) {
        m->asked = -1;
        (void)ps2_net_game_join(g, -1);
        say(m, 12117, "", DC_NET_MENU_GAMES);
    } else if(stage == PS2_NET_MEETING && m->step == DC_NET_MENU_EJECT)
        go(m, DC_NET_MENU_SETUP, ITEM_SETTINGS); /* it went by itself */
    if(g->linked && !linked) /* only from now on can a game be heard */
        m->since = now_ms;
    read_lines(m);
    count_lines(m);
    if(m->count != 0 && g->count == 0 && stage <= PS2_NET_LOBBY)
        note(m, 12109);
    else if(m->count == 0 && g->count != 0)
        m->note = 0;
    m->count = g->count;
    if(m->note != 0 && now_ms - m->note_since >= DC_NET_MENU_NOTE_MS)
        m->note = 0;
    keep_selected(m);
    m->seen = shown(m);
    return m->seen != before;
}

/* A name as wide as its place: fifteen letters may be too many. */
static const char *fitting(const char *name, int width, char *out, size_t size) {
    snprintf(out, size, "%s", name);
    while(out[0] != '\0' && ps2_ui_text_width(2, out) > width && ps2_ui_text_width(3, out) > width &&
          ps2_ui_text_width(4, out) > width)
        out[strlen(out) - 1] = '\0';
    return out;
}

static void line_of_setup(const dc_net_menu_t *m, char *out, size_t size) {
    const ps2_net_game_t *g = m->game;
    if(!g->linked)
        snprintf(out, size, own_text(address_text), (unsigned)((m->now - m->since) / 1000));
    else if(g->count != 0)
        snprintf(out, size, ps2_ui_string(12106), g->count);
    else if(m->note != 0)
        snprintf(out, size, "%s", ps2_ui_string(m->note));
    else if(g->stage == PS2_NET_MEETING && g->refused != PS2_NET_REFUSED_NONE)
        snprintf(out, size, ps2_ui_string(9698),
                 g->refused_name[0] != '\0' ? g->refused_name : ps2_ui_string(9646));
    else if(g->stage == PS2_NET_MEETING)
        snprintf(out, size, "%s", ps2_ui_string(1108));
    else if(is_host(m) && ps2_net_game_is_ready(g))
        snprintf(out, size, "%s: %s", g->guest.name, ps2_ui_string(9663));
    else if(is_host(m) || g->agreed == 0)
        snprintf(out, size, "%s", ps2_ui_string(9665));
    else
        snprintf(out, size, ps2_ui_string(9720), g->guest.name);
}

static int draw_chat(const dc_net_menu_t *m, const dc_net_menu_draw_t *d) {
    const int list = shows_list(m);
    const int height = ps2_ui_font_height(CHAT_FONT);
    const int step = height * CHAT_ROWS <= EDIT_Y - CHAT_Y - 4 ? height :
                     (EDIT_Y - CHAT_Y - 4) / CHAT_ROWS;
    int row = chat_rows(m);
    /* Row 0 of the screen is this one of all there are. */
    const int first = row > CHAT_ROWS ? row - CHAT_ROWS - m->scroll : 0;
    row = 0;
    for(int i = 0; list && i < m->line_count; ++i)
        for(int k = 0; k < m->rows[i]; ++k, ++row)
            if(row >= first && row < first + CHAT_ROWS)
                d->line(d->context, CHAT_FONT, CHAT_X, CHAT_Y + (row - first) * step, CHAT_W,
                        m->line[i], k);
    d->edit(d->context, CHAT_X, EDIT_Y, EDIT_W, EDIT_H, m->text, m->cursor,
            m->selected == ITEM_CHAT);
    return (list && first > 0 && d->button(d->context, ARROW_X, CHAT_Y, ARROW_W, 24, "^",
                                   m->selected == ITEM_OLDER) < 0) ||
           (list && m->scroll > 0 && d->button(d->context, ARROW_X, CHAT_Y + 48, ARROW_W, 24, "v",
                                       m->selected == ITEM_NEWER) < 0) ? -1 : 0;
}

static int draw_setup(const dc_net_menu_t *m, const dc_net_menu_draw_t *d) {
    const ps2_net_game_t *g = m->game;
    const ps2_rms_config_t *s = &g->setup;
    const int civs[4] = {s->player_civ, s->ai_civ, s->ai_civ_extra[0], s->ai_civ_extra[1]};
    char text[320], number[4];
    if(d->setup(d->context) < 0)
        return -1;
    d->text(d->context, 188, 10, 264, 30, ps2_ui_string(9639), PS2_ALIGN_CENTER);
    d->text(d->context, 28, 46, 156, 20, ps2_ui_string(9680), PS2_ALIGN_LEFT);
    d->text(d->context, 190, 46, 118, 20, ps2_ui_string(9681), PS2_ALIGN_LEFT);
    d->text(d->context, 314, 46, 70, 20, ps2_ui_string(9647), PS2_ALIGN_RIGHT);
    for(int i = 0; i < 4; ++i) {
        const int y = 72 + 27 * i, own = i == own_slot(m);
        const int there = i < 2 ? own || g->stage != PS2_NET_MEETING : i < s->player_count;
        const char *name = own ? g->person.name : !there ? ps2_ui_string(i < 2 ? 9685 : 9684) :
                           i < 2 ? g->guest.name : ps2_ui_string(9683);
        const int can = own && g->saved.id == 0;
        char shown_name[48];
        name = fitting(name, 156, shown_name, sizeof shown_name);
        if(i == 1 && is_host(m) && there) {
            if(d->button(d->context, 24, y, 162, 24, name, m->selected == ITEM_GUEST) < 0)
                return -1;
        } else
            d->text(d->context, 28, y, 156, 24, name, PS2_ALIGN_LEFT);
        if(!there)
            continue;
        if(d->button(d->context, 190, y, 118, 24, d->civ(civs[i]),
                     can && m->selected == ITEM_CIV) < 0)
            return -1;
        d->color(d->context, 314, y, 26, 24, s->player_color[i], can && m->selected == ITEM_COLOR);
        snprintf(number, sizeof number, s->player_team[i] == 0 ? "-" : "%d",
                 s->player_team[i] & 7);
        if(d->button(d->context, 346, y, 26, 24, number, can && m->selected == ITEM_TEAM) < 0)
            return -1;
    }
    if(d->button(d->context, 38, 194, 234, 26, d->mode(s->game_mode),
                 m->selected == ITEM_MODE) < 0)
        return -1;
    if(is_host(m) && g->saved.id == 0 &&
       d->button(d->context, 276, 194, 106, 26, ps2_ui_string(0x2660), m->selected == ITEM_RESET) < 0)
        return -1;
    line_of_setup(m, text, sizeof text);
    if(g->saved.id != 0) {
        const size_t used = strlen(text);
        snprintf(text + used, sizeof text - used, "\n");
        snprintf(text + strlen(text), sizeof text - strlen(text), ps2_ui_string(9714),
                 d->map(s->map_index));
    }
    d->text(d->context, 38, 224, 340, shows_list(m) ? 58 : EDIT_Y - 226, text, PS2_ALIGN_LEFT);
    if(draw_chat(m, d) < 0)
        return -1;
    d->summary(d->context, s);
    if(is_host(m)) {
        if(d->button(d->context, 20, 398, 152, 30,
                     ps2_ui_string(g->count != 0 ? 4002 : 9710), m->selected == ITEM_START) < 0 ||
           (g->saved.id == 0 && (d->button(d->context, 176, 398, 166, 30, ps2_ui_string(9682),
                                           m->selected == ITEM_SETTINGS) < 0 ||
                                 d->button(d->context, 346, 398, 138, 30, ps2_ui_string(0x244A),
                                           m->selected == ITEM_SAVE) < 0)))
            return -1;
    } else if(d->button(d->context, 20, 398, 230, 30,
                        ps2_ui_string(g->agreed != 0 ? 9664 : 9663),
                        m->selected == ITEM_READY) < 0)
        return -1;
    return d->button(d->context, 488, 398, 122, 30, ps2_ui_string(4002),
                     m->selected == ITEM_CANCEL);
}

static int draw_phone(const dc_net_menu_t *m, const dc_net_menu_draw_t *d) {
    item_t items[DC_NET_MENU_ITEMS];
    const int count = list_items(m, items);
    ps2_surface_t surface = d->surface;
    char text[128];
    ps2_ui_draw_native_text_box(&surface, 2, 170, 26, 300, 22, own_text(modem_text),
                                PS2_ALIGN_CENTER, 0xffffff);
    if(m->step == DC_NET_MENU_CALL) {
        snprintf(text, sizeof text, dc_net_menu_text(DC_NET_MENU_MODEM + m->doing),
                 (unsigned)((m->now - m->since) / 1000));
        ps2_ui_draw_native_text_box(&surface, 2, 72, 180, 500, 22, text, PS2_ALIGN_CENTER, 0xffffff);
    } else {
        ps2_ui_draw_native_text_box(&surface, 2, 72, 56, 500, 22, own_text(number_text),
                                    PS2_ALIGN_CENTER, 0xffffff);
        ps2_ui_draw_native_text_box(&surface, 2, 72, 96, 500, 22,
                                    m->number[0] != '\0' ? m->number : "-", PS2_ALIGN_CENTER, 0x15cad7);
    }
    for(int i = 0; i < count; ++i) {
        const item_t *it = &items[i];
        const char key[2] = {it->id >= ITEM_KEY ? phone_keys[it->id - ITEM_KEY] : '\0', '\0'};
        if(d->button(d->context, it->x, it->y, it->w, it->h,
                     it->id >= ITEM_KEY ? key : it->id == ITEM_ERASE ? own_text(erase_text) :
                     it->id == ITEM_ANSWER ? own_text(answer_text) :
                     it->id == ITEM_DIAL ? own_text(dial_text) : ps2_ui_string(4002),
                     m->selected == it->id) < 0)
            return -1;
    }
    return 0;
}

static int draw_list(const dc_net_menu_t *m, const dc_net_menu_draw_t *d) {
    const ps2_net_game_t *g = m->game;
    ps2_surface_t surface = d->surface;
    char text[128], name[PS2_NET_NAME];
    int any = 0;
    if(d->list(d->context) < 0)
        return -1;
    if(m->step == DC_NET_MENU_PHONE || m->step == DC_NET_MENU_CALL)
        return draw_phone(m, d);
    if(m->step == DC_NET_MENU_WAY) {
        ps2_ui_draw_native_text_box(&surface, 2, 170, 26, 300, 22, ps2_ui_string(9613),
                                    PS2_ALIGN_CENTER, 0xffffff);
        return d->button(d->context, 140, 150, 360, 34, ps2_ui_string(9620),
                         m->selected == ITEM_LAN) < 0 ||
               d->button(d->context, 140, 196, 360, 34, own_text(cable_text),
                         m->selected == ITEM_CABLE) < 0 ||
               d->button(d->context, 140, 242, 360, 34, own_text(modem_text),
                         m->selected == ITEM_MODEM) < 0 ||
               d->button(d->context, 56, 384, 128, 26, ps2_ui_string(4002),
                         m->selected == ITEM_CANCEL) < 0 ? -1 : 0;
    }
    ps2_ui_draw_native_text_box(&surface, 2, 170, 26, 300, 22,
                                /* in some languages it is wider than its plate */
                                ps2_ui_string(ps2_ui_text_width(2, ps2_ui_string(9631)) <= 196
                                                  ? 9631 : 9203),
                                PS2_ALIGN_CENTER, 0xffffff);
    for(int i = 0; i < PS2_NET_FOUND; ++i) {
        const ps2_net_found_t *f = &g->found[i];
        if(f->nonce == 0)
            continue;
        any = 1;
        if(f->refused != PS2_NET_REFUSED_NONE)
            snprintf(text, sizeof text, "%s", f->name);
        else
            snprintf(text, sizeof text, "%s: %s, %s", fitting(f->name, 150, name, sizeof name),
                     d->mode(f->setup.game_mode), d->map(f->setup.map_index));
        ps2_ui_draw_native_text_box(&surface, ps2_ui_text_width(2, text) > 500 ? 3 : 2, 72,
                                    94 + 24 * i, 500, 22, text, PS2_ALIGN_LEFT,
                                    m->selected == ITEM_FOUND + i ? 0x15cad7 : 0xffffff);
    }
    if(g->linked)
        snprintf(text, sizeof text, "%s",
                 ps2_ui_string(any && m->asked < 0 ? 9640 :
                               any || m->now - m->since < DC_NET_MENU_SEARCH_MS ? 9641 : 9636));
    else
        snprintf(text, sizeof text, own_text(address_text),
                 (unsigned)((m->now - m->since) / 1000));
    ps2_ui_draw_native_text_box(&surface, 2, 72, 56, 500, 22, text, PS2_ALIGN_LEFT, 0xffffff);
    return d->button(d->context, 56, 384, 128, 26, ps2_ui_string(4002),
                     m->selected == ITEM_CANCEL) < 0 ||
           d->button(d->context, 200, 384, 128, 26, ps2_ui_string(9634),
                     m->selected == ITEM_CREATE) < 0 ||
           d->button(d->context, 344, 384, 220, 26, ps2_ui_string(9637),
                     m->selected == ITEM_RESTORE) < 0 ? -1 : 0;
}

int dc_net_menu_draw(const dc_net_menu_t *m, const dc_net_menu_draw_t *d) {
    const int asks = m->step == DC_NET_MENU_EJECT || m->step == DC_NET_MENU_KEEP ||
                     m->step == DC_NET_MENU_ANEW;
    const int over = asks || m->step == DC_NET_MENU_MESSAGE;
    const dc_net_menu_step_t under = asks ? DC_NET_MENU_SETUP :
                                     over ? m->after : m->step;
    ps2_surface_t surface = d->surface;
    dc_net_menu_t below = *m;
    char text[512];
    int font;
    below.step = under;
    if((under == DC_NET_MENU_SETUP ? draw_setup(&below, d) : draw_list(&below, d)) < 0)
        return -1;
    if(!over)
        return 0;
    if(d->panel(d->context) < 0)
        return -1;
    if(m->step == DC_NET_MENU_EJECT)
        snprintf(text, sizeof text, ps2_ui_string(9672), m->game->guest.name);
    else if(m->step == DC_NET_MENU_ANEW)
        snprintf(text, sizeof text, "%s", ps2_ui_string(3112));
    else if(m->step == DC_NET_MENU_KEEP)
        snprintf(text, sizeof text, ps2_ui_string(50103), m->person.name, m->links.card);
    else if(m->message == 9698)
        snprintf(text, sizeof text, ps2_ui_string(9698), m->name);
    else
        snprintf(text, sizeof text, "%s", dc_net_menu_text(m->message));
    font = ps2_ui_text_box_fits(2, 298, 152, text) ? 2 : 3;
    ps2_ui_draw_native_wrapped_text_box(&surface, font, 170, 144, 298, 152, text,
                                        PS2_ALIGN_CENTER, 0xffffff);
    if(m->step == DC_NET_MENU_MESSAGE)
        return d->button(d->context, 265, 301, 114, 26, ps2_ui_string(4001), 1);
    return d->button(d->context, 186, 301, 114, 26, ps2_ui_string(4003),
                     m->selected == ITEM_YES) < 0 ||
           d->button(d->context, 340, 301, 114, 26, ps2_ui_string(4004),
                     m->selected == ITEM_NO) < 0 ? -1 : 0;
}
