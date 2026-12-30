/* How every mission starts: the age of each player and what it forbids. */
#include <math.h>
#include "ps2_live_test_game.h"

static ps2_live_world_t *mission(int campaign, int number, int rules,
                                 ps2_campaign_session_t **session,
                                 const ps2_live_save_info_t *loading) {
    static ps2_campaign_record_t record;
    ps2_campaign_info_t info;
    char error[256] = "";
    ps2_live_world_t *w;
    assert(ps2_func_188C20(&info, campaign) == 1);
    ps2_func_342820(&record);
    ps2_func_342900(&record, &info);
    if(number >= (int)info.count)
        return NULL;
    record.unlocked = info.count - 1;
    memset(record.status, 1, sizeof record.status);
    *session = ps2_campaign_session_load(&record, number, los_tables, error, sizeof error);
    assert(*session != NULL);
    (*session)->rules = rules;
    if(loading != NULL)
        ps2_func_119858(loading->start_random);
    w = ps2_live_world_create_consuming(*session, elf_path);
    assert(w != NULL);
    return w;
}

static void save_and_load(ps2_live_world_t **w, ps2_campaign_session_t **session, int c, int m) {
    ps2_live_save_info_t info;
    uint8_t *data, *again;
    size_t size, again_size;
    write_save(*w, &data, &size);
    stop(*w, *session);
    assert(ps2_live_save_check(data, size, &info) == 0);
    *w = mission(c, m, PS2_RULES_CURRENT, session, &info);
    if(ps2_live_save_load(*w, data, size) < 0) {
        fprintf(stderr, "load %d.%d: %s\n", c, m, ps2_live_save_last_error());
        assert(0);
    }
    write_save(*w, &again, &again_size);
    assert(again_size == size && memcmp(again, data, size) == 0);
    free(data);
    free(again);
}

static int in(const int32_t *list, int count, int id) {
    for(int i = 0; i < count; ++i)
        if(list[i] == id)
            return 1;
    return 0;
}

static int check_player(const ps2_live_world_t *w, int p) {
    const ps2_scenario_t *s = &w->session->world->scenario;
    const ps2_object_player_t *pl = &w->players[p];
    const int k = p - 1;
    int forbidden = 0;
    /* 4 is the Imperial Age with all its research: the clock shows 3. */
    const int age = s->f51E4[k] < 0 ? 0 : s->f51E4[k] > 3 ? 3 : s->f51E4[k];
    assert((int)pl->resources[6] == age);
    for(int i = 0; i < s->f5230[k]; ++i) {
        const int tech = s->f5270[k][i];
        if(tech >= 0 && tech < w->native_tech_count) {
            assert(w->native_tech_states[p][tech].status == -1);
            ++forbidden;
        }
    }
    for(int id = 0; id < (int)pl->master_count; ++id) {
        const ps2_object_master_t *m = pl->master[id];
        if(m != NULL && (in(s->f5A30[k], s->f59F0[k], id) || in(s->f4CD8[k], s->f61B0[k], id))) {
            assert(m->f43 == 1 && m->f42 == 0);
            ++forbidden;
        }
    }
    if(in(s->f4CD8[k], s->f61B0[k], 0x6D))
        assert(pl->resources[48] == 1.0f);
    return forbidden;
}

/* A mission opens beside something of the player's, not on black map. */
static void check_view(ps2_live_world_t *w, const ps2_campaign_session_t *session) {
    const ps2_object_list_t *mine = &w->players[1].objects;
    float x = -1.0f, y = -1.0f, best = 1e9f;
    assert(ps2_live_world_start_view(w, &session->world->scenario, &x, &y));
    for(int i = 0; i < mine->count; ++i) {
        const float d = hypotf(mine->items[i]->x - x, mine->items[i]->y - y);
        best = d < best ? d : best;
    }
    assert(best < 9.0f);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    int missions = 0, forbidden = 0, aged = 0;
    for(int c = 0; c < 5; ++c)
        for(int m = 0; (w = mission(c, m, PS2_RULES_CURRENT, &session, NULL)) != NULL; ++m) {
            for(int p = 1; p < (int)w->registry.player_count; ++p) {
                forbidden += check_player(w, p);
                aged += w->players[p].resources[6] > 0.0f;
            }
            check_view(w, session);
            save_and_load(&w, &session, c, m); /* and it stays so in a save */
            ticks(w, 20);
            for(int p = 1; p < (int)w->registry.player_count; ++p)
                (void)check_player(w, p);
            stop(w, session);
            ++missions;
        }
    printf("%d missions, %d players past the first age, %d things forbidden\n", missions, aged,
           forbidden);
    assert(missions == 31 && aged > 60 && forbidden > 20);
    w = mission(0, 0, PS2_RULES_COUNTS, &session, NULL); /* a game saved before this */
    assert(w->players[1].resources[6] == 0.0f);
    stop(w, session);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live mission tests passed");
    return 0;
}
