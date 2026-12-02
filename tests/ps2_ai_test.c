#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2_ai.h"
#include "ps2_campaign.h"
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

    /* Switch session to skirmish (campaign_resource=0) momentarily to test full ai_petersen_rules. */
    session->campaign_resource = 0;
    ps2_ai_player_t *pet = ps2_ai_create_for_player(w, 2, abuf, asz);
    assert(pet != NULL && strcmp(pet->script_name, "ai_petersen_rules") == 0);
    assert(pet->rule_count >= 100);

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
