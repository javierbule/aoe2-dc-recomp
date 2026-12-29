#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_live_play.h"
#include "ps2_ai.h"
#include "ps2_campaign.h"
#include "ps2_live_save.h"
#include "ps2_live_world.h"
#include "ps2_random.h"
#include "ps2_rms.h"
#include "ps2_triggers.h"
#include "ps2_visibility.h"
#include "ps2_ui.h"

static FILE *g_data;

static void check_ai_mining(ps2_campaign_session_t *session, const char *elf) {
    const int16_t mine_ids[] = {66, 102};
    const int resource_ids[] = {3, 2};
    for(size_t k = 0; k < 2; ++k) {
        ps2_live_world_t *w = ps2_live_world_create(session, elf);
        ps2_object_player_t *pl;
        ps2_object_t *villager = NULL, *mine;
        int targeted = 0;
        float initial;
        assert(w != NULL && w->ai_players[2] != NULL);
        pl = &w->players[2];
        for(int16_t i = 0; i < pl->objects.count; ++i) {
            ps2_object_t *o = pl->objects.items[i];
            if(o != NULL && o->master != NULL && o->master->id == 83) {
                villager = o;
                break;
            }
        }
        assert(villager != NULL);
        mine = ps2_live_world_spawn_unit(w, 0, mine_ids[k], villager->x + 3.0f,
                                         villager->y, 0.0f, 2);
        assert(mine != NULL && mine->carried_amount > 0.0f);
        assert(ps2_live_world_tick(w, 50) == 1 && mine->state == 3);
        w->ai_players[2]->rule_count = 0;
        for(int i = 0; i < 4; ++i)
            w->ai_players[2]->sn[i] = 0;
        w->ai_players[2]->sn[k == 0 ? 2 : 3] = 100;
        initial = pl->resources[resource_ids[k]];
        ps2_ai_tick(w, w->ai_players[2], 2000);
        for(int16_t i = 0; i < pl->objects.count; ++i) {
            ps2_object_t *o = pl->objects.items[i];
            if(o != NULL && o->master != NULL && o->master->unit_class == 4 &&
               o->fCC != NULL && o->fCC->head != NULL &&
               o->fCC->head->action != NULL && o->fCC->head->action->kind == 5 &&
               o->fCC->head->action->target != NULL &&
               o->fCC->head->action->target->master->id == mine_ids[k])
                targeted = 1;
        }
        assert(targeted);
        for(int t = 0; t < 3600 && pl->resources[resource_ids[k]] <= initial; ++t)
            assert(ps2_live_world_tick(w, 50) >= 0);
        assert(pl->resources[resource_ids[k]] > initial);
        ps2_live_world_release(w);
    }
}

static int command_index(const ps2_live_world_t *w, int kind, int16_t id) {
    ps2_live_cmd_t commands[DC_LIVE_COMMAND_PAGE_SIZE];
    int total = 0;
    assert(ps2_live_world_list_commands_page(w, 0, NULL, 0, &total) == 0);
    for(int offset = 0; offset < total; offset += DC_LIVE_COMMAND_PAGE_SIZE) {
        int count = ps2_live_world_list_commands_page(w, offset, commands,
                                                       DC_LIVE_COMMAND_PAGE_SIZE, NULL);
        assert(count > 0);
        for(int i = 0; i < count; ++i)
            if(commands[i].kind == kind && commands[i].master_id == id)
                return offset + i;
    }
    return -1;
}

static int file_reader(void *ctx, uint32_t lba, uint32_t count, void *dst) {
    FILE *f = (FILE *)ctx;
    size_t want = (size_t)count * 2048u, got;
    if(fseek(f, (long)lba * 2048L, SEEK_SET) != 0)
        return -1;
    got = fread(dst, 1, want, f);
    if(got == 0 && want != 0)
        return -1;
    memset((uint8_t *)dst + got, 0, want - got);
    return 0;
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static ps2_los_tables_t *load_los_tables(FILE *elf) {
    uint8_t header[52], program[32];
    uint8_t *region = malloc(PS2_LOS_REGION_SIZE);
    ps2_los_tables_t *tables;
    assert(region != NULL);
    assert(fseek(elf, 0, SEEK_SET) == 0 && fread(header, 1, sizeof(header), elf) == sizeof(header));
    assert(fseek(elf, (long)read_u32_le(header + 28), SEEK_SET) == 0);
    assert(fread(program, 1, sizeof(program), elf) == sizeof(program) && read_u32_le(program) == 1);
    assert(fseek(elf, (long)(read_u32_le(program + 4) + PS2_LOS_REGION_BASE -
                             read_u32_le(program + 8)), SEEK_SET) == 0);
    assert(fread(region, 1, PS2_LOS_REGION_SIZE, elf) == PS2_LOS_REGION_SIZE);
    tables = ps2_los_tables_load(region, PS2_LOS_REGION_SIZE);
    free(region);
    assert(tables != NULL);
    return tables;
}

static int load_resource_table(FILE *elf, ps2_resource_t *out, unsigned max_cnt) {
    uint8_t hdr[64];
    uint32_t phoff, phnum, phent, off = 0, i;
    assert(fseek(elf, 0, SEEK_SET) == 0 && fread(hdr, 1, 52, elf) == 52);
    phoff = read_u32_le(hdr + 28);
    phent = (uint16_t)hdr[42] | ((uint16_t)hdr[43] << 8);
    phnum = (uint16_t)hdr[44] | ((uint16_t)hdr[45] << 8);
    for(i = 0; i < phnum; ++i) {
        uint8_t ph[32];
        uint32_t ptype, poff, pvaddr, pfilesz;
        fseek(elf, (long)(phoff + i * phent), SEEK_SET);
        assert(fread(ph, 1, 32, elf) == 32);
        ptype = read_u32_le(ph);
        poff = read_u32_le(ph + 4);
        pvaddr = read_u32_le(ph + 8);
        pfilesz = read_u32_le(ph + 16);
        if(ptype == 1u && 0x003921D0u >= pvaddr && 0x003921D0u < pvaddr + pfilesz) {
            off = poff + (0x003921D0u - pvaddr);
            break;
        }
    }
    assert(off != 0);
    fseek(elf, (long)off, SEEK_SET);
    assert(fread(out, sizeof(ps2_resource_t), max_cnt, elf) == max_cnt);
    return 0;
}

static unsigned rendered_object_pixels(ps2_live_world_t *world,
                                       const char *data_path, float cam_x,
                                       float cam_y, ps2_object_t *object,
                                       uint16_t *with_object,
                                       uint16_t *without_object) {
    size_t i;
    unsigned changed = 0;
    ps2_object_t *hidden[5] = {object, object->child[0], object->child[1],
                               object->child[2], object->child[3]};
    assert(dc_live_play_render_host(world, data_path, cam_x, cam_y,
                                    with_object, 640, 448, 640) == 0);
    /* Drawing follows the registry; town centres also draw their annexes. */
    for(i = 0; i < 5; ++i)
        if(hidden[i] != NULL)
            world->registry.objects[hidden[i]->id] = NULL;
    assert(dc_live_play_render_host(world, data_path, cam_x, cam_y,
                                    without_object, 640, 448, 640) == 0);
    for(i = 0; i < 5; ++i)
        if(hidden[i] != NULL)
            world->registry.objects[hidden[i]->id] = hidden[i];
    for(i = 0; i < 640u * 448u; ++i)
        changed += with_object[i] != without_object[i];
    return changed;
}

/* Generated hills mix slope classes whose shared corners disagree; the
 * terrain mesh must still leave no black gap between elevations. */
static void check_elevation_seams(ps2_live_world_t *world, const char *data_path) {
    const ps2_scn_map_t *map = &world->map_copy;
    ps2_visibility_t *saved = world->visibility[world->active_player];
    uint16_t *fb = calloc(640u * 448u, sizeof *fb);
    int checked = 0;
    assert(fb != NULL);
    world->visibility[world->active_player] = NULL;
    for(int pass = 0; pass < 3; ++pass) {
        int best = -1, bx = 0, by = 0;
        for(int y = 20 + pass * 7; y < map->height - 20; y += 3)
            for(int x = 20; x < map->width - 20; x += 3) {
                int count = 0;
                for(int dy = -6; dy <= 6; ++dy)
                    for(int dx = -6; dx <= 6; ++dx)
                        count += map->tiles[(y + dy) * map->width + x + dx].f04 != 0;
                if(count > best) { best = count; bx = x; by = y; }
            }
        assert(best > 20);
        /* Fractional cameras exercise tiles left of/above the screen centre. */
        assert(dc_live_play_render_host(world, data_path, bx + 0.37f, by + 0.71f,
                                        fb, 640, 448, 640) == 0);
        for(int y = 70; y < 270; ++y)
            for(int x = 0; x < 640; ++x)
                if(fb[y * 640 + x] == 0) {
                    fprintf(stderr, "ps2_rms: terrain gap at %d,%d (camera %d,%d)\n",
                            x, y, bx, by);
                    assert(fb[y * 640 + x] != 0);
                }
        ++checked;
    }
    world->visibility[world->active_player] = saved;
    free(fb);
    assert(checked == 3);
}

static void check_forest_population(const ps2_campaign_session_t *session,
                                     const uint8_t *terrain_data) {
    const ps2_scn_map_t *map = &session->world->map;
    const ps2_scn_player_t *gaia = &session->world->player[0];
    unsigned checked = 0;
    for(int y = 2; y < map->height - 2; y += 2) {
        for(int x = 2; x < map->width - 2; x += 2) {
            uint8_t terrain = map->tiles[y * map->width + x].terrain;
            int expected, near_player = 0, found = 0;
            if(terrain != 10 && terrain != 13 && terrain != 18 && terrain != 19)
                continue;
            for(int p = 1; p < session->world->player_count; ++p) {
                float dx = x - session->world->player[p].view_x;
                float dy = y - session->world->player[p].view_y;
                near_player |= dx * dx + dy * dy < 36.0f;
            }
            if(near_player)
                continue;
            const uint8_t *slot = terrain_data + 140u + terrain * 416u;
            expected = slot[0x106] | (slot[0x107] << 8);
            for(int i = 0; i < gaia->unit_count; ++i) {
                const ps2_scn_unit_t *unit = &gaia->units[i];
                if(unit->x == x + 0.5f && unit->y == y + 0.5f &&
                   unit->type == expected) {
                    found = 1;
                    break;
                }
            }
            assert(found);
            ++checked;
        }
    }
    assert(checked > 0);
}

static ps2_object_t *research_town_center(ps2_live_world_t *w, int player) {
    for(int i = 0; i < w->players[player].objects.count; ++i)
        if(w->players[player].objects.items[i]->master->id == 109)
            return w->players[player].objects.items[i];
    return NULL;
}

static void check_command_pages(ps2_live_world_t *w, const char *data_path) {
    dc_live_commands_t view = {0};
    ps2_live_cmd_t commands[DC_LIVE_COMMAND_PAGE_SIZE];
    ps2_object_t *villager = NULL;
    uint8_t seen[PS2_OBJECT_MASTER_LIMIT] = {0};
    int expected = 0, count, total;
    int16_t preview = -1;
    for(int i = 0; i < w->players[1].objects.count; ++i) {
        ps2_object_t *o = w->players[1].objects.items[i];
        if(o->master->id == 83 && o->state == 2) {
            villager = o;
            break;
        }
    }
    assert(villager != NULL && ps2_live_world_select(w, villager, 0) == 1);
    count = dc_live_commands_list(w, &view, commands);
    total = view.total;
    assert(count == DC_LIVE_COMMAND_PAGE_SIZE && total > count);
    for(int i = 0; i < total; ++i) {
        count = dc_live_commands_list(w, &view, commands);
        assert(count > view.cursor);
        const ps2_live_cmd_t *command = &commands[view.cursor];
        const ps2_object_master_t *m;
        if(i == total - 1) { /* the last button is Garrison: it waits for a click */
            assert(command->kind == PS2_LIVE_CMD_GARRISON && command->icon == 0x45);
            assert(dc_live_commands_activate(w, &view, view.cursor, &preview) == 1 &&
                   preview == DC_LIVE_TARGET_GARRISON);
            assert(dc_live_play_order_target(w, preview, NULL, 1.0f, 1.0f) == 0);
            assert(dc_live_play_order_target(w, preview,
                                             research_town_center(w, 1), 0.0f, 0.0f) == 1);
            /* On its way there is something to stop. */
            assert(dc_live_commands_move(w, &view, 1) == 1 && view.total == total + 1);
            assert(dc_live_commands_list(w, &view, commands) > view.cursor &&
                   commands[view.cursor].kind == PS2_LIVE_CMD_STOP);
            assert(dc_live_commands_activate(w, &view, view.cursor, &preview) == 1);
            assert(dc_live_commands_list(w, &view, commands) > 0 && view.total == total);
            view.page = view.cursor = 0;
            break;
        }
        m = w->players[1].master[command->master_id];
        assert(command->kind == PS2_LIVE_CMD_BUILD && !seen[command->master_id] &&
               m->type == GENIE_UNIT_BUILDING && m->f42 && !m->f43 &&
               m->train_location == 118 && m->f144 < 230);
        seen[command->master_id] = 1;
        if(i == total - 2) {
            int objects = w->players[1].objects.count;
            float wood = w->players[1].resources[1];
            assert(dc_live_commands_activate(w, &view, view.cursor, &preview) == 1 &&
                   preview == command->master_id &&
                   w->players[1].objects.count == objects &&
                   w->players[1].resources[1] == wood);
        }
        assert(dc_live_commands_move(w, &view, 1) == 1);
    }
    assert(view.page == 0 && view.cursor == 0);
    for(size_t id = 0; id < w->players[1].master_count; ++id) {
        const ps2_object_master_t *m = w->players[1].master[id];
        int eligible = m != NULL && m->type == GENIE_UNIT_BUILDING &&
                       m->f42 && !m->f43 && m->train_location == 118 &&
                       m->f144 < 230 && (m->f77 == 2 || m->f77 == 10);
        assert(seen[id] == eligible);
        expected += eligible;
    }
    assert(expected == total - 1);
    assert(dc_live_commands_list(w, &view, commands) > 0);
    assert(dc_live_commands_hit(&view, 1, 184, 352) == DC_LIVE_COMMAND_NEXT &&
           dc_live_commands_hit(&view, 1, 144, 352) == -1);
    assert(dc_live_commands_hit(&view, 0, 174, 426) == DC_LIVE_COMMAND_NEXT &&
           dc_live_commands_hit(&view, 0, 174, 424) == 5);
    uint16_t *first = calloc(640u * 448u, sizeof *first);
    uint16_t *second = calloc(640u * 448u, sizeof *second);
    assert(first != NULL && second != NULL);
    assert(dc_live_play_render_commands_host(w, data_path, villager->x, villager->y,
                                              first, 640, 448, 640, &view) == 0);
    assert(dc_live_commands_activate(w, &view,
             dc_live_commands_hit(&view, 1, 184, 352), &preview) == 1 &&
           view.page == 1);
    assert(dc_live_play_render_commands_host(w, data_path, villager->x, villager->y,
                                              second, 640, 448, 640, &view) == 0);
    int changed = 0;
    for(int y = 311; y < 391; ++y)
        for(int x = 23; x < 223; ++x)
            changed += first[y * 640 + x] != second[y * 640 + x];
    assert(changed > 0 &&
           dc_live_commands_hit(&view, 1, 144, 352) == DC_LIVE_COMMAND_PREVIOUS);
    assert(dc_live_commands_activate(w, &view, DC_LIVE_COMMAND_PREVIOUS, &preview) == 1 &&
           view.page == 0);
    view.page = (total - 1) / DC_LIVE_COMMAND_PAGE_SIZE;
    assert(dc_live_commands_list(w, &view, commands) > 0 &&
           dc_live_commands_hit(&view, 1, 184, 352) == -1);
    int kept = 0;
    for(int id = 0; id < PS2_OBJECT_MASTER_LIMIT; ++id)
        if(seen[id] && kept++ >= DC_LIVE_COMMAND_PAGE_SIZE) {
            assert(ps2_func_204290(&w->native_tech_players[1], id, 0) == 1);
            seen[id] = 2;
        }
    assert(dc_live_commands_list(w, &view, commands) > 0 &&
           view.total == DC_LIVE_COMMAND_PAGE_SIZE + 1);
    for(int id = 0; id < PS2_OBJECT_MASTER_LIMIT; ++id)
        if(seen[id] == 2)
            assert(ps2_func_204290(&w->native_tech_players[1], id, 1) == 1);
    ps2_object_t *tc = research_town_center(w, 1);
    assert(tc != NULL && ps2_live_world_select(w, tc, 0) == 1 &&
           dc_live_commands_list(w, &view, commands) > 0 &&
           view.page == 0 && view.cursor == 0);
    ps2_live_world_clear_selection(w);
    assert(dc_live_commands_list(w, &view, commands) == 0 &&
           view.total == 0 && view.page == 0 && view.cursor == 0);
    free(first);
    free(second);
    printf("native command pages: all %d Dark Age buildings reachable once by Y and pointer, real page render and selection reset OK\n", total - 1);
}

static void check_command_research(ps2_live_world_t *w, const char *data_path) {
    ps2_object_t *tc = research_town_center(w, 1);
    ps2_object_player_t *player = &w->players[1];
    dc_live_commands_t view = {0};
    ps2_live_cmd_t commands[DC_LIVE_COMMAND_PAGE_SIZE];
    int16_t preview = -1, tech = -1;
    int pct = -1, index;
    float gold = player->resources[3];
    int16_t hp = player->master[83]->hitpoints;
    int16_t other_hp = w->players[2].master[83]->hitpoints;
    ps2_scn_triggers_t original_triggers = w->session->world->triggers;
    ps2_scn_condition_t conditions[] = {
        {.type = 17, .param = {[5] = 1, [6] = 22}},
        {.type = 9, .param = {[5] = 1, [6] = 22}},
        {.type = 9, .param = {[5] = 2, [6] = 22}}
    };
    ps2_scn_effect_t research_effect = {
        .type = 2, .param = {[6] = INT16_MAX, [7] = 2, [9] = 22}
    };
    ps2_scn_trigger_t triggers[4] = {0};
    for(int i = 0; i < 3; ++i)
        triggers[i] = (ps2_scn_trigger_t){.enabled = 1, .condition_count = 1,
                                         .conditions = &conditions[i]};
    triggers[3] = (ps2_scn_trigger_t){
        .enabled = 0, .effect_count = 1, .effects = &research_effect
    };
    ps2_triggers_release(w);
    w->session->world->triggers =
        (ps2_scn_triggers_t){.count = 4, .triggers = triggers};
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 0);
    assert(tc != NULL && ps2_live_world_select(w, tc, 0) == 1);
    assert(dc_live_commands_list(w, &view, commands) > 0);
    index = command_index(w, PS2_LIVE_CMD_TECH, 22);
    assert(index >= 0 && command_index(w, PS2_LIVE_CMD_TECH, 101) == -1 &&
           w->native_tech_states[1][101].status == 0);
    view.page = index / DC_LIVE_COMMAND_PAGE_SIZE;
    view.cursor = index % DC_LIVE_COMMAND_PAGE_SIZE;
    assert(dc_live_commands_list(w, &view, commands) > view.cursor);
    ps2_live_cmd_t loom = commands[view.cursor];
    assert(loom.kind == PS2_LIVE_CMD_TECH && loom.icon >= 0 &&
           loom.gold == 50 && loom.label[0] != '\0' &&
           strcmp(loom.label, "T22") != 0);
    uint16_t *narrow = calloc(640u * 448u, sizeof *narrow);
    uint16_t *wide = calloc(640u * 448u, sizeof *wide);
    assert(narrow != NULL && wide != NULL);
    assert(dc_live_play_render_commands_host(w, data_path, tc->x, tc->y,
                                              narrow, 640, 448, 640, &view) == 0);
    tc->state = 0;
    assert(ps2_live_world_research_tech(w, tc, 22) == 0 &&
           ps2_live_world_research_tech(w, tc, 101) == 0 &&
           player->resources[3] == gold && tc->f12C->head == NULL);
    tc->state = 2;
    player->resources[3] = 0;
    assert(dc_live_commands_activate(w, &view, view.cursor, &preview) == 0 &&
           player->resources[3] == 0 && tc->f12C->head == NULL &&
           w->native_tech_states[1][22].status == 1);
    player->resources[3] = gold;
    int pointer = dc_live_commands_hit(&view, 1,
        24 + (view.cursor % 5) * 40, 312 + (view.cursor / 5) * 40);
    assert(pointer == view.cursor &&
           dc_live_commands_activate(w, &view, pointer, &preview) == 1 &&
           tc->f12C->head->action->kind == 0x67 &&
           w->native_tech_states[1][22].status == 2 &&
           player->resources[3] == gold - loom.gold &&
           player->master[83]->hitpoints == hp);
    /* Only the bell and the kill button are left while it researches. */
    assert(dc_live_commands_list(w, &view, commands) == 2 &&
           commands[0].kind == PS2_LIVE_CMD_BELL && commands[1].kind == PS2_LIVE_CMD_KILL &&
           dc_live_commands_activate(w, &view, 2, &preview) == 0 &&
           player->resources[3] == gold - loom.gold);
    for(int i = 0; i < 10; ++i)
        assert(ps2_live_world_tick(w, 100) >= 0);
    assert(w->trig_enabled[0] == PS2_TRIGGER_COMPLETED &&
           w->trig_enabled[1] == PS2_TRIGGER_ACTIVE &&
           w->trig_enabled[2] == PS2_TRIGGER_ACTIVE);
    assert(ps2_live_world_research_progress(w, tc, &tech, &pct) == 1 &&
           tech == 22 && pct > 0 && pct < 100);
    assert(dc_live_play_render_panel_host(w, data_path, tc->x, tc->y,
                                           narrow, 640, 448, 640, 0, -1) == 0 &&
           dc_live_play_render_panel_host(w, data_path, tc->x, tc->y,
                                           wide, 640, 448, 640, 1, -1) == 0);
    assert(memcmp(narrow, wide, 640u * 448u * sizeof *wide) != 0);
    assert(ps2_func_138D10(tc->f12C, &w->action_queue_view) == 1 &&
           w->native_tech_states[1][22].status == 1 &&
           player->resources[3] == gold);
    assert(dc_live_commands_list(w, &view, commands) > 0);
    view.page = view.cursor = 0;
    index = command_index(w, PS2_LIVE_CMD_TECH, 22);
    for(int i = 0; i < index; ++i)
        assert(dc_live_commands_move(w, &view, 1) == 1);
    assert(dc_live_commands_list(w, &view, commands) > view.cursor &&
           commands[view.cursor].master_id == 22 &&
           dc_live_commands_activate(w, &view, view.cursor, &preview) == 1);
    for(int i = 0; i < 249; ++i)
        assert(ps2_live_world_tick(w, 100) >= 0);
    assert(w->native_tech_states[1][22].status == 2 &&
           player->master[83]->hitpoints == hp);
    assert(w->trig_enabled[1] == PS2_TRIGGER_ACTIVE);
    assert(ps2_live_world_tick(w, 100) >= 0);
    assert(w->native_tech_states[1][22].status == 3 && tc->f12C->head == NULL &&
           player->master[83]->hitpoints == hp + 15 &&
           w->players[2].master[83]->hitpoints == other_hp &&
           player->resources[3] == gold - loom.gold &&
           command_index(w, PS2_LIVE_CMD_TECH, 22) == -1);
    assert(ps2_triggers_tick(w, 250) >= 0 &&
           w->trig_enabled[1] == PS2_TRIGGER_COMPLETED &&
           w->trig_enabled[2] == PS2_TRIGGER_ACTIVE);
    int16_t other_player_hp = w->players[2].master[83]->hitpoints;
    assert(w->native_tech_states[2][22].status != 3);
    w->trig_enabled[2] = PS2_TRIGGER_DISABLED;
    w->trig_enabled[3] = PS2_TRIGGER_ACTIVE;
    w->trig_start_ms[3] = w->world_time_ms;
    assert(ps2_triggers_tick(w, 250) == 1 &&
           w->trig_enabled[3] == PS2_TRIGGER_COMPLETED &&
           w->native_tech_states[2][22].status == 3 &&
           w->players[2].master[83]->hitpoints == other_player_hp + 15 &&
           player->master[83]->hitpoints == hp + 15);
    ps2_triggers_release(w);
    w->session->world->triggers = original_triggers;
    assert(ps2_triggers_init(w) == 0);
    puts("research triggers: real queued Loom conditions and type-2 grant use player param[7] and technology param[9] OK");
    static const int16_t prerequisites[] = {68, 562};
    ps2_object_t *prerequisite_buildings[2] = {0};
    for(int i = 0; i < 2; ++i) {
        ps2_object_t *building = NULL;
        for(int y = 4; y < w->map_copy.height - 4 && building == NULL; y += 4)
            for(int x = 4; x < w->map_copy.width - 4 && building == NULL; x += 4)
                if(ps2_live_world_site_clear(w, prerequisites[i], x + 0.5f, y + 0.5f) == 1)
                    building = ps2_live_world_spawn_unit(w, 1, prerequisites[i],
                                                         x + 0.5f, y + 0.5f, 0, 0);
        assert(building != NULL && building->master->f176 >= 0 &&
               w->native_tech_states[1][building->master->f176].status != 3 &&
               w->native_tech_states[1][101].status == 0);
        assert(building->vtable->set_state(building, 2) == 1 &&
               w->native_tech_states[1][building->master->f176].status == 3);
        assert(ps2_live_world_research_tech(w, building, 22) == 0 &&
               player->resources[3] == gold - loom.gold);
        prerequisite_buildings[i] = building;
    }
    assert(w->native_tech_states[1][101].status == 1);
    ps2_object_t *mill = prerequisite_buildings[0];
    int16_t mill_tech = mill->master->f176;
    ps2_object_t *second_mill =
        ps2_live_world_spawn_unit(w, 1, 68, mill->x + 3, mill->y + 3, 0, 2);
    assert(second_mill != NULL && mill->vtable->set_state(mill, 3) == 1 &&
           w->native_tech_states[1][mill_tech].status == 3 &&
           w->native_tech_states[1][101].status == 1);
    int removed_mill = second_mill->vtable->set_state(second_mill, 3);
    /* Native recalculation retains already-completed derived prerequisites. */
    assert(removed_mill == 1 &&
           w->native_tech_states[1][mill_tech].status == 0 &&
           w->native_tech_states[1][101].status == 1 &&
           command_index(w, PS2_LIVE_CMD_TECH, 101) >= 0);
    assert(ps2_live_world_spawn_unit(w, 1, 68, mill->x, mill->y, 0, 2) != NULL &&
           w->native_tech_states[1][mill_tech].status == 3 &&
           w->native_tech_states[1][101].status == 1);
    player->resources[0] = 1000;
    assert(ps2_live_world_select(w, tc, 0) == 1 &&
           dc_live_commands_list(w, &view, commands) > 0);
    index = command_index(w, PS2_LIVE_CMD_TECH, 101);
    assert(index >= 0);
    view.page = index / DC_LIVE_COMMAND_PAGE_SIZE;
    view.cursor = index % DC_LIVE_COMMAND_PAGE_SIZE;
    assert(dc_live_commands_list(w, &view, commands) > view.cursor &&
           commands[view.cursor].food == 500 &&
           dc_live_commands_activate(w, &view, view.cursor, &preview) == 1 &&
           player->resources[0] == 500 && player->master[79]->f42 == 0);
    for(int i = 0; i < 1298; ++i)
        assert(ps2_live_world_tick(w, 100) >= 0);
    assert(w->native_tech_states[1][101].status == 2 && player->master[79]->f42 == 0 &&
           ps2_live_world_research_progress(w, tc, &tech, &pct) == 1 &&
           tech == 101 && pct == 99);
    int age_ticks = 1298;
    while(w->native_tech_states[1][101].status != 3 && age_ticks < 1302) {
        assert(ps2_live_world_tick(w, 100) >= 0);
        ++age_ticks;
    }
    assert(w->native_tech_states[1][101].status == 3 && tc->f12C->head == NULL &&
           age_ticks >= 1300 && age_ticks <= 1301 &&
           player->master[79]->f42 != 0 && player->master[4]->f42 != 0 &&
           w->players[2].master[79]->f42 == 0 &&
           command_index(w, PS2_LIVE_CMD_TECH, 101) == -1);
    ps2_object_t *farm = NULL;
    for(int y = 4; y < w->map_copy.height - 4 && farm == NULL; y += 4)
        for(int x = 4; x < w->map_copy.width - 4 && farm == NULL; x += 4)
            if(ps2_live_world_site_clear(w, 50, x + 0.5f, y + 0.5f) == 1) {
                int id = ps2_live_world_place_building(w, 50, x + 0.5f, y + 0.5f);
                assert(id > 0);
                farm = ps2_func_332E60(&w->registry, id);
            }
    assert(farm != NULL && farm->state == 0);
    ps2_scn_tile_t *tile = &w->map_copy.tiles[
        (int)farm->y * w->map_copy.width + (int)farm->x];
    for(int stage = 0; stage < 3; ++stage) {
        farm->construction = ((float)stage + 0.25f) *
                             (float)farm->master->build_time / 3.0f;
        assert(ps2_live_world_tick(w, 100) >= 0 &&
               tile->terrain == 29 + stage);
    }
    int completed = farm->vtable->set_state(farm, 2);
    assert(completed == 1 &&
           tile->terrain == (uint8_t)farm->master->f174 &&
           farm->master->f174 == 7);
    free(narrow);
    free(wide);
    printf("interactive native research: pointer and Y/X Loom at25s, admission/refund, original icon/progress, completed/last-removed building prerequisites, Feudal at%.1fs and native farm stages29/30/31 -> 7 OK\n", age_ticks * 0.1);
}

static void check_native_research_action(ps2_live_world_t *w) {
    ps2_object_player_t *player = &w->players[1];
    ps2_object_t *building = research_town_center(w, 1);
    ps2_technology_view_t *research = &w->native_tech_views[1];
    ps2_technology_state_t *state = &research->states[22];
    const ps2_object_master_t *villager = player->master[83];
    int16_t old_hp = villager->hitpoints;
    int16_t other_hp = w->players[2].master[83]->hitpoints;
    float gold = player->resources[3], step = w->path_world_view.step;
    assert(building != NULL && building->master->fD4 > 0.0f &&
           state->status == 1 && gold >= 50.0f && player->resource_f00 == 0 &&
           w->game_f9C4 == 0);
    ps2_action_state_t action = {.methods = &w->action_methods};
    assert(ps2_func_363410(&action, building, 22, -1, &w->action_queue_view) == 1 &&
           action.methods == &w->action_methods && action.kind == 0x67 &&
           action.owner == building && action.children != NULL &&
           action.research_f58 == 22 && action.research_f48 == -1);
    assert(action.methods->begin(&action, 0, &w->action_queue_view) == 1 &&
           state->status == 1 && player->resources[3] == gold && action.f0C == 0);
    action.research_f58 = -1;
    assert(action.methods->begin(&action, 1, &w->action_queue_view) == 1 &&
           state->status == 1 && player->resources[3] == gold && action.f0C == 0);
    action.research_f58 = 22;
    assert(action.methods->begin(&action, 1, &w->action_queue_view) == 1 &&
           action.f0C == 6 && state->status == 2 && player->resources[3] < gold);
    w->path_world_view.step = 1.0f / building->master->fD4;
    uint8_t difficulty = w->difficulty;
    player->resource_f00 = 1; /* a computer researches slower on easy */
    w->difficulty = 3;
    assert(action.methods->update_30(&action, &w->action_queue_view) == 0 &&
           fabsf(state->progress - 0.75f) < 0.0001f);
    w->difficulty = difficulty;
    player->resource_f00 = 0;
    state->progress = 0.0f;
    assert(action.methods->update_30(&action, &w->action_queue_view) == 0 &&
           fabsf(state->progress - 1.0f) < 0.0001f && villager->hitpoints == old_hp);
    assert(w->native_world_f31 == 0 &&
           action.methods->cleanup(&action, &w->action_queue_view) == 1 &&
           action.f0C == 6 && action.children == NULL &&
           state->status == 1 && state->progress == 0.0f && player->resources[3] == gold);
    assert(ps2_func_363410(&action, building, 22, -1, &w->action_queue_view) == 1 &&
           action.methods->begin(&action, 1, &w->action_queue_view) == 1 &&
           action.methods->update_30(&action, &w->action_queue_view) == 0);
    float charged = player->resources[3];
    w->native_world_f31 = 2;
    assert(action.methods->cleanup(&action, &w->action_queue_view) == 1 &&
           action.f0C == 6 && action.children == NULL &&
           state->status == 2 && fabsf(state->progress - 1.0f) < 0.0001f &&
           player->resources[3] == charged);
    w->native_world_f31 = 0;
    assert(w->action_research_view.func_2D4110(player, 22, 1) == 1 &&
           state->status == 1 && player->resources[3] == gold);
    assert(ps2_func_363410(&action, building, 22, -1, &w->action_queue_view) == 1 &&
           action.methods->begin(&action, 1, &w->action_queue_view) == 1 &&
           action.methods->update_30(&action, &w->action_queue_view) == 0);
    assert(action.methods->query_34(&action) == 1 && action.f0C == 1 &&
           state->status == 1 && state->progress == 0.0f &&
           player->resources[3] == gold);
    assert(action.methods->begin(&action, 1, &w->action_queue_view) == 1 &&
           action.f0C == 6 &&
           action.methods->update_30(&action, &w->action_queue_view) == 0);
    float duration = player->resources[86] > 0.0f ? 25.0f * player->resources[86] : 25.0f;
    assert(duration > 2.0f);
    w->path_world_view.step = (duration - 2.0f) / building->master->fD4;
    assert(action.methods->update_30(&action, &w->action_queue_view) == 0 &&
           state->status == 2 && fabsf(state->progress - (duration - 1.0f)) < 0.0001f &&
           villager->hitpoints == old_hp);
    w->path_world_view.step = 1.0f / building->master->fD4;
    assert(action.methods->update_30(&action, &w->action_queue_view) == 1 &&
           action.f0C == 1 && state->status == 3 && villager->hitpoints == old_hp + 15 &&
           w->players[2].master[83]->hitpoints == other_hp);
    float paid_gold = player->resources[3];
    assert(action.methods->begin(&action, 1, &w->action_queue_view) == 1 &&
           action.f0C == 1 && state->status == 3 && player->resources[3] == paid_gold);
    const ps2_tribe_panel_view_t unbound = {.self = w};
    w->native_primary_panel = &unbound;
    assert(w->action_research_view.game_vt44(w, 100, 1, 22, building->id, 0) == -1 &&
           w->action_research_view.game_vt44(w, 101, 1, 22, 0, 0) == 1);
    w->native_primary_panel = NULL;
    if(w->ai_players[2] != NULL) {
        uint32_t before = w->ai_stop_count;
        assert(w->action_research_view.player_vt174(&w->players[2], 22, -1, -1) == 1 &&
               w->ai_stop_count == before &&
               w->action_research_view.player_vt174(&w->players[2], 22,
                                                    building->id, -1) == 1 &&
               w->ai_stop_count == before + 1);
        w->ai_stop_count = before;
    }
    w->path_world_view.step = step;
    assert(action.methods->cleanup(&action, &w->action_queue_view) == 1 &&
           action.children == NULL);
    ps2_action_state_t *pending = ps2_func_366B70(&w->action_pool);
    assert(pending != NULL &&
           ps2_func_363410(pending, building, 22, -1, &w->action_queue_view) == 1);
    assert(w->tech_count == 0 && w->tech_defs == NULL);
    printf("native research action: real admission, timed Loom, active cleanup/refund, teardown skip and unbound-service guards OK\n");
}

static uint32_t research_command_clock(void *context) {
    return ((ps2_live_world_t *)context)->world_time_ms;
}

static void research_command_publish(void *context, uint32_t category,
                                     uint32_t subtype, int32_t parameter) {
    uint32_t *published = context;
    published[0] = category;
    published[1] = subtype;
    published[2] = (uint32_t)parameter;
}

static int32_t training_refusals[5];
static ps2_object_player_t *training_refusal_player;

static int training_refusal(ps2_object_player_t *player, int32_t a1, int32_t unit,
                            int32_t object, int32_t notification) {
    training_refusal_player = player;
    training_refusals[0]++;
    training_refusals[1] = a1;
    training_refusals[2] = unit;
    training_refusals[3] = object;
    training_refusals[4] = notification;
    return 1;
}

static int training_full_notice(void *context, int32_t message, int32_t player,
                                int32_t unit) {
    int32_t *notice = context;
    notice[0]++;
    notice[1] = message;
    notice[2] = player;
    notice[3] = unit;
    return 1;
}

static const uint8_t *training_packet(ps2_live_world_t *w,
                                      ps2_command_manager_t *manager,
                                      ps2_command_comms_t *comms, int32_t object) {
    const uint8_t *packet;
    int32_t size = 0;
    assert(ps2_func_2D0EC0(w, manager, 1, object, 83, 0x12348001) == 1 &&
           ps2_func_18A780(comms, &packet, &size) == 1 && size == 16 &&
           packet[0] == 0x64 && packet[8] == 1 && packet[10] == 83 &&
           packet[12] == 0x01 && packet[13] == 0x80 &&
           packet[14] == 0x34 && packet[15] == 0x12);
    return packet;
}

static void check_ai_stop_order(ps2_live_world_t *w) {
    ps2_object_t *villager = NULL, *foreign = research_town_center(w, 1);
    ps2_behavior_slot_t *slot;
    for(int i = 0; i < w->players[2].objects.count && villager == NULL; ++i) {
        ps2_object_t *o = w->players[2].objects.items[i];
        if(o->master->id == 83 && o->state == 2 && o->fC8 != NULL)
            villager = o;
    }
    assert(villager != NULL && foreign != NULL && w->ai_players[2] != NULL &&
           w->ai_stop_count == 0);
    slot = villager->fC8;
    assert(ps2_func_13A280(villager, NULL, -1, villager->x + 3.0f, villager->y,
                           villager->z, &w->action_queue_view) == 1 &&
           ps2_func_139720(villager->fCC) == 1);
    /* 2E1930 queues 202D00's STOP; nothing happens before the command turn. */
    assert(w->action_make_view.player_vt168(&w->players[2], 83, villager->id, -1, -1) == 1 &&
           w->action_make_view.player_vt168(&w->players[2], 83, foreign->id, -1, -1) == 1 &&
           w->ai_stop_count == 2 && ps2_func_139720(villager->fCC) == 1);
    assert(ps2_live_world_flush_ai_orders(w) == 1 && w->ai_stop_count == 0 &&
           ps2_func_139720(villager->fCC) == 0 && slot->state->f44[0] == -1 &&
           slot->state->f44[1] == -1 && slot->state->f44[2] == -1 &&
           slot->state->f31 == 0);
    {
        const float pos[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
        assert(ps2_func_13A280(villager, NULL, -1, villager->x + 3.0f,
                               villager->y, villager->z, &w->action_queue_view) == 1 &&
               ps2_func_150920(slot->state, pos, (int16_t)villager->id,
                               0x2C2, -1, 0, 100) == 1);
        assert(w->update_view.behavior_1471F0(slot->state, 50) == 1 &&
               slot->state->f31 == 1 &&
               ps2_func_139720(villager->fCC) == 1);
        assert(ps2_func_138D10(villager->fCC, &w->action_queue_view) >= 0);
        ps2_func_1471B0(slot->state, -1);
        assert(w->update_view.behavior_1471F0(slot->state, 50) == 1 &&
               slot->state->f31 == 0 &&
               slot->state->f44[0] == -1 && slot->state->f44[2] == -1);
        assert(ps2_func_150920(slot->state, pos, (int16_t)villager->id,
                               0x2BD, -1, 0, 100) == 1 &&
               w->update_view.behavior_1471F0(slot->state, 50) == -1 &&
               slot->state->f31 == 1);
        slot->state->f31 = 0;
    }
    printf("native AI STOP 0x2C2: queued 202D00 command, 202D60 ownership, 147A50/14CAC0 stop and 149E30/197A90 action clear OK\n");
}

static void check_native_training_exit(ps2_live_world_t *w) {
    ps2_object_t *building = research_town_center(w, 1);
    const ps2_object_master_t *master = w->players[1].master[83];
    ps2_object_terrain_tables_t *tables = w->session->terrain_tables;
    const float blocked[GENIE_TERRAIN_COST_COUNT] = {0};
    const ps2_tribe_panel_view_t panel = {0};
    const float *saved;
    float x = -1.0f, y = -1.0f;
    assert(building != NULL && master != NULL && master->type == 70 &&
           tables != NULL && master->terrain_effect_id >= 0 &&
           (size_t)master->terrain_effect_id < GENIE_TERRAIN_TABLE_COUNT);
    {
        uint32_t before = w->ai_stop_count;
        assert(w->ai_players[1] == NULL && w->ai_players[2] != NULL &&
               w->action_make_view.player_vt168(&w->players[1], 83, building->id, -1, -1) == 1 &&
               w->ai_stop_count == before &&
               w->action_make_view.player_vt168(&w->players[2], 83, -1, -1, -1) == 1 &&
               w->ai_stop_count == before &&
               w->action_make_view.player_vt168(&w->players[2], 83, building->id, -1, -1) == 1 &&
               w->ai_stop_count == before + 1);
        w->ai_stop_count = before;
    }
    assert(w->native_primary_panel == NULL &&
           w->action_make_view.game_vt44(w, 0x66, 1, 83, building->id, 0) == 1);
    {
        /* Case0x68 reaches the owner's player118 tail: the 1AAB30 seed is
         * restored with 1AAB70 and 1E9130 clears the controller bounds. */
        ps2_object_t *ai_building = research_town_center(w, 2);
        uint32_t ai_before = w->unported_ai_notifications;
        uint32_t expected;
        ps2_func_119858(0x1234);
        (void)ps2_func_119868();
        expected = (uint32_t)ps2_func_1AAB30();
        ps2_func_119858(0x1234);
        (void)ps2_func_119868();
        w->collision_input.bounds[0] = 7;
        assert(w->action_make_view.game_vt44(w, 0x68, 1, 83, building->id, 0) == 1 &&
               ps2_random_get_state() == expected &&
               w->collision_input.bounds[0] == -1 &&
               w->collision_input.bounds[3] == -1 &&
               w->unported_ai_notifications == ai_before);
        assert(ai_building != NULL &&
               w->action_make_view.game_vt44(w, 0x68, 2, 83, ai_building->id, 0) == 1 &&
               w->unported_ai_notifications == ai_before + 1);
        assert(w->action_make_view.game_vt44(w, 0x68, 1, 83, -12345, 0) == -1);
        assert(w->players[1].vtable->notify_event(&w->players[1], 1, 1, 0x206, 0x266, 0, 0) == 1 &&
               w->players[1].vtable->notify_event(&w->players[1], 1, 1, 0x20C, 0x267, 0, 0) == 1);
    }
    w->native_primary_panel = &panel;
    assert(w->registry.current_player == 1 &&
           w->action_make_view.game_vt44(w, 0x68, 1, 83, building->id, 0) == -1 &&
           w->action_make_view.game_vt44(w, 0x68, 2, 83, building->id, 0) == 1 &&
           w->players[1].vtable->notify_event(&w->players[1], 1, 1, 0x207, 0x266, 0, 0) == -1 &&
           w->players[2].vtable->notify_event(&w->players[2], 2, 2, 0x207, 0x266, 0, 0) == 1);
    assert(w->action_make_view.game_vt44(w, 0x67, 1, 83, 0, 0) == 1 &&
           w->action_make_view.game_vt44(w, 0x66, 2, 83, building->id, 0) == 1 &&
           w->action_make_view.game_vt44(w, 0x66, 1, 83, building->id, 0) == -1);
    w->native_primary_panel = NULL;
    assert(w->action_make_view.func_271B40(building, master, &x, &y) == 1);
    assert(x >= 0.0f && y >= 0.0f &&
           (x != building->x || y != building->y));
    ps2_object_master_t *private = ps2_object_master_table_entry(w->player_master_tables[1], 83);
    int16_t saved_id = private->id;
    assert(private == master);
    private->id = 293;
    x = y = -1.0f;
    assert(w->action_make_view.func_271B40(building, master, &x, &y) == 1);
    private->id = saved_id;
    saved = tables->costs[master->terrain_effect_id];
    tables->costs[master->terrain_effect_id] = blocked;
    x = y = -1.0f;
    assert(w->action_make_view.func_271B40(building, master, &x, &y) == 0 &&
           x == -1.0f && y == -1.0f);
    tables->costs[master->terrain_effect_id] = saved;
    ps2_object_master_t foreign = *master;
    assert(w->action_make_view.func_271B40(building, &foreign, &x, &y) == -1 &&
           x == -1.0f && y == -1.0f);
}

static void check_native_training_commands(ps2_live_world_t *w) {
    ps2_object_player_t *player = &w->players[1];
    ps2_object_t *building = research_town_center(w, 1);
    float food = player->resources[0], population = player->resources[80];
    float pending_food = player->resource_f4C[0];
    ps2_command_arena_t arena = {0};
    ps2_command_buffer_t buffer;
    ps2_command_comms_t comms;
    ps2_command_flush_guard_t guard = {0};
    ps2_command_manager_t manager;
    uint32_t published[3] = {0};
    const uint8_t *packet;
    int (*saved_refusal)(ps2_object_player_t *, int32_t, int32_t, int32_t, int32_t) =
        w->action_core_b_view.player_vt164;
    assert(building != NULL && building->f157 == 0 && building->f154 == -1 &&
           building->f14C->head == NULL && player->resource_f3C[0] == 0.0f &&
           food >= 100.0f && saved_refusal != NULL &&
           ps2_func_197FF0(&buffer, &arena) == 1 &&
           ps2_command_comms_init(&comms, &buffer, 9, 0,
                                  research_command_publish, published) == 1 &&
           ps2_command_manager_init(&manager, &comms, &guard, research_command_clock, w) == 1);
    assert(ps2_func_2D0EC0(NULL, NULL, -1, -1, 83, 7) == 0);
    w->action_core_b_view.player_vt164 = training_refusal;
    packet = training_packet(w, &manager, &comms, 0x12348001);
    assert(packet[4] == 0x01 && packet[5] == 0x80 &&
           packet[6] == 0x34 && packet[7] == 0x12 &&
           player->resource_f3C[0] == 50.0f &&
           ps2_func_2CCCE0(w, packet, 16, NULL) == 0 &&
           player->resource_f3C[0] == 0.0f && player->resources[0] == food &&
           training_refusal_player == player && training_refusals[0] == 1 &&
           training_refusals[1] == 0 && training_refusals[2] == 83 &&
           training_refusals[3] == 0x12348001 &&
           training_refusals[4] == 0x12348001);
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 15, NULL) == -1 &&
           player->resource_f3C[0] == 50.0f &&
           ps2_func_26AD20(building, 0x1000) == 1);
    uint8_t state = building->state;
    building->state = 0;
    assert(ps2_func_2CCCE0(w, packet, 16, NULL) == 0 &&
           player->resource_f3C[0] == 0.0f &&
           ps2_func_26AD20(building, 0x1000) == 0 &&
           training_refusals[0] == 2 && player->resources[0] == food);
    building->state = state;
    const ps2_object_master_t *saved_master = player->master[83];
    ps2_object_master_t unavailable = *saved_master;
    for(int gate = 0; gate < 2; ++gate) {
        unavailable = *saved_master;
        if(gate == 0)
            unavailable.f42 = 0;
        else
            unavailable.train_location = -1;
        player->master[83] = &unavailable;
        packet = training_packet(w, &manager, &comms, building->id);
        assert(ps2_func_2CCCE0(w, packet, 16, NULL) == 0 &&
               player->resource_f3C[0] == 0.0f && player->resources[0] == food &&
               building->f157 == 0 && ps2_func_26AD20(building, 0x1000) == 0);
    }
    player->master[83] = saved_master;
    player->resource_f00 = 1;
    assert(ps2_func_2D0EC0(w, &manager, 1, building->id, 83, -1) == -1 &&
           player->resource_f3C[0] == 0.0f && player->resources[0] == food);
    player->resource_f00 = 0;
    packet = training_packet(w, &manager, &comms, building->id);
    player->resource_f00 = 1;
    assert(ps2_func_2CCCE0(w, packet, 16, NULL) == -1 &&
           player->resource_f3C[0] == 0.0f && player->resources[0] == food &&
           building->f157 == 0 && ps2_func_26AD20(building, 0x1000) == 0);
    player->resource_f00 = 0;
    assert(ps2_live_world_research_tech(w, building, 22) == 1);
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 16, NULL) == 0 &&
           player->resource_f3C[0] == 0.0f && player->resources[0] == food &&
           building->f157 == 0 &&
           ps2_func_138D10(building->f12C, &w->action_queue_view) == 1);
    w->action_core_b_view.player_vt164 = saved_refusal;
    ps2_behavior_state_t behavior = {.owner = building};
    ps2_behavior_slot_t slot = {.state = &behavior};
    ps2_behavior_slot_t *saved_behavior = building->fC8;
    building->fC8 = &slot;
    player->resources[0] = 0.0f;
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 16, NULL) == 1 &&
           building->f157 == 0 && player->resources[0] == 0.0f &&
           player->resource_f3C[0] == 0.0f && behavior.f44[2] == 0x26C &&
           behavior.f44[3] == -32767 && behavior.f44[4] == -1);
    player->resources[0] = food;
    assert(ps2_func_2D0EC0(w, &manager, 1, building->id, 83, -1) == 1 &&
           ps2_func_2D0EC0(w, &manager, 1, building->id, 83, -1) == 1 &&
           player->resource_f3C[0] == 100.0f && player->resources[0] == food);
    for(int command = 0; command < 2; ++command) {
        int32_t size = 0;
        assert(ps2_func_18A780(&comms, &packet, &size) == 1 && size == 16 &&
               ps2_func_2CCCE0(w, packet, 16, NULL) == 1 &&
               building->f157 == 1 && building->f158 == command + 1 &&
               building->f150[0].id == 83 && building->f150[0].count == command + 1 &&
               player->resources[0] == food - (command + 1) * 50.0f &&
               player->resources[80] == population + command + 1);
    }
    assert(player->resource_f3C[0] == 0.0f &&
           player->resource_f4C[0] == pending_food &&
           ps2_func_270530(building, &w->production_cancel_view) == 1 &&
           player->resources[0] == food && player->resources[80] == population);
    player->resources[0] = 1000.0f;
    assert(ps2_func_26FCC0(building, 83, 15, NULL) == 1 &&
           building->f158 == 15 && player->resources[0] == 250.0f);
    ps2_object_production_cancel_view_t missing_game = {0};
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 16, &missing_game) == -1 &&
           building->f158 == 15 && player->resources[0] == 250.0f &&
           player->resource_f3C[0] == 0.0f && ps2_func_26AD20(building, 0x1000) == 0);
    int32_t notice[4] = {0};
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 16, NULL) == 1 && building->f158 == 15 &&
           player->resources[0] == 250.0f && player->resource_f3C[0] == 0.0f);
    const ps2_tribe_panel_view_t unbound_panel = {.self = w};
    w->native_primary_panel = &unbound_panel;
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 16, NULL) == -1 && building->f158 == 15 &&
           player->resources[0] == 250.0f && player->resource_f3C[0] == 0.0f);
    int16_t current_player = w->registry.current_player;
    w->registry.current_player = 2;
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 16, NULL) == 1 && building->f158 == 15 &&
           player->resources[0] == 250.0f && player->resource_f3C[0] == 0.0f);
    w->registry.current_player = current_player;
    w->native_primary_panel = NULL;
    ps2_object_production_cancel_view_t production = {
        .game = notice, .game_notify = training_full_notice
    };
    packet = training_packet(w, &manager, &comms, building->id);
    assert(ps2_func_2CCCE0(w, packet, 16, &production) == 1 &&
           notice[0] == 1 && notice[1] == 0x84 && notice[2] == 1 && notice[3] == 83 &&
           building->f158 == 15 && player->resources[0] == 250.0f &&
           player->resource_f3C[0] == 0.0f &&
           ps2_func_270530(building, &w->production_cancel_view) == 1 &&
           player->resources[0] == 1000.0f && player->resources[80] == population);
    player->resources[0] = food;
    building->fC8 = saved_behavior;
    ps2_command_manager_release(&manager);
    printf("native training commands: transport/reservations, refusals, private payment/merge, admitted-not-queued and explicit full-queue notification OK\n");
}

static void check_native_training_completion(ps2_live_world_t *w) {
    ps2_object_t *building = research_town_center(w, 1);
    ps2_object_player_t *player = &w->players[1];
    const ps2_object_master_t *master = player->master[83];
    int count = player->objects.count;
    float pending = player->resources[81], saved_step = w->path_world_view.step;
    /* Native TC housing (5) is used up by the starting units; three births
     * below need explicit headroom or 270660 refuses with reason 4. */
    player->resources[4] += 3.0f;
    assert(building != NULL && building->f157 == 0 && building->f14C->head == NULL &&
           master != NULL && master->build_time > 0 && building->master->fD4 > 0.0f);
    assert(ps2_func_26FCC0(building, 83, 1, &w->production_cancel_view) == 1 &&
           building->f157 == 1);
    w->path_world_view.step = 0.0f;
    assert(ps2_func_270660(building, &w->update_view) == 1 &&
           building->f14C->head != NULL &&
           building->f14C->head->action->kind == 0x66);
    w->path_world_view.step = (float)master->build_time / building->master->fD4 - 0.1f;
    assert(ps2_func_270660(building, &w->update_view) == 1 &&
           player->objects.count == count && building->f157 == 1);
    w->path_world_view.step = 0.1f;
    assert(ps2_func_270660(building, &w->update_view) == 1 &&
           player->objects.count == count + 1 && building->f157 == 0 &&
           building->f14C->head == NULL && player->resources[81] == pending);
    ps2_object_t *created = player->objects.items[count];
    assert(created != NULL &&
           (created->master == master || created->master == player->master[293]) &&
           created->owner == player &&
           created->state == 2 && ps2_func_332E60(&w->registry, created->id) == created &&
           (created->x != building->x || created->y != building->y));
    w->path_world_view.step = saved_step;
    {
        /* All-blocked exit: 35DDD0 enters retry state0xA and game44 0x68
         * reaches player118; restoring the row lets the retry give birth. */
        ps2_object_terrain_tables_t *tables = w->session->terrain_tables;
        const float blocked[GENIE_TERRAIN_COST_COUNT] = {0};
        const float *saved_row = tables->costs[master->terrain_effect_id];
        int retries = 0;
        assert(player->master[293] == NULL ||
               player->master[293]->terrain_effect_id == master->terrain_effect_id);
        assert(ps2_func_26FCC0(building, 83, 1, &w->production_cancel_view) == 1);
        w->path_world_view.step = 0.0f;
        assert(ps2_func_270660(building, &w->update_view) == 1);
        tables->costs[master->terrain_effect_id] = blocked;
        w->collision_input.bounds[0] = 7;
        w->path_world_view.step = (float)master->build_time / building->master->fD4 + 0.1f;
        assert(ps2_func_270660(building, &w->update_view) == 1 &&
               player->objects.count == count + 1 && building->f157 == 1 &&
               building->f14C->head != NULL &&
               building->f14C->head->action->f0C == 0xA &&
               w->collision_input.bounds[0] == -1);
        tables->costs[master->terrain_effect_id] = saved_row;
        w->path_world_view.step = 1.0f;
        while(player->objects.count == count + 1 && retries < 32) {
            assert(ps2_func_270660(building, &w->update_view) == 1);
            ++retries;
        }
        assert(player->objects.count == count + 2 && building->f157 == 0 &&
               building->f14C->head == NULL && player->resources[81] == pending);
        count++;
        w->path_world_view.step = saved_step;
    }
    assert(ps2_func_26FCC0(building, 83, 1, &w->production_cancel_view) == 1);
    float duration = (float)master->build_time / building->master->fD4;
    uint32_t limit = (uint32_t)ceilf(duration * 10.0f) + 1u;
    uint32_t ticks = 0;
    while(player->objects.count == count + 1 && ticks < limit) {
        assert(ps2_live_world_tick(w, 100) == 1);
        ++ticks;
        if((float)ticks * 0.1f < duration - 0.0001f)
            assert(player->objects.count == count + 1);
    }
    assert(player->objects.count == count + 2 && building->f157 == 0 &&
           building->f14C->head == NULL && player->resources[81] == pending);
    created = player->objects.items[count + 1];
    assert(created != NULL &&
           (created->master == master || created->master == player->master[293]) &&
           created->owner == player &&
           created->state == 2 && ps2_func_332E60(&w->registry, created->id) == created);
    printf("native training completion: %.1fs threshold, real world tick birth at %.1fs, blocked-exit 0xA/player118 retry, registry/private master and population release OK\n",
           (double)duration, (double)ticks * 0.1);
}

static void check_queued_native_research(ps2_live_world_t *w) {
    ps2_object_player_t *player = &w->players[1];
    ps2_object_t *building = research_town_center(w, 1);
    ps2_technology_state_t *state = &w->native_tech_states[1][22];
    float gold = player->resources[3];
    int16_t hp = player->master[83]->hitpoints;
    int16_t other_hp = w->players[2].master[83]->hitpoints;
    int16_t tech = -7;
    int pct = -9;
    float food = player->resources[0];
    float pending_food = player->resource_f4C[0];
    assert(building != NULL && building->master->fD4 == 1.0f &&
           (player->resources[86] <= 0.0f || player->resources[86] == 1.0f) &&
           building->f12C != NULL && building->f12C->head == NULL && state->status == 1);
    assert(w->action_core_b_view.func_2E03F0(player, 83, 1, 1.0f) == 1 &&
           player->resources[0] == food - 50.0f && player->resource_f4C[0] == pending_food &&
           ps2_func_2E04D0(player, 83) == 1 && player->resources[0] == food);
    assert(ps2_func_2E44A0(player, 22, 1) == 1 &&
           player->resource_f3C[3] > 0.0f && player->resources[3] == gold &&
           state->status == 1);
    float reserved_gold = player->resource_f3C[3];
    assert(ps2_func_2E4580(player, 22, 1) == 1 &&
           player->resource_f3C[3] == 0.0f && player->resources[3] == gold &&
           state->status == 1);
    player->technology = NULL;
    assert(ps2_live_world_research_tech(w, building, 22) == -1 &&
           player->resources[3] == gold && state->status == 1 &&
           building->f12C->head == NULL);
    player->technology = &w->native_tech_views[1];
    ps2_object_action_list_t *queue = building->f12C;
    building->f12C = NULL;
    assert(ps2_live_world_research_progress(w, building, &tech, &pct) == -1 &&
           tech == -7 && pct == -9);
    building->f12C = queue;
    assert(ps2_live_world_research_progress(w, building, &tech, &pct) == 0 &&
           tech == -7 && pct == -9);
    assert(ps2_live_world_research_tech(w, building, -1) == -1 &&
           player->resources[3] == gold && building->f12C->head == NULL);
    assert(ps2_live_world_research_tech(w, building, 22) == 1 &&
           state->status == 2 && player->master[83]->hitpoints == hp);
    ps2_action_state_t *first = building->f12C->head->action;
    assert(first != NULL && first->kind == 0x67 && first->owner == building &&
           first->pool_flag != 0 && first->f0C == 6);
    building->f12C->head->action = NULL;
    assert(ps2_live_world_research_progress(w, building, &tech, &pct) == -1 &&
           tech == -7 && pct == -9);
    building->f12C->head->action = first;
    float charged = player->resources[3];
    assert(charged == gold - reserved_gold &&
           ps2_live_world_research_tech(w, building, 22) == 0 &&
           building->f12C->head->action == first && player->resources[3] == charged);
    assert(ps2_live_world_research_progress(w, building, &tech, &pct) == 1 &&
           tech == 22 && pct == 0);
    assert(ps2_live_world_tick(w, 100) >= 0 && state->status == 2 &&
           fabsf(state->progress - 0.1f) < 0.0001f);
    uint8_t flags[PS2_ACTION_COUNT];
    for(size_t i = 0; i < PS2_ACTION_COUNT; ++i) {
        flags[i] = w->action_pool.actions[i].pool_flag;
        w->action_pool.actions[i].pool_flag = 1;
    }
    assert(ps2_func_26FC20(building, 22, -1, &w->action_queue_view) == 0 &&
           building->f12C->head->action == first && player->resources[3] == charged &&
           fabsf(state->progress - 0.1f) < 0.0001f);
    for(size_t i = 0; i < PS2_ACTION_COUNT; ++i)
        w->action_pool.actions[i].pool_flag = flags[i];
    assert(ps2_func_26FC20(building, 22, -1, &w->action_queue_view) == 1 &&
           building->f12C->head->action != first && first->pool_flag == 0 &&
           state->status == 2 && state->progress == 0.0f && player->resources[3] == charged);
    assert(ps2_func_138D10(building->f12C, &w->action_queue_view) == 1 &&
           building->f12C->head == NULL && state->status == 1 &&
           state->progress == 0.0f && player->resources[3] == gold);
    assert(ps2_live_world_research_tech(w, building, 22) == 1 &&
           ps2_func_363810(building->f12C->head->action, &w->action_research_view) == 1 &&
           state->status == 1 && player->resources[3] == gold);
    assert(ps2_live_world_research_progress(w, building, &tech, &pct) == 1 &&
           tech == 22 && pct == 100);
    assert(ps2_func_138D10(building->f12C, &w->action_queue_view) == 1 &&
           building->f12C->head == NULL && player->resources[3] == gold);
    ps2_command_arena_t arena = {0};
    ps2_command_buffer_t buffer;
    ps2_command_comms_t comms;
    ps2_command_flush_guard_t guard = {0};
    ps2_command_manager_t manager;
    uint32_t published[3] = {0};
    const uint8_t *packet;
    int32_t size = 0;
    assert(ps2_func_197FF0(&buffer, &arena) == 1 &&
           ps2_command_comms_init(&comms, &buffer, 9, 0,
                                  research_command_publish, published) == 1 &&
           ps2_command_manager_init(&manager, &comms, &guard, research_command_clock, w) == 1);
    assert(ps2_func_2D1070(NULL, NULL, -1, -1, 22, 7) == 0 &&
           ps2_func_2D1070(w, &manager, -1, building->id, 22, 7) == -1 &&
           player->resource_f3C[3] == 0.0f && building->f12C->head == NULL &&
           ps2_func_26AD20(building, 0x1000) == 0);
    int32_t saved_capacity = w->registry.capacity;
    w->registry.capacity = 0;
    assert(ps2_func_2D1070(w, &manager, 1, building->id, 22, 7) == -1 &&
           player->resource_f3C[3] == 0.0f && player->resources[3] == gold &&
           ps2_func_26AD20(building, 0x1000) == 0);
    w->registry.capacity = saved_capacity;
    assert(ps2_func_2D1070(w, &manager, 1, 0x12348001, 22, 0x76543210) == 1 &&
           player->resource_f3C[3] == reserved_gold &&
           ps2_func_26AD20(building, 0x1000) == 0 &&
           ps2_func_18A780(&comms, &packet, &size) == 1 && size == 16 &&
           packet[4] == 0x01 && packet[5] == 0x80 &&
           packet[6] == 0x34 && packet[7] == 0x12 &&
           packet[12] == 0x10 && packet[13] == 0x32 &&
           packet[14] == 0x54 && packet[15] == 0x76 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           player->resource_f3C[3] == 0.0f && player->resources[3] == gold);
    ps2_behavior_state_t explicit_behavior = {.owner = building};
    ps2_behavior_slot_t explicit_slot = {.state = &explicit_behavior};
    ps2_behavior_slot_t *saved_explicit_behavior = building->fC8;
    building->fC8 = &explicit_slot;
    assert(ps2_func_2D1070(w, &manager, 1, building->id, 22, 0x12348001) == 1 &&
           ps2_func_26AD20(building, 0x1000) == 1 &&
           ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 1 &&
           building->f12C->head->action->research_f48 == 0x12348001 &&
           state->status == 2 && player->resource_f3C[3] == 0.0f &&
           player->resources[3] == charged && explicit_behavior.f44[2] == 0x26C &&
           explicit_behavior.f44[3] == -32767 && explicit_behavior.f44[4] == -1 &&
           ps2_func_26AD20(building, 0x1000) == 0);
    building->fC8 = saved_explicit_behavior;
    assert(ps2_func_138D10(building->f12C, &w->action_queue_view) == 1 &&
           building->f12C->head == NULL && state->status == 1 &&
           player->resources[3] == gold);
    ps2_object_selection_t *selection = player->selection;
    assert(selection != NULL && selection->primary == NULL);
    selection->items[0] = building;
    selection->count = 1;
    assert(ps2_func_2DF460(NULL, NULL, player, 22) == 0 &&
           player->resource_f3C[3] == 0.0f);
    ps2_object_t selected_unit = {.master = player->master[83], .owner = player};
    selection->primary = &selected_unit;
    assert(ps2_func_2DF460(NULL, NULL, player, 22) == 0 &&
           player->resource_f3C[3] == 0.0f);
    selection->primary = building;
    assert(ps2_func_2DF460(w, &manager, player, 22) == 1 &&
           state->status == 1 && player->resource_f3C[3] == reserved_gold &&
           ps2_func_26AD20(building, 0x1000) == 1);
    uint8_t selection_state = building->state;
    building->state = 0;
    assert(ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           state->status == 1 && player->resource_f3C[3] == 0.0f &&
           player->resources[3] == gold && ps2_func_26AD20(building, 0x1000) == 0);
    building->state = selection_state;
    selection->primary = NULL;
    selection->items[0] = NULL;
    selection->count = 0;
    assert(ps2_func_2D0FB0(w, &manager, building, 22) == 1 &&
           ps2_func_26AD20(building, 0x1000) == 1);
    assert(ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, 15) == -1 &&
           player->resource_f3C[3] == reserved_gold && player->resources[3] == gold);
    uint8_t saved_state = building->state;
    building->state = 0;
    assert(ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           state->status == 1 && player->resource_f3C[3] == 0.0f &&
           player->resources[3] == gold && ps2_func_26AD20(building, 0x1000) == 0);
    building->state = saved_state;
    ps2_action_state_t busy = {.kind = 0x66, .f0C = 6, .owner = building,
        .make_f60 = 83, .make_f58 = 0.5f};
    ps2_action_node_t busy_node = {.action = &busy};
    ps2_action_node_t *saved_head = building->fCC->head;
    building->fCC->head = &busy_node;
    assert(ps2_func_2D0FB0(w, &manager, building, 22) == 1 &&
           ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           building->fCC->head == &busy_node && state->status == 1 &&
           player->resource_f3C[3] == 0.0f && player->resources[3] == gold);
    building->fCC->head = saved_head;
    const ps2_object_master_t *saved_master = building->master;
    assert(player->master[12] != NULL && player->master[12]->type == GENIE_UNIT_BUILDING);
    building->master = player->master[12];
    assert(ps2_func_2D0FB0(w, &manager, building, 22) == 1 &&
           ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           state->status == 1 && player->resource_f3C[3] == 0.0f &&
           player->resources[3] == gold);
    building->master = saved_master;
    for(size_t i = 0; i < PS2_ACTION_COUNT; ++i) {
        flags[i] = w->action_pool.actions[i].pool_flag;
        w->action_pool.actions[i].pool_flag = 1;
    }
    assert(ps2_func_2D0FB0(w, &manager, building, 22) == 1 &&
           ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           building->f12C->head == NULL && state->status == 1 &&
           player->resource_f3C[3] == 0.0f && player->resources[3] == gold);
    for(size_t i = 0; i < PS2_ACTION_COUNT; ++i)
        w->action_pool.actions[i].pool_flag = flags[i];
    assert(ps2_func_2D0FB0(w, &manager, building, 22) == 1 &&
           ps2_func_2D0FB0(w, &manager, building, 22) == 1 &&
           player->resource_f3C[3] == 2.0f * reserved_gold &&
           state->status == 1 && player->resources[3] == gold);
    assert(ps2_func_18A780(&comms, &packet, &size) == 1 && size == 16 &&
           packet[0] == 0x65 && packet[8] == 1 && packet[10] == 22 &&
           packet[1] == 0 && packet[2] == 0 && packet[3] == 0 &&
           packet[9] == 0 && packet[11] == 0 && packet[12] == 0xFF &&
           packet[13] == 0xFF && packet[14] == 0xFF && packet[15] == 0xFF);
    ps2_behavior_state_t behavior = {.owner = building};
    ps2_behavior_slot_t slot = {.state = &behavior};
    ps2_behavior_slot_t *saved_behavior = building->fC8;
    building->fC8 = &slot;
    assert(ps2_func_2CCF20(w, packet, (size_t)size) == 1 &&
           state->status == 2 && player->resource_f3C[3] == reserved_gold &&
           player->resources[3] == charged && behavior.f44[2] == 0x26C &&
           behavior.f44[3] == -1 && behavior.f44[4] == -1 &&
           behavior.f50[0] == -1.0f && behavior.f50[1] == -1.0f && behavior.f50[2] == -1.0f);
    assert(ps2_func_26AD20(building, 0x1000) == 0);
    building->fC8 = saved_behavior;
    assert(ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           player->resource_f3C[3] == 0.0f && player->resources[3] == charged);
    int16_t work_kind, work_id, work_pct;
    uint8_t work_flag = 9;
    assert(building->vtable->work_state(building, &work_kind, &work_id, &work_pct,
                                       &work_flag, 0) == 1 &&
           work_kind == 0x67 && work_id == 22 && work_pct == 0 && work_flag == 9);
    uint32_t started = w->world_time_ms;
    for(unsigned i = 0; i < 249; ++i) {
        assert(ps2_live_world_tick(w, 100) >= 0 && state->status == 2 &&
               player->master[83]->hitpoints == hp);
    }
    assert(w->world_time_ms - started == 24900 &&
           fabsf(state->progress - 24.9f) < 0.0001f &&
           ps2_live_world_research_progress(w, building, &tech, &pct) == 1 &&
           tech == 22 && pct == 99);
    assert(building->vtable->work_state(building, &work_kind, &work_id, &work_pct,
                                       &work_flag, 0) == 1 && work_pct == 99);
    assert(ps2_live_world_tick(w, 100) >= 0 && w->world_time_ms - started == 25000 &&
           state->status == 3 &&
           player->master[83]->hitpoints == hp + 15 &&
           w->players[2].master[83]->hitpoints == other_hp);
    assert(building->f12C->head == NULL &&
           ps2_live_world_research_progress(w, building, &tech, &pct) == 0 &&
           ps2_live_world_research_tech(w, building, 22) == 0);
    assert(ps2_func_2D0FB0(w, &manager, building, 22) == 1 &&
           player->resource_f3C[3] == reserved_gold && player->resources[3] == charged);
    assert(ps2_func_18A780(&comms, &packet, &size) == 1 &&
           ps2_func_2CCF20(w, packet, (size_t)size) == 0 &&
           player->resource_f3C[3] == 0.0f && player->resources[3] == charged);
    ps2_command_manager_release(&manager);
    assert(w->tech_count == 0 && w->tech_defs == NULL && w->tech_status[1] == NULL);
    printf("native research queue: real f12C/tick, replacement/refund, pool exhaustion, 24.9/25s threshold and private Loom effects OK\n");
}

static ps2_object_t *find_king(const ps2_live_world_t *w, int player) {
    for(int i = 0; i < w->players[player].objects.count; ++i) {
        ps2_object_t *o = w->players[player].objects.items[i];
        if(o->master->id == 434 && o->state == 2)
            return o;
    }
    return NULL;
}

/* 2DD3F0: with application+120A set, a player whose king count is zero loses
 * although the rest of its town still stands; without it nothing changes. */
static void check_regicide(const ps2_los_tables_t *los, const char *elf) {
    char msg[128];
    for(int players = 2; players <= 4; ++players) {
        for(int human = 0; human <= 1; ++human) {
            ps2_rms_config_t cfg = {
                .map_index = 0, .map_size = players == 2 ? 96 : 120,
                .player_count = players, .player_civ = 1, .ai_civ = 2,
                .ai_civ_extra = {3, 4}, .game_mode = PS2_RMS_MODE_REGICIDE,
                .seed = 0xA144u
            };
            ps2_campaign_session_t *s =
                ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
            ps2_live_world_t *w;
            assert(s != NULL && s->regicide == 1);
            w = ps2_live_world_create(s, elf);
            assert(w != NULL);
            for(int p = 1; p <= players; ++p)
                assert(find_king(w, p) != NULL && w->players[p].counts_a.by_id[434] == 1 &&
                       w->native_tech_states[p][408].status == -1);
            for(int t = 0; t < 40; ++t)
                assert(ps2_live_world_tick(w, 100) == 1);
            assert(w->outcome == 0 && !w->game_over);
            /* The players that lose their king: the human, or each AI in turn. */
            for(int p = human ? 1 : 2; p <= (human ? 1 : players); ++p) {
                ps2_object_t *king = find_king(w, p);
                assert(king != NULL && w->outcome == 0 && w->players[p].fBA6 == 0);
                king->hitpoints = 0.0f;
                king->state = 3;
                for(int t = 0; t < 600 && w->players[p].fBA6 == 0; ++t)
                    assert(ps2_live_world_tick(w, 100) == 1);
                assert(w->players[p].fBA6 == 2 && research_town_center(w, p) != NULL);
            }
            assert(ps2_live_world_tick(w, 100) == 1);
            assert(w->outcome == (human ? -1 : 1));
            assert(human || (w->game_over && w->players[1].fBA6 == 1));
            ps2_live_world_release(w);
            /* Any other mode ignores the kings. */
            if(players == 2 && human) {
                s->regicide = 0;
                w = ps2_live_world_create(s, elf);
                assert(w != NULL);
                find_king(w, 1)->state = 3;
                for(int t = 0; t < 100; ++t)
                    assert(ps2_live_world_tick(w, 100) == 1);
                assert(find_king(w, 1) == NULL && w->players[1].fBA6 == 0 && w->outcome == 0);
                ps2_live_world_release(w);
            }
            ps2_campaign_session_release(s);
        }
    }
    puts("RMS Regicide: losing the king defeats human and AI, 2-4 players OK");
}

static ps2_campaign_session_t *victory_session(ps2_rms_config_t *cfg, const ps2_los_tables_t *los,
                                               int victory, int amount) {
    char msg[128];
    *cfg = (ps2_rms_config_t){.map_index = 0, .map_size = 96, .player_count = 3,
                              .player_civ = 1, .ai_civ = 2, .ai_civ_extra = {3},
                              .difficulty = 4, .population = 75, .victory = victory,
                              .victory_time = victory == 7 ? amount : 0,
                              .victory_score = victory == 8 ? amount : 0,
                              .rules = PS2_RULES_SPREAD_RELICS, .seed = 0xA144u};
    ps2_campaign_session_t *s = ps2_rms_generate_session(cfg, los, msg, sizeof msg);
    assert(s != NULL && s->victory == victory && s->victory_amount == amount);
    return s;
}

static ps2_object_t *put_building(ps2_live_world_t *w, int player, int16_t id, uint8_t state) {
    const ps2_object_t *tc = research_town_center(w, player);
    assert(tc != NULL);
    for(int r = 5; r < 24; ++r)
        for(int dy = -r; dy <= r; ++dy)
            for(int dx = -r; dx <= r; ++dx) {
                int clear = 1;
                if(abs(dx) != r && abs(dy) != r)
                    continue;
                for(int y = -2; y <= 2 && clear; y += 2)
                    for(int x = -2; x <= 2 && clear; x += 2)
                        clear = ps2_live_world_site_clear(w, 70, tc->x + dx + x,
                                                          tc->y + dy + y) == 1;
                if(clear)
                    return ps2_live_world_spawn_unit(w, player, id, tc->x + dx, tc->y + dy,
                                                     0.0f, state);
            }
    return NULL;
}

static int count_master(const ps2_live_world_t *w, int player, int id) {
    int count = 0;
    for(int i = 0; i < w->registry.capacity; ++i) {
        const ps2_object_t *o = w->registry.objects[i];
        count += o != NULL && o->master != NULL && o->master->id == id && o->state <= 2 &&
                 (player < 0 || o->owner == &w->players[player]);
    }
    return count;
}

static int sees(const ps2_live_world_t *w, int player, const ps2_object_t *o) {
    int count = w->visibility[player]->counts[(int)o->y * w->map_copy.width + (int)o->x];
    return count != 0 && count != 0xFF; /* 0xFF: not explored */
}

static ps2_live_world_t *saved_again(ps2_live_world_t *w, const ps2_rms_config_t *cfg,
                                     ps2_campaign_session_t *s, const char *elf) {
    ps2_live_save_info_t info = {.campaign = -1, .rms = *cfg}, out;
    uint8_t *data;
    size_t size;
    assert(ps2_live_save_write(w, &info, &data, &size) == 0 &&
           ps2_live_save_check(data, size, &out) == 0);
    ps2_func_119858(out.start_random);
    ps2_live_world_t *copy = ps2_live_world_create(s, elf);
    assert(copy != NULL && ps2_live_save_load(copy, data, size) == 0);
    free(data);
    return copy;
}

/* 3132A0, 366300, 366510, 366090 and 204D30: the ways to win besides conquest. */
static void check_victories(const ps2_los_tables_t *los, const char *elf) {
    ps2_rms_config_t cfg;
    ps2_live_clock_t clocks[PS2_LIVE_CLOCKS];
    ps2_live_world_t *w, *copy;
    ps2_object_t *wonder, *monastery;
    ps2_campaign_session_t *s = victory_session(&cfg, los, 0, 0);

    /* A wonder: started, finished, counting down, saved and won. */
    w = ps2_live_world_create(s, elf);
    assert(w != NULL && w->victory.mode == PS2_LIVE_VICTORY_STANDARD &&
           ps2_live_world_clocks(w, clocks) == 0);
    wonder = put_building(w, 1, 276, 0);
    assert(wonder != NULL && !sees(w, 2, wonder));
    assert(ps2_live_world_tick(w, 100) == 1 && !sees(w, 2, wonder));
    wonder->construction = 1.0f;
    for(int t = 0; t < 5; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(strcmp(w->chat_text, ps2_ui_string(3058)) == 0 && sees(w, 2, wonder) &&
           sees(w, 3, wonder) && ps2_live_world_clocks(w, clocks) == 0);
    copy = saved_again(w, &cfg, s, elf);
    assert(sees(copy, 2, wonder));
    ps2_live_world_release(copy);
    assert(wonder->vtable->set_state(wonder, 2) >= 0);
    for(int t = 0; t < 5; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(strstr(w->chat_text, "300") != NULL &&
           ps2_live_world_clocks(w, clocks) == 1 && clocks[0].kind == PS2_LIVE_CLOCK_WONDER &&
           clocks[0].player == 1 && clocks[0].years == 300);
    copy = saved_again(w, &cfg, s, elf);
    assert(sees(copy, 2, wonder) && ps2_live_world_tick(copy, 100) == 1 &&
           ps2_live_world_clocks(copy, clocks) == 1 && clocks[0].years == 300);
    ps2_live_world_release(copy);
    {
        ps2_action_state_t *action = ps2_func_139860(wonder->fCC);
        assert(action != NULL && action->kind == 0x78 && action->f0C == 7);
        float left = 3.0f;
        memcpy(&action->f2C, &left, sizeof left); /* +2C counts down from +64 */
        for(int t = 0; t < 30 && !w->outcome; ++t)
            assert(ps2_live_world_tick(w, 100) == 1);
        assert(w->outcome == 1 && w->victory.reason == 100 && w->players[1].fBA6 == 1 &&
               w->players[2].fBA6 == 2 && w->players[3].fBA6 == 2);
    }
    ps2_live_world_release(w);

    /* A rival's wonder that is lost takes its clock and its sight with it. */
    w = ps2_live_world_create(s, elf);
    assert(w != NULL && (wonder = put_building(w, 2, 276, 2)) != NULL);
    for(int t = 0; t < 5; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(sees(w, 1, wonder) && ps2_live_world_clocks(w, clocks) == 1 &&
           clocks[0].player == 2);
    {
        int32_t x = (int32_t)wonder->x, y = (int32_t)wonder->y;
        wonder->hitpoints = 0.0f;
        assert(wonder->vtable->state3(wonder) >= 0);
        for(int t = 0; t < 20; ++t)
            assert(ps2_live_world_tick(w, 100) == 1);
        assert(ps2_live_world_clocks(w, clocks) == 0 && w->outcome == 0 &&
               w->visibility[1]->counts[y * w->map_copy.width + x] == 0);
    }

    /* Every relic: held, saved, lost and held until the end. */
    assert(w->victory.relics > 0 && w->victory.relics == count_master(w, 0, 285));
    monastery = put_building(w, 1, 0x68, 2);
    assert(monastery != NULL && !sees(w, 2, monastery));
    monastery->f16C = (int16_t)w->victory.relics;
    w->players[1].resources[7] = (float)w->victory.relics;
    assert(ps2_live_world_tick(w, 100) == 1);
    assert(w->players[1].resources[55] == 1.0f && ps2_live_world_clocks(w, clocks) == 1 &&
           clocks[0].kind == PS2_LIVE_CLOCK_RELICS && clocks[0].player == 1 &&
           clocks[0].years == 300 && count_master(w, -1, 201) == 3 && sees(w, 2, monastery));
    for(int t = 0; t < 300; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(fabsf(w->victory.relic_time[1] - 2940.0f) < 1.0f);
    copy = saved_again(w, &cfg, s, elf);
    assert(copy->victory.relic_time[1] == w->victory.relic_time[1] &&
           copy->victory.relic_time[2] == -1.0f);
    ps2_live_world_release(copy);
    w->players[1].resources[7] -= 1.0f;
    assert(ps2_live_world_tick(w, 100) == 1);
    assert(strcmp(w->chat_text, ps2_ui_string(3030)) == 0 &&
           w->players[1].resources[55] == 0.0f && w->victory.relic_time[1] == -1.0f &&
           ps2_live_world_clocks(w, clocks) == 0);
    for(int t = 0; t < 5; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(count_master(w, -1, 201) == 0 && !sees(w, 2, monastery));
    w->players[1].resources[7] += 1.0f;
    assert(ps2_live_world_tick(w, 100) == 1 && w->victory.relic_time[1] == 3000.0f);
    w->victory.relic_time[1] = 2.0f;
    for(int t = 0; t < 20 && !w->outcome; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(w->outcome == 1 && w->victory.reason == 101 && w->players[2].fBA6 == 2);
    ps2_live_world_release(w);
    ps2_campaign_session_release(s);

    /* Time: the best score wins; two units a second, ten to the year. */
    s = victory_session(&cfg, los, 7, 3000);
    w = ps2_live_world_create(s, elf);
    assert(w != NULL && w->victory.mode == PS2_LIVE_VICTORY_TIME &&
           ps2_live_world_clocks(w, clocks) == 1 && clocks[0].years == 300);
    for(int t = 0; t < 100; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(fabsf(w->victory.time_left - 2980.0f) < 0.1f);
    copy = saved_again(w, &cfg, s, elf);
    assert(copy->victory.time_left == w->victory.time_left);
    ps2_live_world_release(copy);
    w->victory.time_left = 1000.1f;
    assert(ps2_live_world_tick(w, 100) == 1 && ps2_live_world_tick(w, 100) == 1);
    assert(w->victory.time_notice[0] && !w->victory.time_notice[1] &&
           strstr(w->chat_text, "100") != NULL);
    w->scores[2].total += 5000;
    w->victory.time_left = 1.1f;
    assert(ps2_live_world_tick(w, 100) == 1);
    assert(w->outcome == -1 && w->victory.reason == 103 && w->players[2].fBA6 == 1 &&
           w->players[3].fBA6 == 2);
    ps2_live_world_release(w);
    ps2_campaign_session_release(s);

    /* Score: the first to reach it. */
    s = victory_session(&cfg, los, 8, 4000);
    w = ps2_live_world_create(s, elf);
    assert(w != NULL && w->victory.mode == PS2_LIVE_VICTORY_SCORE);
    for(int t = 0; t < 20; ++t)
        assert(ps2_live_world_tick(w, 100) == 1);
    assert(w->outcome == 0 && ps2_live_world_clocks(w, clocks) == 0);
    w->scores[1].total += 5000;
    assert(ps2_live_world_update_status(w, 100) == 1);
    assert(w->outcome == 1 && w->victory.reason == 2 && w->players[2].fBA6 == 2);
    ps2_live_world_release(w);
    ps2_campaign_session_release(s);
    puts("RMS victories: wonder, relics, time and score, with notices, clocks and saves OK");
}

int main(int argc, char **argv) {
    ps2_resource_t table[200];
    ps2_los_tables_t *los;
    FILE *elf;
    char msg[128];
    int m;

    if(argc < 3) {
        fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF\n", argv[0]);
        return 1;
    }
    g_data = fopen(argv[1], "rb");
    elf = fopen(argv[2], "rb");
    assert(g_data != NULL && elf != NULL);
    assert(load_resource_table(elf, table, 200) == 0);
    los = load_los_tables(elf);
    fclose(elf);
    assert(ps2_campaign_runtime_init(table, 200, file_reader, g_data) == 0);
    assert(ps2_ui_load(argv[2]) == 0);
    size_t terrain_size;
    uint8_t *terrain_data = ps2_campaign_load_resource(168, &terrain_size);
    assert(terrain_data != NULL && terrain_size >= 140u + GENIE_MAX_TERRAINS * 416u);

    assert(ps2_rms_map_count() == 14);
    {
        ps2_rms_config_t invalid = {.player_count = 5};
        ps2_campaign_session_t *s =
            ps2_rms_generate_session(&invalid, los, msg, sizeof msg);
        assert(s == NULL && strstr(msg, "jugadores") != NULL);
    }
    for(m = 0; m < 14; ++m) {
        ps2_rms_config_t cfg = {
            .map_index = m, .map_size = 72, .player_count = 2,
            .player_civ = 1, .ai_civ = 2,
            .all_techs = m == 0,
            .game_mode = (m == 6) ? PS2_RMS_MODE_REGICIDE : PS2_RMS_MODE_RANDOM_MAP,
            .seed = 0x100u + (uint32_t)m
        };
        ps2_campaign_session_t *s = ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
        assert(s != NULL && s->world != NULL && s->campaign_resource == 0);
        assert(s->all_techs == cfg.all_techs);
        assert(s->world->map.width == 72 && s->world->player_count == 3);
        assert(s->world->player[1].unit_count >= 4 && s->world->player[2].unit_count >= 4);
        if(m == 0) {
            ps2_live_world_t *all_techs_world = ps2_live_world_create(s, argv[2]);
            assert(all_techs_world != NULL && all_techs_world->native_tech_count == 426);
            fprintf(stderr, "native RMS initial statuses: Dark Age=%d Loom=%d Feudal Age=%d\n",
                    all_techs_world->native_tech_states[1][104].status,
                    all_techs_world->native_tech_states[1][22].status,
                    all_techs_world->native_tech_states[1][101].status);
            assert(all_techs_world->native_tech_states[1][104].status == 3 &&
                   all_techs_world->native_tech_states[1][22].status == 1 &&
                   all_techs_world->native_tech_states[1][101].status == 0);
            for(int i = 0; i < all_techs_world->native_tech_count; ++i) {
                const ps2_technology_state_t *state =
                    &all_techs_world->native_tech_states[1][i];
                assert(state->cost_delta[0] == 0 && state->cost_delta[1] == 0 &&
                       state->cost_delta[2] == 0 && state->time_delta == 0);
            }
            {
                ps2_technology_state_t restricted[PS2_TECHNOLOGY_STATE_CAPACITY] = {{0}};
                ps2_technology_view_t view = all_techs_world->native_tech_views[1];
                ps2_technology_player_view_t owner = all_techs_world->native_tech_players[1];
                size_t bypassed = 0;
                view.states = restricted;
                owner.technology = &view;
                assert(ps2_func_1AEE80(&all_techs_world->tech_effect_view,
                                      s->player_civ[1]->info.tech_tree_id, &owner) == 1);
                for(int i = 0; i < all_techs_world->native_tech_count; ++i) {
                    const uint8_t *bytes = all_techs_world->native_tech_defs[i].bytes;
                    int16_t civilization = (int16_t)((uint16_t)bytes[0x12] |
                                                     (uint16_t)bytes[0x13] << 8);
                    if(restricted[i].status == -1 && civilization <= 0) {
                        assert(all_techs_world->native_tech_states[1][i].status >= 0);
                        ++bypassed;
                    }
                }
                assert(bypassed > 0);
            }
            check_native_research_action(all_techs_world);
            ps2_live_world_release(all_techs_world);
            all_techs_world = ps2_live_world_create(s, argv[2]);
            assert(all_techs_world != NULL);
            check_ai_stop_order(all_techs_world);
            check_native_training_exit(all_techs_world);
            check_native_training_commands(all_techs_world);
            check_native_training_completion(all_techs_world);
            check_queued_native_research(all_techs_world);
            {
                const ps2_object_master_t *tower = all_techs_world->players[1].master[79];
                const ps2_object_master_t *other = all_techs_world->players[2].master[79];
                const ps2_object_master_t *archer = all_techs_world->players[1].master[4];
                ps2_object_t *villager = NULL;
                assert(tower != NULL && other != NULL && tower != other &&
                       tower->f42 == 0 && other->f42 == 0 &&
                       archer != NULL && archer->f42 == 0);
                for (int i = 0; i < all_techs_world->players[1].objects.count; ++i) {
                    ps2_object_t *o = all_techs_world->players[1].objects.items[i];
                    if (o != NULL && o->state == 2 && o->master != NULL &&
                        o->master->id == 83) {
                        villager = o;
                        break;
                    }
                }
                assert(villager != NULL &&
                       ps2_live_world_select(all_techs_world, villager, 0) == 1);
                int dark_count = 0, feudal_count = 0;
                assert(ps2_live_world_list_commands_page(all_techs_world, 0, NULL, 0,
                                                          &dark_count) == 0 &&
                       command_index(all_techs_world, PS2_LIVE_CMD_BUILD, 79) == -1);
                assert(ps2_func_2D34A0(&all_techs_world->native_tech_views[1], 101) == 1 &&
                       all_techs_world->native_tech_states[1][101].status == 3 &&
                       tower->f42 != 0 && archer->f42 != 0 && other->f42 == 0);
                assert(ps2_live_world_list_commands_page(all_techs_world, 0, NULL, 0,
                                                          &feudal_count) == 0);
                assert(feudal_count > dark_count &&
                       command_index(all_techs_world, PS2_LIVE_CMD_BUILD, 79) >= 0 &&
                       command_index(all_techs_world, PS2_LIVE_CMD_BUILD, 87) == -1);
                for (int16_t age = 102; age <= 103; ++age) {
                    uint8_t before[PS2_OBJECT_MASTER_LIMIT] = {0};
                    int unlocked_buildings = 0, unlocked_units = 0;
                    for (int id = 0; id < PS2_OBJECT_MASTER_LIMIT; ++id)
                        if (all_techs_world->players[1].master[id] != NULL)
                            before[id] = all_techs_world->players[1].master[id]->f42;
                    assert(ps2_func_2D34A0(&all_techs_world->native_tech_views[1], age) == 1 &&
                           all_techs_world->native_tech_states[1][age].status == 3);
                    for (int id = 0; id < PS2_OBJECT_MASTER_LIMIT; ++id) {
                        const ps2_object_master_t *m = all_techs_world->players[1].master[id];
                        if (m == NULL || before[id] != 0 || m->f42 == 0)
                            continue;
                        unlocked_buildings += m->type == GENIE_UNIT_BUILDING;
                        unlocked_units += m->type == GENIE_UNIT_CREATABLE;
                    }
                    assert(unlocked_buildings > 0 && other->f42 == 0 &&
                           (age != 102 || unlocked_units > 0));
                    printf("native age %d: %d buildings and %d units newly available to player1 only\n",
                           age, unlocked_buildings, unlocked_units);
                }
                puts("native Feudal Age: private Tower/Archer unlock, Tower menu appears; Archery Range still needs its prerequisites OK");
            }
            ps2_live_world_release(all_techs_world);
            all_techs_world = ps2_live_world_create(s, argv[2]);
            assert(all_techs_world != NULL);
            check_command_pages(all_techs_world, argv[1]);
            check_command_research(all_techs_world, argv[1]);
            ps2_live_world_release(all_techs_world);
        }
        if(m == 0 || m == 2)
            check_forest_population(s, terrain_data);
        ps2_campaign_session_release(s);
    }

    {
        ps2_rms_config_t cfg = {
            .map_index = 6, .map_size = 144, .player_count = 4,
            .player_civ = 1, .ai_civ = 2, .ai_civ_extra = {3, 4},
            .game_mode = PS2_RMS_MODE_RANDOM_MAP, .seed = 0xF0E7u
        };
        ps2_campaign_session_t *s = ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
        assert(s != NULL && s->world != NULL);
        for(int p = 1; p <= 4; ++p) {
            const ps2_scn_player_t *sp = &s->world->player[p];
            int walls = 0;
            for(int u = 0; u < sp->unit_count; ++u) {
                if(sp->units[u].type != 117)
                    continue;
                for(int v = 0; v < u; ++v)
                    assert(sp->units[v].type != 117 ||
                           (int)sp->units[v].x != (int)sp->units[u].x ||
                           (int)sp->units[v].y != (int)sp->units[u].y);
                ++walls;
            }
            assert(walls > 40 && walls < 200);
        }
        ps2_live_world_t *fortress = ps2_live_world_create(s, argv[2]);
        assert(fortress != NULL);
        for(int t = 0; t < 200; ++t)
            assert(ps2_live_world_tick(fortress, 50) == 1);
        ps2_live_world_release(fortress);
        ps2_campaign_session_release(s);
        puts("RMS Fortress: one bounded wall ring per player, live world starts OK");
    }

    for(int players = 3; players <= 4; ++players) {
      for(int mode = PS2_RMS_MODE_RANDOM_MAP; mode <= PS2_RMS_MODE_DEATHMATCH; ++mode) {
        ps2_rms_config_t cfg = {
            .map_index = 0, .map_size = players == 3 ? 120 : 144, .player_count = players,
            .player_civ = 1, .ai_civ = 2, .ai_civ_extra = {3, 4},
            .game_mode = mode, .seed = 0xA144u
        };
        ps2_campaign_session_t *s =
            ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
        assert(s != NULL && s->world != NULL);
        assert(s->world->map.width == cfg.map_size && s->world->player_count == players + 1);
        if(players == 4 && mode == PS2_RMS_MODE_RANDOM_MAP) {
            uint32_t ai_size = table[4].size;
            table[4].size = 0;
            assert(ps2_live_world_create(s, argv[2]) == NULL &&
                   strstr(ps2_live_world_last_error(), "AI archive") != NULL);
            table[4].size = ai_size;
            uint32_t ai_sector = table[4].start_sector;
            table[4].start_sector = table[168].start_sector;
            assert(ps2_live_world_create(s, argv[2]) == NULL &&
                   strstr(ps2_live_world_last_error(), "AI initialization failed for player 2") != NULL);
            table[4].start_sector = ai_sector;
            ps2_scn_unit_t *unit = &s->world->player[4].units[0];
            int16_t master = unit->type;
            unit->type = -1;
            assert(ps2_live_world_create(s, argv[2]) == NULL);
            unit->type = master;
        }
        ps2_live_world_t *multi = ps2_live_world_create(s, argv[2]);
        assert(multi != NULL && multi->registry.player_count == (size_t)players + 1 &&
               multi->ai_players[1] == NULL);
        ps2_object_t *centers[5] = {0};
        int villagers[5] = {0};
        int births[5] = {0};
        for(int p = 1; p <= players; ++p) {
            assert(s->world->scenario.f1970[p - 1] == p);
            centers[p] = research_town_center(multi, p);
            assert(centers[p] != NULL && centers[p]->owner == &multi->players[p]);
            if(p == 1)
                continue;
            assert(multi->ai_players[p] != NULL &&
                   multi->ai_players[p]->player_index == p &&
                   strcmp(multi->ai_players[p]->script_name, "randomgame") == 0);
            if(p > 2)
                assert(multi->ai_players[p]->rules != multi->ai_players[p - 1]->rules &&
                       multi->native_tech_states[p] != multi->native_tech_states[p - 1]);
            for(int i = 0; i < multi->players[p].objects.count; ++i) {
                const ps2_object_t *o = multi->players[p].objects.items[i];
                villagers[p] += o->master->id == 83 || o->master->id == 293;
            }
            multi->players[p].resources[0] += 50.0f;
            assert(ps2_live_world_train_unit_for(multi, p, centers[p], 83) == 1);
        }
        for(int t = 0; t < 1200; ++t) {
            assert(ps2_live_world_tick(multi, 50) == 1);
            assert(multi->outcome == 0 && !multi->game_over);
            for(int p = 2; p <= players; ++p) {
                if(births[p])
                    continue;
                for(int i = 0; i < multi->players[p].objects.count; ++i) {
                    const ps2_object_t *o = multi->players[p].objects.items[i];
                    if(o->master->id != 83 && o->master->id != 293)
                        continue;
                    int initial = 0;
                    const ps2_scn_player_t *sp = &s->world->player[p];
                    for(int u = 0; u < sp->unit_count; ++u)
                        initial |= ps2_live_world_find_scn_id(multi, sp->units[u].id) == o;
                    births[p] |= !initial;
                }
            }
        }
        for(int p = 2; p <= players; ++p) {
            int born = 0, executed = 0;
            for(int i = 0; i < multi->players[p].objects.count; ++i) {
                const ps2_object_t *o = multi->players[p].objects.items[i];
                born += o->master->id == 83 || o->master->id == 293;
            }
            for(int r = 0; r < multi->ai_players[p]->rule_count; ++r)
                executed += multi->ai_players[p]->rules[r].disabled != 0;
            fprintf(stderr, "RMS players=%d mode=%d player=%d villagers=%d->%d queue=%d executed=%d world=%u\n",
                    players, mode, p, villagers[p], born, centers[p]->f157,
                    executed, multi->world_time_ms);
            assert(births[p] && executed > 0);
        }
        for(int p = 2; p < players; ++p) {
            ps2_live_world_set_player_status(multi, p, 2);
            ps2_live_world_update_status(multi, 1000);
            assert(multi->outcome == 0 && !multi->game_over);
        }
        ps2_live_world_set_player_status(multi, players, 2);
        ps2_live_world_update_status(multi, 1000);
        assert(multi->outcome == 1 && multi->game_over);
        ps2_score_summary_t summary;
        ps2_live_world_score_summary(multi, &summary);
        assert(summary.valid && summary.player_count == players + 1);
        printf("RMS %d players mode %d: independent AI, simultaneous births, 60s live and last-enemy conquest OK\n",
               players, mode);
        ps2_live_world_release(multi);
        ps2_campaign_session_release(s);
      }
    }

    check_regicide(los, argv[2]);
    check_victories(los, argv[2]);

    /* A computer finishes its first research after about 14 minutes; that path
     * asks for the difficulty and used to end the game without a selector. */
    {
        ps2_rms_config_t long_cfg = {
            .map_index = 0, .map_size = 72, .player_count = 2,
            .player_civ = 1, .ai_civ = 13, .difficulty = 3, .population = 75,
            .seed = 0xCAFEBABEu
        };
        ps2_campaign_session_t *s =
            ps2_rms_generate_session(&long_cfg, los, msg, sizeof msg);
        assert(s != NULL);
        ps2_live_world_t *game = ps2_live_world_create(s, argv[2]);
        assert(game != NULL && game->players[2].resource_f00 == 1);
        for(int i = 0; i < 12000; ++i)
            assert(ps2_live_world_tick(game, 100) >= 0);
        ps2_live_world_release(game);
        ps2_campaign_session_release(s);
        puts("RMS 20 minutes against a researching computer OK");
    }

    /* Boot Arabia into full live world with AI running randomgame + host render. */
    ps2_rms_config_t cfg = {
        .map_index = 0, .map_size = 96, .player_count = 2,
        .player_civ = 1, .ai_civ = 13, .game_mode = PS2_RMS_MODE_RANDOM_MAP,
        .seed = 0xCAFEBABEu
    };
    ps2_campaign_session_t *arabia = ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
    assert(arabia != NULL);
    check_ai_mining(arabia, argv[2]);
    ps2_live_world_t *w = ps2_live_world_create(arabia, argv[2]);
    assert(w != NULL && w->ai_players[2] != NULL);
    {
        size_t restricted = 0;
        for(int i = 0; i < w->native_tech_count; ++i)
            if(w->native_tech_states[1][i].status == -1)
                ++restricted;
        assert(restricted > 0 && !arabia->all_techs);
    }
    check_elevation_seams(w, argv[1]);
    assert(strcmp(w->ai_players[2]->script_name, "randomgame") == 0);
    uint32_t tree_headings = 0;
    for(int i = 0; i < w->registry.count; ++i) {
        const ps2_object_t *object = w->registry.objects[i];
        if(object != NULL && object->master != NULL &&
           object->master->id == 411 && object->graphic != NULL) {
            assert(object->heading < object->graphic->angles && object->heading < 32);
            tree_headings |= 1u << object->heading;
        }
    }
    assert(tree_headings != 0 && (tree_headings & (tree_headings - 1u)) != 0);
    ps2_object_t *town_center = NULL;
    for (int i = 0; i < w->registry.count; ++i) {
        ps2_object_t *o = w->registry.objects[i];
        if (o != NULL && o->owner != NULL && o->owner->number == 1 &&
            o->master != NULL && o->master->id == 109) {
            town_center = o;
            break;
        }
    }
    assert(town_center != NULL && town_center->state == 2);
    for(int t = 0; t < 200; ++t)
        assert(ps2_live_world_tick(w, 50) >= 0);

    uint16_t *fb = calloc(640u * 448u, sizeof(uint16_t));
    uint16_t *fb_without_building = calloc(640u * 448u, sizeof(uint16_t));
    assert(fb != NULL && fb_without_building != NULL);
    float cam_x = arabia->world->player[1].view_x;
    float cam_y = arabia->world->player[1].view_y;
    unsigned tc_px = rendered_object_pixels(w, argv[1], cam_x, cam_y,
                                            town_center, fb,
                                            fb_without_building);
    /* The N4 overlay stage alone draws ~2.6k px; the full composite ~15k. */
    assert(tc_px > 8000u);
    ps2_object_t *house = ps2_live_world_spawn_unit(
        w, 1, 70, town_center->x + 2.0f, town_center->y - 2.0f, 0.0f, 2);
    assert(house != NULL);
    assert(rendered_object_pixels(w, argv[1], cam_x, cam_y, house, fb,
                                  fb_without_building) > 200u);
    ps2_object_t *tree = ps2_live_world_spawn_unit(
        w, 0, 411, town_center->x - 2.0f, town_center->y + 3.0f, 0.0f, 2);
    uint64_t first_variant = 0, last_variant = 0;
    assert(tree != NULL && tree->graphic != NULL && tree->graphic->angles > 1);
    tree->heading = 0;
    assert(rendered_object_pixels(w, argv[1], cam_x, cam_y, tree, fb,
                                  fb_without_building) > 200u);
    for(size_t i = 0; i < 640u * 448u; ++i)
        first_variant = first_variant * 131u + fb[i];
    tree->heading = (uint8_t)(tree->graphic->angles - 1u);
    assert(rendered_object_pixels(w, argv[1], cam_x, cam_y, tree, fb,
                                  fb_without_building) > 200u);
    for(size_t i = 0; i < 640u * 448u; ++i)
        last_variant = last_variant * 131u + fb[i];
    assert(first_variant != last_variant);
    free(fb);
    free(fb_without_building);

    {
        /* 263A30/202770: live gaia type10 resources use the 4000-entry flag1
         * list; type25 pool slots carry the class 1C48C0 dispatches on. */
        const ps2_object_player_t *gaia = &w->players[0];
        assert(gaia->objects.capacity == 1000 && gaia->flag1_objects.capacity == 4000 &&
               gaia->flag4_objects.capacity == 10 && w->players[1].objects.capacity == 800 &&
               w->players[1].flag1_objects.capacity == 10 &&
               w->players[1].flag4_objects.capacity == 200);
        assert(gaia->flag1_objects.count > 0);
        for(int16_t i = 0; i < gaia->flag1_objects.count; ++i) {
            const ps2_object_t *o = gaia->flag1_objects.items[i];
            assert(o != NULL && (o->flags & 1u) && o->player_index == i);
        }
        for(int16_t i = 0; i < gaia->objects.count; ++i) {
            const ps2_object_t *o = gaia->objects.items[i];
            assert(o != NULL && !(o->flags & 1u) && o->player_index == i);
        }
        assert(w->object_pool.type25[0].vtable == &w->unit_vtable &&
               w->object_pool.type25[PS2_POOL_TYPE25_COUNT - 1].vtable == &w->unit_vtable);
    }

    {
        /* An AI-owned birth reaches player168 2E1930 -> 2A6070; its STOP
         * command runs within the tick, the world keeps updating and the
         * unit is born. */
        ps2_object_t *ai_center = research_town_center(w, 2);
        int ai_units = 0, born = 0;
        assert(ai_center != NULL);
        for(int i = 0; i < w->registry.count; ++i) {
            const ps2_object_t *o = w->registry.objects[i];
            ai_units += o != NULL && o->owner == &w->players[2] && o->master != NULL &&
                        (o->master->id == 83 || o->master->id == 293);
        }
        /* The live AI keeps queueing villagers, so wait for a birth rather
         * than an empty queue; the extra headroom keeps housing out of it. */
        w->players[2].resources[0] += 50.0f;
        w->players[2].resources[4] += 1.0f;
        assert(ps2_live_world_train_unit_for(w, 2, ai_center, 83) == 1 &&
               ai_center->f157 >= 1);
        for(int t = 0; t < 1200 && born <= ai_units; ++t) {
            assert(ps2_live_world_tick(w, 50) >= 0);
            born = 0;
            for(int i = 0; i < w->registry.count; ++i) {
                const ps2_object_t *o = w->registry.objects[i];
                born += o != NULL && o->owner == &w->players[2] && o->master != NULL &&
                        (o->master->id == 83 || o->master->id == 293);
            }
        }
        assert(born > ai_units && w->ai_stop_count == 0);
    }

    {
        /* AI players queue research through the same 26FC20 path. */
        ps2_object_t *ai_center = research_town_center(w, 2);
        ps2_object_player_t *ai = &w->players[2];
        /* 2CCF20 with 26EC90: a computer's town center that trains refuses
         * research, so let it empty with nothing left to pay for more. */
        ai->resources[0] += 1000.0f;
        ai->resources[2] += 1000.0f;
        ai->resources[3] += 1000.0f;
        ai->resources[4] += 1.0f;
        assert(ps2_live_world_train_unit_for(w, 2, ai_center, 83) == 1);
        w->native_tech_states[2][101].status = 1;
        assert(ps2_live_world_research_tech_for(w, 2, ai_center, 101) == 0 &&
               ai_center->f12C->head == NULL && w->native_tech_states[2][101].status == 1);
        for(int i = 0; i < 4000 && ai_center->f157 != 0; ++i) {
            ai->resources[0] = ai->resources[3] = 0.0f;
            assert(ps2_live_world_tick(w, 50) >= 0);
        }
        assert(ai_center->f157 == 0);
        for(int r = 0; r < 4; ++r)
            ai->resources[r] += 1000.0f;
        /* Feudal Age is enabled once its two Dark Age building prerequisites
         * exist; mark it available directly. */
        w->native_tech_states[2][101].status = 1;
        assert(w->ai_players[2] != NULL &&
               ps2_live_world_research_tech_for(w, 2, ai_center, 101) == 1);
        /* The same order again must not restart it. */
        assert(ps2_live_world_research_tech_for(w, 2, ai_center, 101) == 0 &&
               w->native_tech_states[2][101].status == 2);
    }

    ps2_live_world_release(w);
    ps2_campaign_session_release(arabia);
    free(terrain_data);
    free(los);
    ps2_campaign_runtime_shutdown();
    fclose(g_data);
    ps2_ui_unload();
    printf("ps2_rms: OK (14/14 PS2 .rms maps, 3/4-player live modes, Arabia + randomgame)\n");
    return 0;
}
