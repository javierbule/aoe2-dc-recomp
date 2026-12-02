#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_live_play.h"
#include "ps2_campaign.h"
#include "ps2_live_world.h"
#include "ps2_rms.h"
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

static unsigned rendered_object_pixels(ps2_live_world_t *world,
                                       const char *data_path, float cam_x,
                                       float cam_y, ps2_object_t *object,
                                       uint16_t *with_object,
                                       uint16_t *without_object) {
    size_t i;
    unsigned changed = 0;
    uint8_t state = object->state;
    assert(dc_live_play_render_host(world, data_path, cam_x, cam_y,
                                    with_object, 640, 448, 640) == 0);
    object->state = 3;
    assert(dc_live_play_render_host(world, data_path, cam_x, cam_y,
                                    without_object, 640, 448, 640) == 0);
    object->state = state;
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
    size_t terrain_size;
    uint8_t *terrain_data = ps2_campaign_load_resource(168, &terrain_size);
    assert(terrain_data != NULL && terrain_size >= 140u + GENIE_MAX_TERRAINS * 416u);

    assert(ps2_rms_map_count() == 14);
    for(m = 0; m < 14; ++m) {
        ps2_rms_config_t cfg = {
            .map_index = m, .map_size = 72, .player_count = 2,
            .player_civ = 1, .ai_civ = 2,
            .game_mode = (m == 6) ? PS2_RMS_MODE_REGICIDE : PS2_RMS_MODE_RANDOM_MAP,
            .seed = 0x100u + (uint32_t)m
        };
        ps2_campaign_session_t *s = ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
        assert(s != NULL && s->world != NULL && s->campaign_resource == 0);
        assert(s->world->map.width == 72 && s->world->player_count == 3);
        assert(s->world->player[1].unit_count >= 4 && s->world->player[2].unit_count >= 4);
        if(m == 0 || m == 2)
            check_forest_population(s, terrain_data);
        ps2_campaign_session_release(s);
    }

    {
        ps2_rms_config_t cfg = {
            .map_index = 0, .map_size = 144, .player_count = 4,
            .player_civ = 1, .ai_civ = 2, .ai_civ_extra = {3, 4},
            .game_mode = PS2_RMS_MODE_RANDOM_MAP, .seed = 0xA144u
        };
        ps2_campaign_session_t *s =
            ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
        assert(s != NULL && s->world != NULL);
        assert(s->world->map.width == 144 && s->world->player_count == 5);
        assert(s->world->scenario.f1970[0] == 1);
        assert(s->world->scenario.f1970[1] == 2);
        assert(s->world->scenario.f1970[2] == 3);
        assert(s->world->scenario.f1970[3] == 4);
        ps2_campaign_session_release(s);
    }

    /* Boot Arabia into full live world with AI running ai_petersen_rules + host render. */
    ps2_rms_config_t cfg = {
        .map_index = 0, .map_size = 96, .player_count = 2,
        .player_civ = 1, .ai_civ = 13, .game_mode = PS2_RMS_MODE_RANDOM_MAP,
        .seed = 0xCAFEBABEu
    };
    ps2_campaign_session_t *arabia = ps2_rms_generate_session(&cfg, los, msg, sizeof msg);
    assert(arabia != NULL);
    ps2_live_world_t *w = ps2_live_world_create(arabia, argv[2]);
    assert(w != NULL && w->ai_players[2] != NULL);
    check_elevation_seams(w, argv[1]);
    assert(strcmp(w->ai_players[2]->script_name, "ai_petersen_rules") == 0);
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

    ps2_live_world_release(w);
    ps2_campaign_session_release(arabia);
    free(terrain_data);
    free(los);
    ps2_campaign_runtime_shutdown();
    fclose(g_data);
    printf("ps2_rms: OK (14/14 PS2 .rms maps generated, Arabia + ai_petersen_rules live)\n");
    return 0;
}
