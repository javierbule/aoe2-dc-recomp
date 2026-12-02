#include "../src/genie_data.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *bad_elf_fixture(void) {
    unsigned char buf[64] = {0};
    FILE *f = tmpfile();
    assert(f != NULL);
    assert(fwrite(buf, 1, sizeof(buf), f) == sizeof(buf));
    rewind(f);
    return f;
}

static void check_units_and_graphics(FILE *elf, FILE *alldata) {
    static genie_entry_t table[GENIE_ENTRY_COUNT];
    static genie_unit_t units[GENIE_MAX_UNITS];
    static genie_graphic_t gfx[GENIE_MAX_GRAPHICS];
    static const unsigned expect[GENIE_CIV_COUNT] = {720, 574, 574, 574, 574, 574, 574,
                                                     574, 574, 574, 574, 574, 574, 575};
    uint8_t *buf;
    unsigned present, i;
    size_t used;
    long sz;

    assert(fseek(alldata, 0, SEEK_END) == 0 && (sz = ftell(alldata)) > 0);
    assert(genie_load_table(elf, (uint64_t)sz, table) == 0);

    assert(genie_read_blob(alldata, &table[GENIE_GRAPHICS_ENTRY], &buf) == 0);
    assert(genie_parse_graphics(buf, table[GENIE_GRAPHICS_ENTRY].size - 1u, gfx, &present, &used) != 0);
    assert(genie_parse_graphics(buf, table[GENIE_GRAPHICS_ENTRY].size, gfx, &present, &used) == 0);
    assert(present == 5024u && used == table[GENIE_GRAPHICS_ENTRY].size);
    assert(strcmp(gfx[633].name, "ARCHR_FN") == 0 && gfx[633].slp_id == 8);
    assert(gfx[637].slp_id == 12 && gfx[637].frames == 4 && gfx[637].angles == 8);
    assert(gfx[3241].slp_id == 3596 && gfx[3241].delta_count == 4);
    assert(gfx[1284].deltas[0].graphic_id == 1715 && gfx[1284].deltas[1].graphic_id == -1);
    free(buf);

    for(i = 0; i < GENIE_CIV_COUNT; ++i) {
        const genie_entry_t *e = &table[GENIE_CIV_FIRST_ENTRY + i];
        assert(genie_read_blob(alldata, e, &buf) == 0);
        assert(genie_parse_civ_units(buf, e->size, units, &present, &used) == 0);
        assert(present == expect[i] && used == e->size);
        if(i == 1) {
            const genie_unit_t *a = &units[4];
            assert(a->present && strcmp(a->name, "ARCHR") == 0 && a->type == 70);
            assert(a->hp == 30 && a->range == 4.0f && a->standing_graphic == 633);
            assert(a->walking_graphic == 637 && a->dying_graphic == 630);
            assert(a->costs[0].type == 1 && a->costs[0].amount == 25);
            assert(a->costs[1].type == 3 && a->costs[1].amount == 45);
            printf("ARCHR hp=%d spd=%.2f rng=%.0f cost=%d:%d,%d:%d,%d:%d\n", a->hp, a->speed,
                   a->range, a->costs[0].type, a->costs[0].amount, a->costs[1].type,
                   a->costs[1].amount, a->costs[2].type, a->costs[2].amount);
            assert(units[109].type == 80 && units[109].hp == 2400);
            assert(units[83].present && units[83].hp == 25 && units[83].standing_graphic == 1284);
            printf("TC=%s gfx=%d  VIL=%s hp=%d stand=%d walk=%d\n", units[109].name,
                   units[109].standing_graphic, units[83].name, units[83].hp,
                   units[83].standing_graphic, units[83].walking_graphic);
        }
        free(buf);
    }
}

int main(int argc, char **argv) {
    genie_entry_t table[GENIE_ENTRY_COUNT];
    genie_summary_t summary;
    FILE *bad;

    assert(genie_load_table(NULL, 1000000u, table) != 0);
    assert(genie_inspect(NULL, NULL, &summary) != 0);

    bad = bad_elf_fixture();
    assert(genie_load_table(bad, 1000000u, table) != 0);
    assert(genie_inspect(bad, bad, &summary) != 0);
    fclose(bad);

    if(argc >= 3) {
        FILE *elf = fopen(argv[1], "rb");
        FILE *alldata = fopen(argv[2], "rb");
        assert(elf != NULL && alldata != NULL);
        assert(genie_inspect(elf, alldata, &summary) == 0);
        check_units_and_graphics(elf, alldata);
        fclose(elf);
        fclose(alldata);

        assert(summary.entry_count == 200u);
        assert(summary.total_sectors == 45721u);
        assert(summary.tech_count == 426u);
        assert(summary.rms_count == 19u);
        assert(summary.ai_count == 122u);
        assert(summary.campaign_count == 5u);
        assert(summary.terrain_count == 32u);
        assert(strcmp(summary.terrains[0].name, "Grass") == 0);
        assert(summary.terrains[0].slp_id == 15001);
        assert(strcmp(summary.sample_rms[0], "arabia.rms") == 0);

        assert(strcmp(summary.civs[0].name, "Gaia") == 0);
        assert(summary.civs[0].present_units == 720u);
        assert(summary.civs[0].unit_count == 750u);

        assert(strcmp(summary.civs[1].name, "British") == 0);
        assert(summary.civs[1].present_units == 574u);
        assert(summary.civs[1].team_bonus_id == 399);

        assert(strcmp(summary.civs[13].name, "Celts") == 0);
        assert(summary.civs[13].present_units == 575u);

        assert(summary.shared_bytes == 852672u);
        assert(summary.match_1v1_bytes == 1476966u);
        printf("genie_data: OK (%u entries, %u civs, %u terrains, %u techs, %u rms, %u ai, 1v1=%.2f MiB)\n",
               summary.entry_count, GENIE_CIV_COUNT, summary.terrain_count,
               summary.tech_count, summary.rms_count, summary.ai_count,
               summary.match_1v1_bytes / (1024.0 * 1024.0));
    } else {
        puts("genie_data: negative tests OK");
    }
    return 0;
}
