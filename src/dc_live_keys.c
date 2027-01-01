#include "dc_live_keys.h"
#include "dc_live_order.h"

#include <stdio.h>
#include <string.h>

enum { KEY_ESCAPE = 0x1B };

/* Where 247190 sends each button: its action has the hotkey. */
static int command_key(const ps2_live_world_t *w, const ps2_live_cmd_t *c) {
    const ps2_object_master_t *m;
    switch(c->kind) {
    case PS2_LIVE_CMD_TRAIN:
    case PS2_LIVE_CMD_BUILD:
        m = w->players[w->active_player].master[c->master_id];
        if(m == NULL || m->genie_def == NULL)
            return -1;
        return c->kind == PS2_LIVE_CMD_BUILD ? ps2_hotkey_of_building((int)m->genie_def->f8C)
                                             : ps2_hotkey_of_unit((int)m->genie_def->f8C);
    case PS2_LIVE_CMD_GARRISON: return ps2_hotkey_of_action(0x7B);
    case PS2_LIVE_CMD_UNLOAD: return ps2_hotkey_of_action(0x4E);
    case PS2_LIVE_CMD_UNLOAD_SHIP: return ps2_hotkey_of_action(7);
    case PS2_LIVE_CMD_BELL: return ps2_hotkey_of_action(0xA3);
    case PS2_LIVE_CMD_BACK_TO_WORK: return ps2_hotkey_of_action(0xAB);
    case PS2_LIVE_CMD_PATROL: return ps2_hotkey_of_action(0x26);
    case PS2_LIVE_CMD_ATTACK_GROUND: return ps2_hotkey_of_action(0x17);
    case PS2_LIVE_CMD_STANCE: {
        static const uint8_t actions[4] = {0x21, 0x22, 0x16, 0x23};
        return ps2_hotkey_of_action(actions[c->master_id & 3]);
    }
    case PS2_LIVE_CMD_GUARD: return ps2_hotkey_of_action(0x24);
    case PS2_LIVE_CMD_FOLLOW: return ps2_hotkey_of_action(0x25);
    case PS2_LIVE_CMD_KILL: return ps2_hotkey_of_action(0x31);
    case PS2_LIVE_CMD_KILL_YES: return ps2_hotkey_of_action(0xA7);
    case PS2_LIVE_CMD_STOP: return ps2_hotkey_of_action(5);
    case PS2_LIVE_CMD_FORMATION:
        return ps2_hotkey_of_action(c->master_id == 4 ? 0x54 : c->master_id == 2 ? 0x55
                                    : c->master_id == 7 ? 0x56 : 0x57);
    case PS2_LIVE_CMD_PACK: return ps2_hotkey_of_action(0x6E);
    case PS2_LIVE_CMD_UNPACK: return ps2_hotkey_of_action(0x6F);
    case PS2_LIVE_CMD_HEAL: return ps2_hotkey_of_action(0x1C);
    case PS2_LIVE_CMD_CONVERT: return ps2_hotkey_of_action(0x1D);
    case PS2_LIVE_CMD_REPAIR: return ps2_hotkey_of_action(0x1F);
    case PS2_LIVE_CMD_GATHER: return ps2_hotkey_of_action(0x33);
    case PS2_LIVE_CMD_PAGE: /* Cancel (0x89) is Escape */
        return c->slot == 13 ? ps2_hotkey_of_action(0xC)
               : c->icon == 0x1E ? ps2_hotkey_of_action(0x74)
               : c->icon == 0x1F ? ps2_hotkey_of_action(0x73) : -1;
    default: return -1; /* technologies and the market have none */
    }
}

/* Shift does not matter for what is built and trained (2460D0). */
static int is_key(const ps2_hotkeys_t *keys, int index, const ps2_key_event_t *e, int lenient) {
    return index >= 0 && keys->key[index] != 0 && keys->key[index] == e->key &&
           (keys->mods[index] == e->mods ||
            (lenient && (e->mods & PS2_KEY_SHIFT) && !(e->mods & PS2_KEY_ALT) &&
             keys->mods[index] == (e->mods & ~PS2_KEY_SHIFT)));
}

/* The button of the page with that key; leaves the panel on it. -1 for an
 * error, 0 for none. */
static int press_command(const dc_live_keys_view_t *view, const ps2_key_event_t *e) {
    ps2_live_cmd_t commands[DC_LIVE_COMMAND_PAGE_SIZE];
    dc_live_commands_t *at = view->commands;
    const int cursor = at->cursor;
    int count, rc;
    dc_live_commands_wait(at, *view->target);
    if((count = dc_live_commands_list(view->world, at, commands)) < 0)
        return -1;
    for(int i = 0; i < count; ++i) {
        const int kind = commands[i].kind, page = at->page, confirm = at->confirm;
        const int made = kind == PS2_LIVE_CMD_TRAIN || kind == PS2_LIVE_CMD_BUILD;
        if(commands[i].off || (view->wide && !made) ||
           !is_key(view->keys, command_key(view->world, &commands[i]), e, made))
            continue;
        rc = dc_live_commands_activate(view->world, at, i, view->target);
        if(page == at->page && confirm == at->confirm && at->waiting == 0)
            at->cursor = cursor; /* the pad stays where it was */
        return rc < 0 ? -1 : DC_LIVE_KEY_DONE;
    }
    return DC_LIVE_KEY_NONE;
}

/* 251B70 and 251CD0. */
static int next_idle(const dc_live_keys_view_t *view, int military) {
    ps2_live_world_t *w = view->world;
    ps2_object_t *o = ps2_live_world_next_idle_unit(w, military, &view->idle[military]);
    if(o == NULL)
        return DC_LIVE_KEY_REFUSED;
    ps2_live_world_clear_selection(w);
    ps2_live_world_select(w, o, 0);
    w->pending_cam_x = o->x;
    w->pending_cam_y = o->y;
    w->has_pending_cam = 1;
    return DC_LIVE_KEY_DONE;
}

/* 24C5A0 and 24D040: once a second. */
static int once_a_second(uint32_t *last, uint32_t now_ms) {
    if(*last != 0 && now_ms - *last < 1000u)
        return 0;
    *last = now_ms != 0 ? now_ms : 1;
    return 1;
}

/* The items 1,20 to 1,55 of the table. */
static int press_game(dc_live_keys_t *k, const dc_live_keys_view_t *view, int item,
                      uint32_t now_ms) {
    static const struct { uint8_t item; int16_t master; } buildings[] = { /* 24D260 */
        {0x1A, 0x6D}, {0x1B, 0x54}, {0x1F, 0xC}, {0x20, 0x57}, {0x21, 0x65}, {0x22, 0x31},
        {0x23, 0x2D}, {0x24, 0x68}, {0x25, 0x67}, {0x26, 0x44}, {0x27, 0xD1}, {0x2B, 0x52},
        {0x2C, 0x248}, {0x2D, 0x232}};
    for(size_t i = 0; i < sizeof buildings / sizeof buildings[0]; ++i)
        if(buildings[i].item == item)
            return ps2_live_world_goto_building(view->world, buildings[i].master) < 0
                ? -1 : DC_LIVE_KEY_DONE;
    switch(item) {
    case 0x14:
    case 0x15:
        if(view->speed_locked || !once_a_second(&k->speed_ms, now_ms))
            return DC_LIVE_KEY_DONE;
        return item == 0x14 ? DC_LIVE_KEY_FASTER : DC_LIVE_KEY_SLOWER;
    case 0x16: return next_idle(view, 0);
    case 0x17: return DC_LIVE_KEY_LAST_EVENT;
    case 0x18: return DC_LIVE_KEY_PANEL;
    case 0x19: return ps2_live_world_center_selection(view->world) < 0 ? -1 : DC_LIVE_KEY_DONE;
    case 0x1C: return DC_LIVE_KEY_OLDER;
    case 0x1D: return DC_LIVE_KEY_NEWER;
    case 0x1E: return DC_LIVE_KEY_STATS;
    case 0x29: return next_idle(view, 1);
    case 0x2A: *view->target = DC_LIVE_TARGET_SIGNAL; return DC_LIVE_KEY_DONE; /* 24DCF0 */
    case 0x2E: return DC_LIVE_KEY_MAP_COMBAT;
    case 0x2F: return DC_LIVE_KEY_MAP_ECONOMY;
    case 0x30: return DC_LIVE_KEY_MAP_NORMAL;
    case 0x33: return DC_LIVE_KEY_DIPLOMACY;
    case 0x35: return DC_LIVE_KEY_OBJECTIVES;
    case 0x36: return DC_LIVE_KEY_MESSAGES;
    case 0x37: return once_a_second(&k->pause_ms, now_ms) ? DC_LIVE_KEY_PAUSE : DC_LIVE_KEY_DONE;
    default: return DC_LIVE_KEY_NONE;
    }
}

/* 24CCD0, 24C820 and 24D7F0. The tenth group cannot be made: 0 with Ctrl
 * takes the selected ones out of theirs. */
static int press_group(const dc_live_keys_view_t *view, int group, int mods) {
    ps2_live_world_t *w = view->world;
    int action;
    if(mods & PS2_KEY_CTRL)
        action = group == 0 ? PS2_LIVE_GROUP_DISSOLVE : PS2_LIVE_GROUP_CREATE;
    else if(mods & PS2_KEY_SHIFT)
        action = PS2_LIVE_GROUP_JOIN;
    else
        action = mods & PS2_KEY_ALT ? PS2_LIVE_GROUP_CENTER : PS2_LIVE_GROUP_SELECT;
    if(group == 0 && action != PS2_LIVE_GROUP_DISSOLVE) {
        if(action != PS2_LIVE_GROUP_JOIN)
            ps2_live_world_clear_selection(w);
        return DC_LIVE_KEY_DONE;
    }
    return ps2_live_world_control_group(w, group, action) < 0 ? -1 : DC_LIVE_KEY_DONE;
}

/* 24C040 */
static void escape(const dc_live_keys_view_t *view) {
    dc_live_commands_t *at = view->commands;
    if(*view->target != -1)
        *view->target = -1;
    else if(at->page == PS2_LIVE_PANEL_BUILDINGS || at->page == PS2_LIVE_PANEL_MILITARY ||
            at->confirm)
        at->confirm = at->page = at->cursor = 0;
    else
        ps2_live_world_clear_selection(view->world);
}

int dc_live_keys_press(dc_live_keys_t *k, const dc_live_keys_view_t *view,
                       const ps2_key_event_t *e, uint32_t now_ms) {
    ps2_live_world_t *w = view->world;
    int index, item, rc;
    if(!e->down)
        return DC_LIVE_KEY_NONE;
    if(e->mods == (PS2_KEY_CTRL | PS2_KEY_ALT | PS2_KEY_SHIFT))
        return DC_LIVE_KEY_NONE; /* the letters of a cheat, which nobody reads */
    /* The buttons see the keys before the game. */
    if((rc = press_command(view, e)) != DC_LIVE_KEY_NONE)
        return rc;
    index = ps2_hotkeys_find(view->keys, PS2_HOTKEY_GAME, e->key, e->mods);
    item = index < 0 ? -1 : ps2_hotkey_item(index);
    if((rc = press_game(k, view, item, now_ms)) != DC_LIVE_KEY_NONE)
        return rc;
    if(w->selected_count > 0 &&
       is_key(view->keys, ps2_hotkey_index(PS2_HOTKEY_UNIT, 12), e, 0)) /* 24C170 */
        return dc_live_order(w, PS2_NET_KILL) < 0 ? -1 : DC_LIVE_KEY_DONE;
    if(e->key >= '0' && e->key <= '9')
        return press_group(view, e->key - '0', e->mods);
    if(e->key == KEY_ESCAPE && !(e->mods & (PS2_KEY_ALT | PS2_KEY_CTRL)))
        escape(view);
    return e->key == KEY_ESCAPE ? DC_LIVE_KEY_DONE : DC_LIVE_KEY_NONE;
}
