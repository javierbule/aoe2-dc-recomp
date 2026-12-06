#include "ps2_live_ai_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 28, SCRIPT_SIZE = 44, BASE_RUNTIME_SIZE = 856,
       RUNTIME_SIZE = BASE_RUNTIME_SIZE + 40, CRC_SIZE = 4, VERSION = 2 };

static void put_u16(uint8_t *p, uint16_t n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}

static uint16_t get_u16(const uint8_t *p) {
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static void put_u32(uint8_t *p, uint32_t n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
    p[2] = (uint8_t)(n >> 16);
    p[3] = (uint8_t)(n >> 24);
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t get_i32(const uint8_t *p) {
    uint32_t bits = get_u32(p);
    int32_t value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static int valid_world(const ps2_live_world_t *w, size_t *players) {
    if(w == NULL || w->session == NULL || w->session->world == NULL ||
       w->session->campaign_resource < 0 || w->session->scenario_index < 0 ||
       w->map_copy.tiles == NULL || w->map_copy.width <= 0 ||
       w->map_copy.height <= 0 || w->map_copy.width > 200 ||
       w->map_copy.height > 200 ||
       w->map_copy.width != w->session->world->map.width ||
       w->map_copy.height != w->session->world->map.height ||
       w->registry.player_count == 0 ||
       w->registry.player_count > PS2_SCN_MAX_PLAYERS ||
       w->registry.player_count != (size_t)w->session->world->player_count)
        return 0;
    *players = w->registry.player_count;
    for(size_t p = 0; p < *players; ++p) {
        const ps2_ai_player_t *ai = w->ai_players[p];
        if(ai == NULL)
            continue;
        if(ai->player_index != (int)p || ai->rule_count < 0 ||
           ai->node_count < 0 || ai->action_count < 0 ||
           ai->rule_count > UINT16_MAX || ai->node_count > UINT16_MAX ||
           ai->action_count > UINT16_MAX ||
           (ai->rule_count > 0 && ai->rules == NULL) ||
           (ai->node_count > 0 && ai->nodes == NULL) ||
           (ai->action_count > 0 && ai->actions == NULL) ||
           memchr(ai->script_name, '\0', sizeof ai->script_name) == NULL ||
           ai->econ_accum_ms >= 2000u)
            return 0;
        for(int i = 0; i < ai->rule_count; ++i) {
            const ps2_ai_rule_t *rule = &ai->rules[i];
            if(rule->node_root >= ai->node_count ||
               rule->action_start > ai->action_count ||
               rule->action_count > ai->action_count - rule->action_start ||
               rule->disabled > 1)
                return 0;
        }
        for(int i = 0; i < 16; ++i)
            if(ai->timer_enabled[i] > 1)
                return 0;
        for(int i = 0; i < 10; ++i)
            if(ai->native_production_buildings[i] < INT16_MIN ||
               ai->native_production_buildings[i] > INT16_MAX)
                return 0;
    }
    return 1;
}

static size_t ai_size(const ps2_ai_player_t *ai, size_t runtime_size) {
    return SCRIPT_SIZE + (size_t)ai->rule_count * 7 +
           (size_t)ai->node_count * 12 + (size_t)ai->action_count * 8 +
           runtime_size;
}

int ps2_live_ai_save(const ps2_live_world_t *w,
                     uint8_t **data, size_t *size) {
    size_t players, bytes;
    uint8_t *out, *cursor;
    if(data == NULL || size == NULL || !valid_world(w, &players))
        goto failed;
    bytes = HEADER_SIZE + players + CRC_SIZE;
    for(size_t p = 0; p < players; ++p)
        if(w->ai_players[p] != NULL)
            bytes += ai_size(w->ai_players[p], RUNTIME_SIZE);
    out = calloc(bytes, 1);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2AI", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)w->session->campaign_resource);
    put_u32(out + 12, (uint32_t)w->session->scenario_index);
    put_u32(out + 16, (uint32_t)w->map_copy.width);
    put_u32(out + 20, (uint32_t)w->map_copy.height);
    put_u32(out + 24, (uint32_t)players);
    cursor = out + HEADER_SIZE;
    for(size_t p = 0; p < players; ++p) {
        const ps2_ai_player_t *ai = w->ai_players[p];
        *cursor++ = ai != NULL;
        if(ai == NULL)
            continue;
        memcpy(cursor, ai->script_name, sizeof ai->script_name);
        put_u32(cursor + 32, (uint32_t)ai->rule_count);
        put_u32(cursor + 36, (uint32_t)ai->node_count);
        put_u32(cursor + 40, (uint32_t)ai->action_count);
        cursor += SCRIPT_SIZE;
        for(int i = 0; i < ai->rule_count; ++i, cursor += 7) {
            const ps2_ai_rule_t *rule = &ai->rules[i];
            put_u16(cursor, rule->node_root);
            put_u16(cursor + 2, rule->action_start);
            put_u16(cursor + 4, rule->action_count);
            cursor[6] = rule->disabled;
        }
        for(int i = 0; i < ai->node_count; ++i, cursor += 12) {
            const ps2_ai_node_t *node = &ai->nodes[i];
            cursor[0] = node->op;
            cursor[1] = node->cmp;
            put_u16(cursor + 2, node->a);
            put_u32(cursor + 4, (uint32_t)node->b);
            put_u32(cursor + 8, (uint32_t)node->c);
        }
        for(int i = 0; i < ai->action_count; ++i, cursor += 8) {
            const ps2_ai_action_t *action = &ai->actions[i];
            cursor[0] = action->kind;
            put_u16(cursor + 2, (uint16_t)action->arg0);
            put_u32(cursor + 4, (uint32_t)action->arg1);
        }
        for(int i = 0; i < 64; ++i, cursor += 4)
            put_u32(cursor, (uint32_t)ai->goals[i]);
        for(int i = 0; i < 128; ++i, cursor += 4)
            put_u32(cursor, (uint32_t)ai->sn[i]);
        memcpy(cursor, ai->timer_enabled, 16);
        cursor += 16;
        for(int i = 0; i < 16; ++i, cursor += 4)
            put_u32(cursor, ai->timer_trigger_ms[i]);
        put_u32(cursor, (uint32_t)ai->last_rand);
        put_u32(cursor + 4, ai->econ_accum_ms);
        cursor += 8;
        for(int i = 0; i < 10; ++i, cursor += 4)
            put_u32(cursor, (uint32_t)ai->native_production_buildings[i]);
    }
    put_u32(cursor, ps2_save_crc32(out, bytes - CRC_SIZE));
    *data = out;
    *size = bytes;
    return 0;
failed:
    fprintf(stderr, "ps2 live AI: cannot serialize compiled AI runtime\n");
    return -1;
}

int ps2_live_ai_restore(ps2_live_world_t *w,
                        const uint8_t *data, size_t size) {
    const uint8_t *cursor, *end, *runtime[PS2_SCN_MAX_PLAYERS] = {0};
    const uint8_t *disabled[PS2_SCN_MAX_PLAYERS] = {0};
    size_t players, runtime_size;
    uint32_t version;
    if(data == NULL || !valid_world(w, &players) ||
       size < HEADER_SIZE + players + CRC_SIZE ||
       memcmp(data, "A2AI", 4) != 0 ||
       ((version = get_u32(data + 4)) != 1 && version != VERSION) ||
       get_u32(data + 8) != (uint32_t)w->session->campaign_resource ||
       get_u32(data + 12) != (uint32_t)w->session->scenario_index ||
       get_u32(data + 16) != (uint32_t)w->map_copy.width ||
       get_u32(data + 20) != (uint32_t)w->map_copy.height ||
       get_u32(data + 24) != players ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    runtime_size = version == 1 ? BASE_RUNTIME_SIZE : RUNTIME_SIZE;
    cursor = data + HEADER_SIZE;
    end = data + size - CRC_SIZE;
    for(size_t p = 0; p < players; ++p) {
        const ps2_ai_player_t *ai = w->ai_players[p];
        if(cursor >= end || *cursor++ != (ai != NULL))
            goto failed;
        if(ai == NULL)
            continue;
        if((size_t)(end - cursor) < ai_size(ai, runtime_size) ||
           memcmp(cursor, ai->script_name, sizeof ai->script_name) != 0 ||
           get_u32(cursor + 32) != (uint32_t)ai->rule_count ||
           get_u32(cursor + 36) != (uint32_t)ai->node_count ||
           get_u32(cursor + 40) != (uint32_t)ai->action_count)
            goto failed;
        cursor += SCRIPT_SIZE;
        disabled[p] = cursor;
        for(int i = 0; i < ai->rule_count; ++i, cursor += 7) {
            const ps2_ai_rule_t *rule = &ai->rules[i];
            if(get_u16(cursor) != rule->node_root ||
               get_u16(cursor + 2) != rule->action_start ||
               get_u16(cursor + 4) != rule->action_count || cursor[6] > 1)
                goto failed;
        }
        for(int i = 0; i < ai->node_count; ++i, cursor += 12) {
            const ps2_ai_node_t *node = &ai->nodes[i];
            if(cursor[0] != node->op || cursor[1] != node->cmp ||
               get_u16(cursor + 2) != node->a ||
               get_i32(cursor + 4) != node->b ||
               get_i32(cursor + 8) != node->c)
                goto failed;
        }
        for(int i = 0; i < ai->action_count; ++i, cursor += 8) {
            const ps2_ai_action_t *action = &ai->actions[i];
            if(cursor[0] != action->kind || cursor[1] != 0 ||
               get_u16(cursor + 2) != (uint16_t)action->arg0 ||
               get_i32(cursor + 4) != action->arg1)
                goto failed;
        }
        runtime[p] = cursor;
        cursor += runtime_size;
        if(get_u32(runtime[p] + 852) >= 2000u)
            goto failed;
        for(int i = 0; i < 16; ++i)
            if(runtime[p][768 + i] > 1)
                goto failed;
        if(version == VERSION)
            for(int i = 0; i < 10; ++i) {
                int32_t id = get_i32(runtime[p] + BASE_RUNTIME_SIZE + i * 4);
                if(id < INT16_MIN || id > INT16_MAX)
                    goto failed;
            }
    }
    if(cursor != end)
        goto failed;
    for(size_t p = 0; p < players; ++p) {
        ps2_ai_player_t *ai = w->ai_players[p];
        const uint8_t *state = runtime[p];
        if(ai == NULL)
            continue;
        for(int i = 0; i < ai->rule_count; ++i)
            ai->rules[i].disabled = disabled[p][i * 7 + 6];
        for(int i = 0; i < 64; ++i)
            ai->goals[i] = get_i32(state + i * 4);
        for(int i = 0; i < 128; ++i)
            ai->sn[i] = get_i32(state + 256 + i * 4);
        memcpy(ai->timer_enabled, state + 768, 16);
        for(int i = 0; i < 16; ++i)
            ai->timer_trigger_ms[i] = get_u32(state + 784 + i * 4);
        ai->last_rand = get_i32(state + 848);
        ai->econ_accum_ms = get_u32(state + 852);
        for(int i = 0; i < 10; ++i)
            ai->native_production_buildings[i] = version == 1 ? -1 :
                get_i32(state + BASE_RUNTIME_SIZE + i * 4);
    }
    return 0;
failed:
    fprintf(stderr, "ps2 live AI: invalid or incompatible AI save\n");
    return -1;
}
