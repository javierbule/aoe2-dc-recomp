#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2_ai.h"
#include "ps2_campaign.h"
#include "ps2_campaign_progress.h"
#include "ps2_live_ai_save.h"
#include "ps2_live_world.h"
#include "ps2_object.h"
#include "ps2_visibility.h"

static FILE *g_data;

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

static void write_u32_le(uint8_t *p, uint32_t value) {
    for(unsigned b = 0; b < 4; ++b)
        p[b] = (uint8_t)(value >> (8 * b));
}

static void check_native_production_cache(ps2_live_world_t *w) {
    ps2_ai_player_t *ai = w->ai_players[2];
    int32_t before[10];
    const int16_t masters[] = {87, 12, 82, 104, 45, 84, 49, 101, 109};
    ps2_object_master_t master = {.type = GENIE_UNIT_BUILDING};
    ps2_object_t building = {.master = &master};
    ps2_object_t *found = &building;
    assert(ai != NULL);
    memcpy(before, ai->native_production_buildings, sizeof before);
    for(int i = 0; i < 10; ++i)
        assert(before[i] == -1);
    assert(ps2_func_2A6890(ai, NULL, 9, &found) == 0 && found == NULL);
    for(int i = 0; i < 9; ++i) {
        master.id = masters[i];
        building.id = 1000 + i;
        assert(ps2_func_2A6840(ai, &building) == 1 &&
               ai->native_production_buildings[i + 1] == building.id &&
               ai->native_production_buildings[0] == -1);
    }
    master.id = 109;
    building.id = 1;
    assert(ps2_func_2A6840(ai, &building) == 1 &&
           ai->native_production_buildings[9] == 1);
    master.id = 621;
    building.id = -32767;
    assert(ps2_func_2A6840(ai, &building) == 1 &&
           ai->native_production_buildings[0] == -32767);
    master.id = 73;
    building.id = -1;
    assert(ps2_func_2A6840(ai, &building) == 1 &&
           ai->native_production_buildings[0] == -1);
    building.master = NULL;
    assert(ps2_func_2A6840(ai, &building) == -1 &&
           ai->native_production_buildings[9] == 1 &&
           ps2_func_2A6840(NULL, &building) == -1);
    ps2_object_t *actual = NULL;
    for(int i = 0; i < w->registry.capacity; ++i)
        if(w->registry.objects[i] != NULL &&
           w->registry.objects[i]->master->type == GENIE_UNIT_BUILDING) {
            actual = w->registry.objects[i];
            break;
        }
    assert(actual != NULL && ps2_func_2A6840(ai, actual) == 1);
    int category = ps2_func_2A6750(actual->master->id);
    assert(ps2_func_2A6890(ai, &w->registry, category, &found) == 1 && found == actual);
    int32_t capacity = w->registry.capacity;
    w->registry.capacity = 0;
    assert(ps2_func_2A6890(ai, &w->registry, category, &found) == -1 && found == actual);
    w->registry.capacity = capacity;
    assert(ps2_func_2A6890(ai, &w->registry, 10, &found) == -1 && found == actual);
    ai->native_production_buildings[category] = capacity;
    assert(ps2_func_2A6890(ai, &w->registry, category, &found) == 0 && found == NULL);
    ai->native_production_buildings[category] = -32767;
    assert(ps2_func_2A6890(ai, NULL, category, &found) == 0 && found == NULL);
    memcpy(ai->native_production_buildings, before, sizeof before);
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

static void check_ai_save(ps2_live_world_t *w) {
    ps2_ai_player_t *ai = w->ai_players[2];
    uint8_t *baseline = NULL, *saved = NULL, *disk;
    size_t baseline_size, size;
    uint16_t node_root;
    FILE *file;

    assert(ai != NULL);
    assert(ps2_live_ai_save(w, &baseline, &baseline_size) == 0);
    ai->rules[0].disabled = 1u;
    ai->goals[3] = 1234;
    ai->sn[7] = -55;
    ai->timer_enabled[5] = 1u;
    ai->timer_trigger_ms[5] = 6000u;
    ai->last_rand = 42;
    ai->econ_accum_ms = 1999u;
    ai->native_production_buildings[0] = 99;
    ai->native_production_buildings[9] = -32767;
    assert(ps2_live_ai_save(w, &saved, &size) == 0);
    assert(size == baseline_size && memcmp(saved, "A2AI", 4) == 0);
    file = tmpfile();
    assert(file != NULL && fwrite(saved, 1, size, file) == size);
    assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
    disk = malloc(size + 1);
    assert(disk != NULL && fread(disk, 1, size, file) == size);
    assert(fgetc(file) == EOF && fclose(file) == 0);

    ai->rules[0].disabled = 0u;
    ai->goals[3] = 0;
    ai->sn[7] = 0;
    ai->timer_enabled[5] = 0u;
    ai->timer_trigger_ms[5] = 0u;
    ai->last_rand = 0;
    ai->econ_accum_ms = 0u;
    ai->native_production_buildings[0] = -1;
    ai->native_production_buildings[9] = -1;
    assert(ps2_live_ai_restore(w, disk, size) == 0);
    assert(ai->rules[0].disabled == 1u && ai->goals[3] == 1234 &&
           ai->sn[7] == -55 && ai->timer_enabled[5] == 1u &&
           ai->timer_trigger_ms[5] == 6000u && ai->last_rand == 42 &&
           ai->econ_accum_ms == 1999u &&
           ai->native_production_buildings[0] == 99 &&
           ai->native_production_buildings[9] == -32767);

    {
        uint8_t *legacy = malloc(size);
        size_t from = 28, to = 28, cache_offset = 0;
        assert(legacy != NULL);
        memcpy(legacy, saved, 28);
        write_u32_le(legacy + 4, 1);
        for(uint32_t p = 0; p < read_u32_le(saved + 24); ++p) {
            legacy[to++] = saved[from++];
            if(legacy[to - 1] == 0)
                continue;
            size_t record = 44 + (size_t)read_u32_le(saved + from + 32) * 7 +
                (size_t)read_u32_le(saved + from + 36) * 12 +
                (size_t)read_u32_le(saved + from + 40) * 8 + 856;
            if(p == 2)
                cache_offset = from + record;
            memcpy(legacy + to, saved + from, record);
            to += record;
            from += record + 40;
        }
        assert(from == size - 4 && cache_offset != 0);
        write_u32_le(legacy + to, ps2_save_crc32(legacy, to));
        assert(ps2_live_ai_restore(w, legacy, to + 4) == 0 &&
               ai->goals[3] == 1234 && ai->econ_accum_ms == 1999u);
        for(int i = 0; i < 10; ++i)
            assert(ai->native_production_buildings[i] == -1);
        assert(ps2_live_ai_restore(w, saved, size) == 0 &&
               ai->native_production_buildings[0] == 99 &&
               ai->native_production_buildings[9] == -32767);
        write_u32_le(disk + cache_offset, 0x80000000u);
        write_u32_le(disk + size - 4, ps2_save_crc32(disk, size - 4));
        assert(ps2_live_ai_restore(w, disk, size) == -1 &&
               ai->goals[3] == 1234 && ai->native_production_buildings[0] == 99);
        memcpy(disk, saved, size);
        free(legacy);
    }

    disk[75] ^= 1u;
    assert(ps2_live_ai_restore(w, disk, size) == -1);
    assert(ai->goals[3] == 1234);
    {
        uint32_t crc = ps2_save_crc32(disk, size - 4);
        for(unsigned b = 0; b < 4; ++b)
            disk[size - 4 + b] = (uint8_t)(crc >> (8 * b));
    }
    assert(ps2_live_ai_restore(w, disk, size) == -1);
    assert(ai->goals[3] == 1234);
    memcpy(disk, saved, size);
    node_root = ai->rules[0].node_root;
    ai->rules[0].node_root ^= 1u;
    assert(ps2_live_ai_restore(w, disk, size) == -1);
    ai->rules[0].node_root = node_root;
    assert(ps2_live_ai_restore(w, disk, size - 1) == -1);
    disk[size] = 0;
    assert(ps2_live_ai_restore(w, disk, size + 1) == -1);
    ai->native_production_buildings[0] = 65537;
    {
        uint8_t *unchanged = saved;
        size_t unchanged_size = size;
        assert(ps2_live_ai_save(w, &saved, &size) == -1 &&
               saved == unchanged && size == unchanged_size);
    }
    ai->native_production_buildings[0] = 99;
    ai->timer_enabled[5] = 2u;
    {
        uint8_t *unchanged = saved;
        size_t unchanged_size = size;
        assert(ps2_live_ai_save(w, &saved, &size) == -1);
        assert(saved == unchanged && size == unchanged_size);
    }
    ai->timer_enabled[5] = 1u;
    assert(ps2_live_ai_restore(w, baseline, baseline_size) == 0);
    free(baseline);
    free(saved);
    free(disk);
}

int main(int argc, char **argv) {
    ps2_resource_t table[200];
    ps2_campaign_info_t info;
    ps2_campaign_record_t rec;
    ps2_los_tables_t *los;
    FILE *elf;
    char msg[128];
    uint8_t *abuf;
    size_t asz = 0;
    int cnt;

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

    abuf = ps2_campaign_load_resource(4, &asz);
    assert(abuf != NULL && asz == 297302u);
    cnt = ps2_ai_archive_count(abuf, asz);
    assert(cnt == 122);
    for(int i = 0; i < cnt; ++i) {
        char nm[33];
        assert(ps2_ai_archive_entry_name(abuf, asz, i, nm, sizeof nm) == 0 && nm[0] != '\0');
    }

    /* Compile & tick real Wallace Scenario 7 AI (player 2 = wallace-scn7_player_2) + ai_petersen_rules. */
    assert(ps2_func_188C20(&info, 4) == 1);
    memset(&rec, 0, sizeof rec);
    ps2_func_342900(&rec, &info);
    rec.unlocked = 7;
    memset(rec.status, 2, sizeof rec.status);
    ps2_campaign_session_t *session = ps2_campaign_session_load(&rec, 6, los, msg, sizeof msg);
    assert(session != NULL);

    ps2_live_world_t *w = ps2_live_world_create(session, argv[2]);
    assert(w != NULL);
    assert(w->ai_players[2] != NULL);
    assert(strcmp(w->ai_players[2]->script_name, "wallace-scn7_player_2") == 0);
    assert(w->ai_players[2]->rule_count >= 8);
    check_native_production_cache(w);
    check_ai_save(w);

    {
        char *name = session->world->scenario.personality_name[1];
        char first = name[0];
        assert(strcmp(name, "Wallace-scn7_player_2") == 0);
        name[0] = '\0';
        assert(ps2_ai_create_for_player(w, 2, abuf, asz) == NULL);
        name[0] = first;

        char alternate[] = "AI_PETERSEN_RULES";
        session->world->scenario.personality_name[1] = alternate;
        ps2_ai_player_t *custom = ps2_ai_create_for_player(w, 2, abuf, asz);
        assert(custom != NULL && strcmp(custom->script_name, "ai_petersen_rules") == 0);
        assert(custom->rule_count >= 100);
        ps2_ai_release(custom);
        session->world->scenario.personality_name[1] = name;

        int32_t slots[PS2_SCN_MAX_PLAYERS] = {0, 1, 3, 2, 4, 5, 6, 7, 8};
        ps2_campaign_session_t *mapped =
            ps2_campaign_session_load_mapped(&rec, 6, los, slots, msg, sizeof msg);
        assert(mapped != NULL && mapped->player_setup_pending);
        w->session = mapped;
        ps2_ai_player_t *remapped = ps2_ai_create_for_player(w, 3, abuf, asz);
        assert(remapped != NULL && remapped->player_index == 3);
        assert(strcmp(remapped->script_name, w->ai_players[2]->script_name) == 0);
        assert(remapped->rule_count == w->ai_players[2]->rule_count);
        assert(remapped->node_count == w->ai_players[2]->node_count);
        assert(remapped->action_count == w->ai_players[2]->action_count);
        ps2_ai_release(remapped);
        w->session = session;
        ps2_campaign_session_release(mapped);
    }

    /* Switch session to skirmish (campaign_resource=0) momentarily to test full ai_petersen_rules. */
    session->campaign_resource = 0;
    ps2_ai_player_t *pet = ps2_ai_create_for_player(w, 2, abuf, asz);
    assert(pet != NULL && strcmp(pet->script_name, "ai_petersen_rules") == 0);
    assert(pet->rule_count >= 100);
    {
        ps2_ai_player_t *original = w->ai_players[2];
        w->ai_players[2] = pet;
        check_native_production_cache(w);
        check_ai_save(w);
        w->ai_players[2] = original;
    }

    /* Ensure player 2 executes build/train/gather rules in live world. */
    w->players[2].resources[0] = 600.0f;
    w->players[2].resources[1] = 600.0f;
    w->players[2].resources[32] = 75.0f;
    ps2_object_t *ai_tc = ps2_live_world_spawn_unit(w, 2, 109, 60.0f, 60.0f, 0.0f, 2);
    ps2_object_t *ai_vil = ps2_live_world_spawn_unit(w, 2, 83, 62.0f, 60.0f, 0.0f, 2);
    assert(ai_tc != NULL && ai_vil != NULL);
    (void)ps2_live_world_spawn_unit(w, 0, 59, 64.0f, 60.0f, 0.0f, 2);
    int bld_before = w->players[2].objects.count;
    for(int t = 0; t < 200; ++t) {
        ps2_ai_tick(w, pet, 100);
        assert(ps2_live_world_tick(w, 50) >= 0);
    }
    assert(w->players[2].objects.count > bld_before || pet->sn[0] != 50);

    ps2_ai_release(pet);
    ps2_live_world_release(w);
    ps2_campaign_session_release(session);
    free(los);
    free(abuf);
    ps2_campaign_runtime_shutdown();
    fclose(g_data);
    printf("ps2_ai: OK (122 E[4] scripts decoded, wallace-scn7_player_2 & ai_petersen_rules live)\n");
    return 0;
}
