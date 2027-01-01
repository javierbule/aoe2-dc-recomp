/* Two consoles in lockstep: two processes play the same game with the same
 * orders at the same ticks and nothing else in common, and what decides the
 * game must stay the same (the original compares sums of it each 40 turns,
 * 18E600). A difference is looked for tick by tick and its first values shown. */
#include "ps2_live_test_game.h"
#include "dc_live_play.h"
#include <unistd.h>
#include "ps2_net_test_world.h"

/* What the second side does differently. */
enum { SAME = 0, HEAP = 1, VIEW = 2, ACTIVE = 4, PLANTED = 8, CAMERA = 16, SELECT = 32 };

/* The orders of a player, through the bytes that travel. */
static int given[PS2_NET_WORLD_KINDS], done[PS2_NET_WORLD_KINDS];
static void give_order(ps2_live_world_t *w, int p) {
    ps2_net_order_t order, read;
    uint8_t data[PS2_NET_ORDER_MAX];
    int size, rc;
    make_order(w, p, &order);
    size = ps2_net_order_write(&order, data, sizeof data);
    assert(size > 0 && ps2_net_order_read(&read, data, (size_t)size) == size);
    rc = ps2_net_order_run(w, &read, NULL);
    if(rc < 0)
        fprintf(stderr, "order %d failed: %s\n", order.kind, ps2_live_world_last_error());
    assert(rc >= 0);
    ++given[order.kind];
    done[order.kind] += rc > 0;
    now.orders += rc > 0;
}

static ps2_live_world_t *open_random(int seed, int local, ps2_campaign_session_t **session) {
    ps2_rms_config_t map = {.map_index = seed % 8, .map_size = 96, .player_count = 4,
                            .player_civ = 1, .ai_civ = 13, .ai_civ_extra = {3, 8}, .difficulty = 1,
                            .population = 75, .resources = 3, .rules = PS2_RULES_CURRENT,
                            .player_color = {0, 1, 2, 3}, /* the same one would share a side */
                            .people = 1 << 1 | 1 << 2, .seed = (uint32_t)seed,
                            .game_mode = seed % 4 == 0 ? PS2_RMS_MODE_REGICIDE : 0}; /* spies */
    char message[256] = "";
    ps2_live_world_t *w;
    *session = ps2_rms_generate_session(&map, los_tables, message, sizeof message);
    if(*session == NULL) {
        fprintf(stderr, "map: %s\n", message);
        exit(3);
    }
    (*session)->local_player = (uint8_t)local;
    w = ps2_live_world_create_consuming(*session, elf_path);
    assert(w != NULL);
    assert(w->ai_players[1] == NULL && w->ai_players[2] == NULL && w->ai_players[3] != NULL);
    assert(w->players[2].resource_f00 == 0 && w->players[3].resource_f00 == 1);
    assert(w->active_player == local && w->registry.current_player == local);
    furnish(w);
    return w;
}

static ps2_live_world_t *open_mission(int campaign, int number, ps2_campaign_session_t **session) {
    static ps2_campaign_record_t record;
    ps2_campaign_info_t info;
    char error[256] = "";
    ps2_live_world_t *w;
    assert(ps2_func_188C20(&info, campaign) == 1);
    ps2_func_342820(&record);
    ps2_func_342900(&record, &info);
    record.unlocked = info.count - 1;
    memset(record.status, 1, sizeof record.status);
    *session = ps2_campaign_session_load(&record, number, los_tables, error, sizeof error);
    assert(*session != NULL);
    (*session)->rules = PS2_RULES_CURRENT;
    w = ps2_live_world_create_consuming(*session, elf_path);
    assert(w != NULL);
    return w;
}

/* Everything a screen does with the world: camera, clock, selection, sound,
 * marks on the ground, buttons and drawing. */
static uint32_t noise = 99991;
static int real_clock(void *context, int32_t *timestamp) {
    (void)context;
    *timestamp = (int32_t)(noise >> 4);
    return 0;
}

static void use_screen(ps2_live_world_t *w, int t, const char *data, int variant) {
    static uint16_t screen[640 * 480];
    const ps2_object_list_t *own = &w->players[w->active_player].objects;
    ps2_live_cmd_t commands[32];
    float x, y;
    noise = noise * 1103515245u + 12345u;
    x = (float)((noise >> 8) % (uint32_t)w->map_copy.width);
    y = (float)((noise >> 16) % (uint32_t)w->map_copy.height);
    w->panel_time_ms += 7 + (noise >> 16) % 90;
    w->sound_view.disabled = 1;
    w->effect_emission_view.clock = real_clock;
    if((variant & CAMERA) && t % 25 == 0)
        ps2_live_world_set_camera(w, x, y, 448, 1.0f);
    if(!(variant & (VIEW | SELECT)))
        return;
    if(t % 60 == 0 && own->count > 0) {
        ps2_object_t *o = own->items[(noise >> 12) % (uint32_t)own->count];
        if((variant & SELECT) && o != NULL && o->state == 2)
            ps2_live_world_select(w, o, (int)(noise >> 20 & 1));
        (void)ps2_live_world_pick(w, x, y, 2.0f);
        (void)ps2_live_world_list_commands(w, commands, 32);
        ps2_live_world_blink(w, o, 2);
    }
    if(t % 90 == 0)
        assert(ps2_live_world_emit_command_marker(w, 0xB91, 0, -1, x, y, 1) >= 0);
    assert(ps2_live_world_update_gather_flag(w) >= 0);
    if(t % 600 == 0)
        assert(dc_live_play_render_host(w, data, x, y, screen, 640, 480, 640) >= 0);
}

/* DATA ELF side CAMPAIGN NUMBER VARIANT TICKS FROM EVERY [DUMP] : sends the records. */
static int side(int argc, char **argv) {
    const int campaign = atoi(argv[4]), number = atoi(argv[5]), variant = atoi(argv[6]);
    const int count = atoi(argv[7]), from = atoi(argv[8]), every = atoi(argv[9]);
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    void *holes[4096] = {0};
    if(variant & HEAP)
        for(int i = 0; i < 4096; ++i) {
            holes[i] = malloc(16 + (size_t)(i * 7919 % 3000));
            memset(holes[i], 0xA5, 16 + (size_t)(i * 7919 % 3000));
        }
    if(variant & HEAP)
        for(int i = 0; i < 4096; i += 1 + i % 3) {
            free(holes[i]);
            holes[i] = NULL;
        }
    order_state = 0x9E3779B9u ^ (uint32_t)(number * 131 + campaign);
    ps2_func_119858((uint32_t)number + 1);
    w = campaign < 0 ? open_random(number, variant & ACTIVE ? 2 : 1, &session) : open_mission(campaign, number, &session);
    for(int t = 1; t <= count; ++t) {
        if(t % 40 == 0)
            for(int p = 1; p <= (campaign < 0 ? 2 : 1); ++p)
                give_order(w, p);
        if(variant & (VIEW | CAMERA | SELECT))
            use_screen(w, t, argv[1], variant);
        if((variant & PLANTED) && t == 777)
            ps2_func_1AAB30();
        if(ps2_live_world_tick(w, 50) < 0) {
            fprintf(stderr, "tick %d: %s\n", t, ps2_live_world_last_error());
            return 4;
        }
        if(t < from || (t % every != 0 && t != count))
            continue;
        now.tick = t;
        if(argc > 10 && t == count)
            dump = fopen(argv[10], "w");
        observe(w);
        if(fwrite(&now, sizeof now, 1, stdout) != 1)
            return 5;
        fflush(stdout);
    }
    if(dump != NULL)
        fclose(dump);
    if(argc > 11)
        for(int k = 1; k < PS2_NET_WORLD_KINDS; ++k)
            fprintf(stderr, "kind %2d: %d of %d\n", k, done[k], given[k]);
    stop(w, session);
    for(int i = 0; i < 4096; ++i)
        free(holes[i]);
    return 0;
}

static FILE *run_side(char **argv, int campaign, int number, int variant, int count, int from,
                      int every, const char *file) {
    char line[2048];
    FILE *f;
    snprintf(line, sizeof line, "'%s' '%s' '%s' side %d %d %d %d %d %d %s", argv[0], argv[1],
             argv[2], campaign, number, variant, count, from, every, file);
    f = popen(line, "r");
    assert(f != NULL);
    return f;
}

/* The first tick where they differ, 0 if none; last keeps the record there. */
static int compare(char **argv, int campaign, int number, int variant, int count, int from,
                   int every, const char *file_a, const char *file_b, record_t last[2]) {
    FILE *a = run_side(argv, campaign, number, SAME, count, from, every, file_a);
    FILE *b = run_side(argv, campaign, number, variant, count, from, every, file_b);
    int first = 0, seen = 0, ends[2];
    while(first == 0) {
        record_t one, two;
        const size_t got = fread(&one, sizeof one, 1, a), also = fread(&two, sizeof two, 1, b);
        if(got != also)
            first = seen + 1;
        if(got == 0 || also == 0)
            break;
        assert(one.tick == two.tick);
        last[0] = one;
        last[1] = two;
        seen = one.tick;
        if(memcmp(one.sum, two.sum, sizeof one.sum) != 0)
            first = one.tick;
    }
    ends[0] = pclose(a);
    ends[1] = pclose(b);
    if(first == 0 && (ends[0] != 0 || ends[1] != 0 || seen != count)) {
        printf("  the game stopped at %d (%d, %d)\n", seen, ends[0], ends[1]);
        return -1;
    }
    return first;
}

static int play(char **argv, int campaign, int number, int variant, int count) {
    enum { EVERY = 20 };
    record_t last[2] = {{0}, {0}};
    char a[64], b[64];
    int first = compare(argv, campaign, number, variant, count, 1, EVERY, "", "", last);
    printf("%s %d.%d variant %d: %d ticks, %d objects, %d orders, outcome %d/%d: %s", first == 0 ?
           "same" : "DIFFERENT", campaign, number, variant, last[0].tick, last[0].objects,
           last[0].orders, last[0].outcome, last[1].outcome, first == 0 ? "\n" : "");
    if(first <= 0)
        return first;
    first = compare(argv, campaign, number, variant, first, first > EVERY ? first - EVERY : 1, 1,
                    "", "", last);
    printf("first at %d:", first);
    for(int k = 0; k < KINDS; ++k)
        if(last[0].sum[k] != last[1].sum[k])
            printf(" %s", kind_names[k]);
    printf("\n");
    snprintf(a, sizeof a, "build/tests/lockstep_%d_a.txt", (int)getpid());
    snprintf(b, sizeof b, "build/tests/lockstep_%d_b.txt", (int)getpid());
    compare(argv, campaign, number, variant, first, first, 1, a, b, last);
    {
        char line[256], other[256];
        FILE *one = fopen(a, "r"), *two = fopen(b, "r");
        for(int shown = 0; one != NULL && two != NULL && shown < 12 &&
            fgets(line, sizeof line, one) != NULL && fgets(other, sizeof other, two) != NULL;)
            if(strcmp(line, other) != 0) {
                line[strcspn(line, "\n")] = 0;
                printf("    %s | %s", line, other);
                ++shown;
            }
        if(one != NULL) fclose(one);
        if(two != NULL) fclose(two);
        remove(a);
        remove(b);
    }
    return first;
}

int main(int argc, char **argv) {
    static const int variants[] = {HEAP, HEAP | VIEW | CAMERA | SELECT, HEAP | ACTIVE,
                                   HEAP | VIEW | CAMERA | SELECT | ACTIVE};
    int wrong = 0;
    (void)start; (void)ticks; (void)write_save; (void)used_groups; /* not needed here */
    if(argc > 9 && strcmp(argv[3], "side") == 0) {
        FILE *archive = open_game(3, argv);
        const int rc = side(argc, argv);
        fclose(archive);
        return rc;
    }
    setbuf(stdout, NULL);
    if(argc == 7) /* CAMPAIGN NUMBER VARIANT TICKS */
        return play(argv, atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6])) != 0;
    if(argc < 3)
        return 2;
    assert(play(argv, -1, 1, PLANTED, 1000) == 777); /* it does find one */
    for(int k = 0; k < 4; ++k)
        wrong += play(argv, -1, 1 + k, variants[k], 6000) != 0;
    /* Missions ask what is selected and on screen (conditions 11, 15 and 16):
     * only the rest of the screen may change there. */
    wrong += play(argv, 4, 1, HEAP | VIEW, 6000) != 0;
    wrong += play(argv, 3, 4, HEAP | VIEW, 6000) != 0;
    assert(wrong == 0);
    puts("ps2_live_lockstep_test passed");
    return 0;
}
