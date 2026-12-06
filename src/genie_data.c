#include "genie_data.h"

#include <stdlib.h>
#include <string.h>

static uint16_t read_le16(const unsigned char *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static int16_t read_les16(const unsigned char *p) {
    return (int16_t)read_le16(p);
}

static uint32_t read_le32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t read_les32(const unsigned char *p) {
    return (int32_t)read_le32(p);
}

static int seek_read(FILE *f, uint32_t offset, void *buf, size_t n) {
    if(fseek(f, (long)offset, SEEK_SET) != 0)
        return -1;
    return fread(buf, 1, n, f) == n ? 0 : -1;
}

static void copy_zstr(char *dst, size_t dst_size, const unsigned char *src, size_t src_len) {
    size_t n = 0;
    while(n < src_len && n + 1 < dst_size && src[n] != '\0') {
        dst[n] = (char)src[n];
        ++n;
    }
    dst[n] = '\0';
}

int genie_load_table(FILE *elf_file, uint64_t alldata_size, genie_entry_t out[GENIE_ENTRY_COUNT]) {
    unsigned char hdr[20];
    unsigned char rec[12];
    uint64_t total_sectors;
    unsigned i;

    if(elf_file == NULL || out == NULL)
        return -1;
    if(seek_read(elf_file, 0u, hdr, sizeof(hdr)) != 0)
        return -1;
    if(memcmp(hdr, "\x7f" "ELF", 4) != 0 || hdr[4] != 1 || hdr[5] != 1 ||
       hdr[16] != 2 || hdr[17] != 0 || hdr[18] != 8 || hdr[19] != 0)
        return -1;

    total_sectors = alldata_size / GENIE_SECTOR_SIZE;
    if(total_sectors == 0)
        return -1;
    if(fseek(elf_file, (long)GENIE_TABLE_OFFSET, SEEK_SET) != 0)
        return -1;

    for(i = 0; i < GENIE_ENTRY_COUNT; ++i) {
        uint32_t sz, start_sec, cnt_sec;
        if(fread(rec, 1, sizeof(rec), elf_file) != sizeof(rec))
            return -1;
        sz = read_le32(rec);
        start_sec = read_le32(rec + 4);
        cnt_sec = read_le32(rec + 8);
        if(cnt_sec == 0 || (uint64_t)start_sec > total_sectors ||
           (uint64_t)cnt_sec > total_sectors - start_sec)
            return -1;
        if(i > 0 && start_sec < out[i - 1].start_sector)
            return -1;
        out[i].size = sz;
        out[i].start_sector = start_sec;
        out[i].sector_count = cnt_sec;
    }
    return 0;
}

static int parse_pack(FILE *alldata_file, const genie_entry_t *entry, const char *sentinel,
                      uint16_t *out_count, char sample[4][24]) {
    unsigned char hdr[4];
    unsigned char rec[36];
    uint32_t base = entry->start_sector * GENIE_SECTOR_SIZE;
    uint16_t count, i;
    char last_name[33];

    if(entry->size < 4 || seek_read(alldata_file, base, hdr, sizeof(hdr)) != 0)
        return -1;
    count = read_le16(hdr);
    if(count == 0 || 4u + (uint32_t)count * 36u > entry->size)
        return -1;

    last_name[0] = '\0';
    for(i = 0; i < count; ++i) {
        if(i < 4 || i == count - 1) {
            if(seek_read(alldata_file, base + 4u + (uint32_t)i * 36u, rec, sizeof(rec)) != 0)
                return -1;
            if(sample != NULL && i < 4)
                copy_zstr(sample[i], 24, rec, 32);
            if(i == count - 1)
                copy_zstr(last_name, sizeof(last_name), rec, 32);
        }
    }
    *out_count = (sentinel != NULL && strcmp(last_name, sentinel) == 0 && count > 0)
                 ? (uint16_t)(count - 1)
                 : count;
    return 0;
}

static int parse_terrains(FILE *alldata_file, const genie_entry_t *entry, genie_summary_t *out) {
    uint32_t base = entry->start_sector * GENIE_SECTOR_SIZE;
    unsigned char slot[32];
    unsigned i;

    if(entry->size < 140u + GENIE_MAX_TERRAINS * 416u)
        return -1;
    out->terrain_count = 0;
    for(i = 0; i < GENIE_MAX_TERRAINS; ++i) {
        genie_terrain_t t;
        if(seek_read(alldata_file, base + 140u + i * 416u, slot, sizeof(slot)) != 0)
            return -1;
        t.enabled = slot[0];
        copy_zstr(t.name, sizeof(t.name), slot + 2, 13);
        copy_zstr(t.filename, sizeof(t.filename), slot + 15, 13);
        t.slp_id = read_les32(slot + 28);
        if(t.enabled != 0 || t.name[0] != '\0')
            out->terrains[out->terrain_count++] = t;
    }
    return 0;
}

static int parse_civ(FILE *alldata_file, const genie_entry_t *entry, genie_civ_t *civ) {
    unsigned char hdr[29];
    unsigned char sub[3];
    uint32_t ptr_buf[64];
    uint32_t base = entry->start_sector * GENIE_SECTOR_SIZE;
    uint32_t off;
    uint16_t remaining, present = 0;

    if(entry->size < 32u || seek_read(alldata_file, base, hdr, sizeof(hdr)) != 0)
        return -1;
    copy_zstr(civ->name, sizeof(civ->name), hdr + 1, 20);
    civ->resource_count = read_le16(hdr + 21);
    civ->tech_tree_id = read_les16(hdr + 23);
    civ->team_bonus_id = read_les16(hdr + 25);
    civ->byte_size = entry->size;

    off = 27u + (uint32_t)civ->resource_count * 4u;
    if(off + 3u > entry->size || seek_read(alldata_file, base + off, sub, sizeof(sub)) != 0)
        return -1;
    civ->icon_set = sub[0];
    civ->unit_count = read_le16(sub + 1);
    off += 3u;
    if(off + (uint32_t)civ->unit_count * 4u > entry->size)
        return -1;

    if(fseek(alldata_file, (long)(base + off), SEEK_SET) != 0)
        return -1;
    remaining = civ->unit_count;
    while(remaining > 0) {
        uint16_t chunk = remaining > 64u ? 64u : remaining;
        unsigned char raw[64 * 4];
        uint16_t j;
        if(fread(raw, 4, chunk, alldata_file) != chunk)
            return -1;
        for(j = 0; j < chunk; ++j) {
            ptr_buf[j] = read_le32(raw + (size_t)j * 4u);
            if(ptr_buf[j] != 0)
                ++present;
        }
        remaining -= chunk;
    }
    civ->present_units = present;
    return 0;
}

int genie_inspect(FILE *elf_file, FILE *alldata_file, genie_summary_t *out) {
    genie_entry_t *entries;
    long file_size;
    unsigned i;
    unsigned char buf[8];
    int rc = -1;

    if(elf_file == NULL || alldata_file == NULL || out == NULL)
        return -1;
    memset(out, 0, sizeof(*out));
    if(fseek(alldata_file, 0, SEEK_END) != 0 || (file_size = ftell(alldata_file)) <= 0)
        return -1;

    entries = malloc(GENIE_ENTRY_COUNT * sizeof(*entries));
    if(entries == NULL)
        return -1;

    if(genie_load_table(elf_file, (uint64_t)file_size, entries) != 0)
        goto cleanup;

    out->entry_count = GENIE_ENTRY_COUNT;
    out->total_sectors = entries[GENIE_ENTRY_COUNT - 1].start_sector +
                         entries[GENIE_ENTRY_COUNT - 1].sector_count;

    if(parse_pack(alldata_file, &entries[4], "per_str", &out->ai_count, NULL) != 0)
        goto cleanup;
    if(parse_pack(alldata_file, &entries[5], "data_str", &out->rms_count, out->sample_rms) != 0)
        goto cleanup;

    for(i = 7; i <= 11; ++i) {
        if(entries[i].size < 8u ||
           seek_read(alldata_file, entries[i].start_sector * GENIE_SECTOR_SIZE, buf, 8) != 0)
            goto cleanup;
        if(memcmp(buf, "1.00cam", 7) == 0)
            ++out->campaign_count;
    }

    for(i = 163; i <= 171; ++i)
        out->shared_bytes += entries[i].size;

    if(entries[165].size < 2u ||
       seek_read(alldata_file, entries[165].start_sector * GENIE_SECTOR_SIZE, buf, 2) != 0)
        goto cleanup;
    out->tech_count = read_le16(buf);

    if(parse_terrains(alldata_file, &entries[168], out) != 0)
        goto cleanup;

    for(i = 0; i < GENIE_CIV_COUNT; ++i) {
        if(parse_civ(alldata_file, &entries[172u + i], &out->civs[i]) != 0)
            goto cleanup;
        out->all_civs_bytes += out->civs[i].byte_size;
    }
    out->match_1v1_bytes = out->shared_bytes + out->civs[0].byte_size + 2u * out->civs[1].byte_size;
    rc = 0;

cleanup:
    free(entries);
    return rc;
}

int genie_read_blob(FILE *alldata_file, const genie_entry_t *entry, uint8_t **out_buf) {
    uint8_t *buf;
    if(alldata_file == NULL || entry == NULL || out_buf == NULL || entry->size == 0)
        return -1;
    buf = malloc(entry->size);
    if(buf == NULL)
        return -1;
    if(seek_read(alldata_file, entry->start_sector * GENIE_SECTOR_SIZE, buf, entry->size) != 0) {
        free(buf);
        return -1;
    }
    *out_buf = buf;
    return 0;
}

typedef struct {
    const uint8_t *b;
    size_t n;
    size_t o;
    int bad;
} cur_t;

static int cur_need(cur_t *c, size_t k) {
    if(c->bad || k > c->n - c->o) {
        c->bad = 1;
        return 0;
    }
    return 1;
}

static void skip(cur_t *c, size_t k) {
    if(cur_need(c, k))
        c->o += k;
}

static uint8_t u8(cur_t *c) {
    return cur_need(c, 1) ? c->b[c->o++] : 0;
}

static uint16_t u16(cur_t *c) {
    uint16_t v = 0;
    if(cur_need(c, 2)) {
        v = read_le16(c->b + c->o);
        c->o += 2;
    }
    return v;
}

static int16_t s16(cur_t *c) {
    return (int16_t)u16(c);
}

static uint32_t u32(cur_t *c) {
    uint32_t v = 0;
    if(cur_need(c, 4)) {
        v = read_le32(c->b + c->o);
        c->o += 4;
    }
    return v;
}

static float f32(cur_t *c) {
    uint32_t v = u32(c);
    float f;
    memcpy(&f, &v, sizeof(f));
    return f;
}

int genie_parse_terrain_tables(const uint8_t *buf, size_t size,
                                genie_terrain_tables_t *out, size_t *consumed) {
    size_t required = GENIE_TERRAIN_TABLE_COUNT * 8u;
    cur_t c = {buf, size, 0, 0};
    if(buf == NULL || out == NULL || size < required)
        return -1;
    for(unsigned i = 0; i < GENIE_TERRAIN_TABLE_COUNT; ++i) {
        if(read_le32(buf + i * 4u) != 0)
            required += GENIE_TERRAIN_COST_COUNT * 20u;
    }
    if(size < required)
        return -1;
    memset(out, 0, sizeof(*out));
    for(unsigned i = 0; i < GENIE_TERRAIN_TABLE_COUNT; ++i)
        out->cost_tokens[i] = u32(&c);
    for(unsigned i = 0; i < GENIE_TERRAIN_TABLE_COUNT; ++i)
        out->effect_tokens[i] = u32(&c);
    for(unsigned i = 0; i < GENIE_TERRAIN_TABLE_COUNT; ++i) {
        if(out->cost_tokens[i] == 0)
            continue;
        for(unsigned j = 0; j < GENIE_TERRAIN_COST_COUNT; ++j) {
            uint32_t word = u32(&c);
            memcpy(&out->costs[i][j], &word, sizeof(word));
        }
        for(unsigned j = 0; j < GENIE_TERRAIN_COST_COUNT; ++j) {
            genie_terrain_effect_t *effect = &out->effects[i][j];
            effect->f00 = read_les32(c.b + c.o); c.o += 4;
            effect->f04 = read_les32(c.b + c.o); c.o += 4;
            effect->f08 = read_les32(c.b + c.o); c.o += 4;
            effect->f0C = read_les32(c.b + c.o); c.o += 4;
        }
    }
    if(consumed != NULL)
        *consumed = c.o;
    return 0;
}

int genie_parse_task_data(const uint8_t *buf, size_t size,
                          genie_task_data_t *out, size_t *consumed) {
    cur_t c = {buf, size, 0, 0};
    genie_task_data_t data;
    if(buf == NULL || out == NULL || size < 57)
        return -1;
    data = *out;
    data.id = s16(&c);
    data.f04 = u8(&c);
    data.f06 = s16(&c); data.f08 = s16(&c); data.f0A = s16(&c); data.f0E = s16(&c);
    data.f14 = s16(&c); data.f16 = s16(&c); data.f18 = s16(&c); data.f1A = s16(&c);
    data.f1C = f32(&c); data.f20 = f32(&c); data.f24 = f32(&c);
    data.f28 = u8(&c); data.f2C = f32(&c);
    data.f0C = u8(&c); data.f0D = u8(&c);
    data.f30 = s16(&c); data.f32 = s16(&c);
    data.f10 = u8(&c); data.f11 = u8(&c); data.f12 = u8(&c);
    for(unsigned i = 0; i < 4; ++i) data.graphic_ids[i] = s16(&c);
    for(unsigned i = 0; i < 2; ++i) data.sound_ids[i] = s16(&c);
    *out = data;
    if(consumed != NULL) *consumed = c.o;
    return 0;
}

static void read_attrs(cur_t *c, genie_attr_t *dst, uint8_t *count,
                       const uint8_t **data, uint16_t *record_count) {
    uint16_t n = u16(c), i;
    size_t start = c->o;
    *count = 0;
    *data = NULL;
    *record_count = 0;
    for(i = 0; i < n && !c->bad; ++i) {
        genie_attr_t a;
        a.type = s16(c);
        a.amount = s16(c);
        if(*count < 4)
            dst[(*count)++] = a;
    }
    if(!c->bad && n != 0) {
        *data = c->b + start;
        *record_count = n;
    }
}

static void read_civ_header(cur_t *c, genie_civ_t *civ, cur_t *resources) {
    memset(civ, 0, sizeof(*civ));
    if(c->n > UINT32_MAX) {
        c->bad = 1;
        return;
    }
    skip(c, 1);
    if(cur_need(c, 20))
        copy_zstr(civ->name, sizeof(civ->name), c->b + c->o, 20);
    skip(c, 20);
    civ->resource_count = u16(c);
    civ->tech_tree_id = s16(c);
    civ->team_bonus_id = s16(c);
    if(resources != NULL)
        *resources = *c;
    skip(c, (size_t)civ->resource_count * 4u);
    civ->icon_set = u8(c);
    civ->unit_count = u16(c);
    civ->byte_size = (uint32_t)c->n;
    if(civ->resource_count > INT16_MAX || civ->unit_count > GENIE_MAX_UNITS)
        c->bad = 1;
}

int genie_parse_civ_info(const uint8_t *buf, size_t size, genie_civ_t *out,
                         float *resources, size_t capacity, size_t *consumed) {
    cur_t c = {0}, resource_data = {0};
    genie_civ_t civ;
    unsigned i;
    if(buf == NULL || out == NULL)
        return -1;
    c.b = buf;
    c.n = size;
    read_civ_header(&c, &civ, &resource_data);
    for(i = 0; i < civ.unit_count && !c.bad; ++i) {
        if(u32(&c) != 0)
            ++civ.present_units;
    }
    if(c.bad || (resources != NULL && capacity < civ.resource_count))
        return -1;
    if(resources != NULL) {
        for(i = 0; i < civ.resource_count; ++i)
            resources[i] = f32(&resource_data);
    }
    *out = civ;
    if(consumed != NULL)
        *consumed = c.o;
    return 0;
}

static void parse_unit(cur_t *c, genie_unit_t *u) {
    uint16_t name_len, i;
    uint8_t n;

    memset(u, 0, sizeof(*u));
    u->walking_graphic = u->attack_graphic = u->construction_graphic = -1;
    u->secondary_walking_graphic = -1;
    u->projectile = u->train_location = -1;
    u->type = u8(c);
    name_len = u16(c);
    u->id = s16(c);
    u->f04 = s16(c);
    u->f06 = s16(c);
    u->unit_class = s16(c);
    u->standing_graphic = s16(c);
    u->secondary_graphic = s16(c);
    u->dying_graphic = s16(c);
    skip(c, 3);
    u->hp = s16(c);
    u->los = f32(c);
    u->f01 = u8(c);
    u->size_x = f32(c);
    u->size_y = f32(c);
    u->size_z = f32(c);
    u->creation_sound_id = s16(c);
    u->f38_id = s16(c);
    u->f3C = s16(c);
    skip(c, 1);
    u->f40 = u8(c);
    u->icon = s16(c);
    u->f41 = u8(c);
    skip(c, 2);
    u->enabled = u8(c);
    u->f43 = u8(c);
    u->f46 = s16(c);
    skip(c, 2);
    u->f48 = s16(c);
    u->f4A = s16(c);
    u->f4C = f32(c);
    u->f50 = f32(c);
    u->f56 = u8(c);
    u->f57 = u8(c);
    u->terrain_effect_id = s16(c);
    u->elevation_mode = u8(c);
    u->f54 = s16(c);
    u->f6C = u32(c);
    u->f73 = u8(c);
    u->f74 = u8(c);
    u->f75 = u8(c);
    u->f76 = u8(c);
    u->f77 = u8(c);
    skip(c, 4);
    u->f78 = u8(c);
    u->f84 = u32(c);
    u->f88 = u32(c);
    u->f8C = u32(c);
    skip(c, 1);
    u->f03 = u8(c);
    u->f90 = u8(c);
    u->f91 = u8(c);
    u->f81 = u8(c);
    u->obstruction_kind = u8(c);
    u->obstruction_category = u8(c);
    u->f92 = u8(c);
    u->f93 = u8(c);
    u->f94 = f32(c);
    u->f98 = f32(c);
    u->f9C = f32(c);
    for(i = 0; i < 3; ++i) {
        u->storage[i].id = s16(c);
        u->storage[i].amount = f32(c);
        u->storage[i].mode = u8(c);
    }
    n = u->damage_count = u8(c);
    if(cur_need(c, (size_t)n * 5u))
        u->damage_data = c->b + c->o;
    skip(c, (size_t)n * 5u);
    u->f2C_id = s16(c);
    u->f34_id = s16(c);
    skip(c, 2);
    if(cur_need(c, name_len)) {
        copy_zstr(u->name, sizeof(u->name), c->b + c->o, name_len);
        c->o += name_len;
    }
    u->base_id = s16(c);
    u->f0C = s16(c);
    if(u->type >= 20)
        u->speed = f32(c);
    if(u->type >= 30) {
        u->walking_graphic = s16(c);
        u->secondary_walking_graphic = s16(c);
        u->fB0 = f32(c);
        skip(c, 1);
        u->trail_master_id = s16(c);
        u->trail_mode = u8(c);
        u->trail_spacing = f32(c);
        skip(c, 1 + 8); /* original1C5340 reads and discards these archive values */
        u->fBC = f32(c);
        u->fC0 = f32(c);
        u->fC4 = f32(c);
    }
    if(u->type >= 40) {
        u->fCC = s16(c);
        u->fD0 = f32(c); u->fD4 = f32(c);
        u->fD8 = s16(c); u->fDA = s16(c); u->fCE = u8(c);
        u->fDC_id = s16(c); u->fE0_id = s16(c);
        skip(c, 1);
    }
    if(u->type >= 50) {
        u->base_armor = u8(c);
        read_attrs(c, u->attacks, &u->attack_count,
                   &u->attack_data, &u->attack_record_count);
        read_attrs(c, u->armours, &u->armour_count,
                   &u->armour_data, &u->armour_record_count);
        u->fF6 = s16(c);
        u->range = f32(c);
        u->blast_radius = f32(c);
        u->reload = f32(c);
        u->projectile = s16(c);
        u->accuracy = s16(c);
        skip(c, 1); /* break off combat */
        u->attack_type = s16(c);
        u->weapon_offset[0] = f32(c);
        u->weapon_offset[1] = f32(c);
        u->weapon_offset[2] = f32(c);
        u->fE9 = u8(c);
        u->min_range = f32(c);
        u->accuracy_dispersion = f32(c);
        u->attack_graphic = s16(c);
        u->displayed_melee_armour = s16(c);
        u->displayed_attack = s16(c);
        u->displayed_range = f32(c);
        u->displayed_reload = f32(c);
    }
    if(u->type == GENIE_UNIT_PROJECTILE) {
        skip(c, 1);
        u->projectile_smart_mode = u8(c);
        u->projectile_hit_mode = u8(c);
        u->projectile_vanish_mode = u8(c);
        skip(c, 1);
        u->projectile_arc = f32(c);
    }
    if(u->type >= 70) {
        for(i = 0; i < 3; ++i) {
            u->costs[i].type = s16(c);
            u->costs[i].amount = s16(c);
            u->cost_mode[i] = u8(c);
            u->cost_reserved[i] = u8(c);
        }
        u->train_time = s16(c);
        u->train_location = s16(c);
        u->f144 = u8(c);
        skip(c, 9);
        u->f160 = u8(c);
        u->f164_id = (int32_t)u32(c);
        u->f148 = f32(c);
        u->max_projectiles = u8(c);
        u->f14C = f32(c); u->f150 = f32(c); u->f154 = f32(c);
        u->f158 = (int32_t)u32(c);
        u->f15C = (int32_t)u32(c);
        skip(c, 1);
        u->displayed_pierce_armour = s16(c);
    }
    if(u->type == 80) {
        u->construction_graphic = s16(c);
        u->building_f1B0 = u8(c);
        u->building_f170 = s16(c);
        u->building_f1B1 = u8(c);
        u->building_f172 = s16(c);
        u->building_f174 = s16(c);
        skip(c, 2);
        u->building_f176 = s16(c);
        skip(c, 1);
        for(i = 0; i < 4; ++i) {
            u->building_f178[i] = s16(c);
            u->building_f180[i] = f32(c);
            u->building_f190[i] = f32(c);
        }
        u->building_f1A0 = s16(c);
        u->building_f1A2 = s16(c);
        u->building_f1A4_id = s16(c);
        u->building_sound_id = s16(c);
        u->building_f1A8 = u8(c);
        u->building_f1AC = f32(c);
        skip(c, 4 + 2);
        for(i = 0; i < 6; ++i)
            u->building_f1B2[i] = u8(c);
    }
    u->present = (uint8_t)!c->bad;
}

int genie_parse_civ_units(const uint8_t *buf, size_t size, genie_unit_t *out,
                          unsigned *out_present, size_t *out_consumed) {
    cur_t c = {0};
    cur_t ptrs;
    genie_civ_t civ;
    uint16_t count, i;
    unsigned present = 0;

    if(buf == NULL || out == NULL)
        return -1;
    c.b = buf;
    c.n = size;
    read_civ_header(&c, &civ, NULL);
    count = civ.unit_count;
    if(c.bad)
        return -1;
    ptrs = c;
    skip(&c, (size_t)count * 4u);
    memset(out, 0, GENIE_MAX_UNITS * sizeof(*out));
    for(i = 0; i < count && !c.bad; ++i) {
        genie_unit_t u;
        if(u32(&ptrs) == 0)
            continue;
        parse_unit(&c, &u);
        if(c.bad || u.id != (int16_t)i)
            return -1;
        out[i] = u;
        ++present;
    }
    if(c.bad)
        return -1;
    if(out_present != NULL)
        *out_present = present;
    if(out_consumed != NULL)
        *out_consumed = c.o;
    return 0;
}

static int parse_graphics(const uint8_t *buf, size_t size, genie_graphic_t *out,
                           genie_graphic_visitor_t visitor, void *ctx,
                           unsigned *out_present, size_t *out_consumed) {
    cur_t c = {0};
    cur_t ptrs;
    uint16_t count, i;
    unsigned present = 0;

    if(buf == NULL || size > UINT32_MAX || (out == NULL && visitor == NULL))
        return -1;
    c.b = buf;
    c.n = size;
    count = u16(&c);
    if(c.bad || count > GENIE_MAX_GRAPHICS)
        return -1;
    ptrs = c;
    skip(&c, (size_t)count * 4u);
    if(out != NULL)
        memset(out, 0, GENIE_MAX_GRAPHICS * sizeof(*out));
    for(i = 0; i < count && !c.bad; ++i) {
        genie_graphic_t g;
        const uint8_t *delta_records, *sound_records = NULL;
        uint16_t deltas, j;
        if(u32(&ptrs) == 0)
            continue;
        memset(&g, 0, sizeof(g));
        if(cur_need(&c, 34))
            copy_zstr(g.name, sizeof(g.name), c.b + c.o, 21);
        skip(&c, 34);
        g.slp_id = (int32_t)u32(&c);
        skip(&c, 2);
        g.layer = u8(&c);
        skip(&c, 1 + 2 + 8);
        deltas = u16(&c);
        g.serialized_delta_count = deltas;
        g.sound_id = s16(&c);
        g.angle_sounds = u8(&c);
        g.frames = u16(&c);
        g.angles = u16(&c);
        g.speed_multiplier = f32(&c);
        g.frame_duration = f32(&c);
        g.replay_delay = f32(&c);
        g.flags = u8(&c);
        g.id = s16(&c);
        g.mirror = u8(&c);
        skip(&c, 1);
        delta_records = c.bad ? NULL : c.b + c.o;
        for(j = 0; j < deltas && !c.bad; ++j) {
            genie_delta_t d;
            d.graphic_id = s16(&c);
            skip(&c, 2 + 4);
            d.offset_x = s16(&c);
            d.offset_y = s16(&c);
            skip(&c, 4);
            if(g.delta_count < GENIE_MAX_DELTAS)
                g.deltas[g.delta_count++] = d;
        }
        if(g.angle_sounds) {
            sound_records = c.bad ? NULL : c.b + c.o;
            skip(&c, (size_t)g.angles * 12u);
        }
        if(c.bad || g.id != (int16_t)i)
            return -1;
        g.present = 1;
        if(out != NULL)
            out[i] = g;
        if(visitor != NULL && visitor(ctx, &g, delta_records, sound_records) < 0)
            return -1;
        ++present;
    }
    if(c.bad)
        return -1;
    if(out_present != NULL)
        *out_present = present;
    if(out_consumed != NULL)
        *out_consumed = c.o;
    return 0;
}

int genie_parse_graphics(const uint8_t *buf, size_t size, genie_graphic_t *out,
                         unsigned *out_present, size_t *out_consumed) {
    if(out == NULL)
        return -1;
    return parse_graphics(buf, size, out, NULL, NULL, out_present, out_consumed);
}

int genie_visit_graphics(const uint8_t *buf, size_t size,
                         genie_graphic_visitor_t visitor, void *ctx,
                         unsigned *out_present, size_t *out_consumed) {
    if(visitor == NULL)
        return -1;
    return parse_graphics(buf, size, NULL, visitor, ctx, out_present, out_consumed);
}
