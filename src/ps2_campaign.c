#include "ps2_campaign.h"
#include "ps2_scenario.h"
#include "ps2_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Port of AGE2.ELF (SLES-50282). Deviations from the PS2 code are marked
 * "DC:"; everything else follows the disassembly. */

static const ps2_resource_t *g_table;      /* D_003921D0 */
static unsigned g_table_count;
static ps2_sector_reader_t g_reader;
static void *g_reader_ctx;
static int g_reads_disabled;               /* gp-0x74E0 */
static uint8_t *g_staging;                 /* 0x1E98000 */

/* 0xC5C2A0 */
static const uint8_t *g_mem_base[PS2_MEMFILE_SLOTS];
static uint32_t g_mem_size[PS2_MEMFILE_SLOTS];
static uint32_t g_mem_pos[PS2_MEMFILE_SLOTS];
static int8_t g_mem_flag_a[PS2_MEMFILE_SLOTS];
static int8_t g_mem_flag_b[PS2_MEMFILE_SLOTS];

/* gp-0x7444 / gp-0x7464 / gp-0x744C / gp-0x7460 / gp-0x72A8 */
static int32_t g_bytes_read;
static int32_t g_bytes_left;
static int32_t g_stream_fd = 0;
static int32_t g_stream_open;
static int32_t g_scenario_flag;

/* D_391CF0 */
static const int32_t g_campaign_resources[8] = {7, 8, 9, 10, 11, 0, 0, 0};
/* D_567CA0: 5 slots of 0x1B0. cam8 holds 7 entries (504 bytes) and spills
 * 72 bytes past its slot on PS2; DC: the spill gets real backing storage. */
static uint8_t g_campaign_entries[4 * PS2_CAMPAIGN_SLOT_SIZE + 7 * PS2_CAMPAIGN_ENTRY_SIZE];

/* 0x4D1E20 */
static const char g_scenario_versions[6][8] = {
    "1.14", "1.15", "1.16", "1.17", "1.18", "1.19"
};

int ps2_campaign_acquire_staging(void) {
    if(g_staging != NULL)
        return 0;
    g_staging = malloc(PS2_STAGING_SIZE);
    if(g_staging == NULL) {
        fprintf(stderr, "ps2 campaign: staging allocation failed\n");
        return -1;
    }
    return 1;
}

int ps2_campaign_runtime_init(const ps2_resource_t *table, unsigned count,
                              ps2_sector_reader_t reader, void *ctx) {
    int i;
    if(table == NULL || reader == NULL || count <= 11u)
        return -1;
    if(ps2_campaign_acquire_staging() < 0)
        return -1;
    g_table = table;
    g_table_count = count;
    g_reader = reader;
    g_reader_ctx = ctx;
    g_reads_disabled = 0;
    for(i = 0; i < PS2_MEMFILE_SLOTS; ++i)
        ps2_func_21A040(i);
    return 0;
}

void ps2_campaign_release_staging(void) {
    int i;
    for(i = 0; i < PS2_MEMFILE_SLOTS; ++i)
        ps2_func_21A040(i);
    free(g_staging);
    g_staging = NULL;
}

void ps2_campaign_runtime_shutdown(void) {
    ps2_campaign_release_staging();
    g_table = NULL;
    g_table_count = 0;
    g_reader = NULL;
    g_reader_ctx = NULL;
}

const uint8_t *ps2_campaign_staging(void) {
    return g_staging;
}

int ps2_func_219FB0(const uint8_t *base, uint32_t size, int8_t flag_a, int8_t flag_b) {
    int slot;
    for(slot = 0; slot < PS2_MEMFILE_SLOTS; ++slot) {
        if(g_mem_base[slot] == NULL) {
            g_mem_base[slot] = base;
            g_mem_size[slot] = size;
            g_mem_pos[slot] = 0;
            g_mem_flag_a[slot] = flag_a;
            g_mem_flag_b[slot] = flag_b;
            return slot;
        }
    }
    return -1;
}

void ps2_func_21A040(int slot) {
    if(slot < 0 || slot >= PS2_MEMFILE_SLOTS)
        return; /* DC: the PS2 indexes without a check. */
    g_mem_base[slot] = NULL;
    g_mem_size[slot] = 0;
    g_mem_pos[slot] = 0;
    g_mem_flag_a[slot] = 0;
    g_mem_flag_b[slot] = 0;
}

void ps2_func_21A0F0(int slot) {
    ps2_func_21A040(slot);
}

int ps2_func_21A100(int slot, void *dst, uint32_t n) {
    if(slot < 0 || slot >= PS2_MEMFILE_SLOTS || g_mem_base[slot] == NULL)
        return -1; /* DC: the PS2 indexes without a check. */
    if((int32_t)g_mem_size[slot] < (int32_t)(g_mem_pos[slot] + n))
        return -1;
    memcpy(dst, g_mem_base[slot] + g_mem_pos[slot], n);
    g_mem_pos[slot] += n;
    return (int)n;
}

int ps2_func_21A4E0(int slot) {
    if(slot < 0 || slot >= PS2_MEMFILE_SLOTS)
        return 0;
    return g_mem_flag_b[slot];
}

void ps2_func_21A500(int slot, int8_t value) {
    if(slot >= 0 && slot < PS2_MEMFILE_SLOTS)
        g_mem_flag_b[slot] = value;
}

static int read_sectors(uint32_t lba, uint32_t count, uint8_t *dst) {
    /* DC: func_12C388 is retried forever on PS2; a failed read is reported. */
    return g_reader(g_reader_ctx, lba, count, dst);
}

int ps2_func_21BC30(const ps2_resource_t *entry, uint8_t *dest, uint32_t offset,
                    uint32_t size, int raw) {
    uint32_t lba = entry->start_sector;
    uint32_t in_sector = offset;
    uint32_t total;
    uint8_t *buf = dest;
    int bounce = 0;

    if(offset != 0) {
        lba += offset >> 11;
        in_sector = offset & 0x7FFu;
    }
    if(size == 0)
        size = entry->size;
    total = size + in_sector;
    if(total & 0x7FFu)
        total = (total & ~0x7FFu) + 0x800u;
    if(!raw && (in_sector != 0 || (size & 0x7FFu) != 0)) {
        bounce = 1;
        buf = g_staging;
    }
    /* DC: the PS2 writes past dest/staging unchecked. */
    if(buf == NULL || (buf == g_staging && !bounce && total > PS2_STAGING_SIZE))
        return 0;
    while(total != 0) {
        uint32_t chunk = total;
        if(bounce && chunk > PS2_STAGING_CHUNK)
            chunk = PS2_STAGING_CHUNK;
        if(!g_reads_disabled && read_sectors(lba, chunk >> 11, buf) != 0)
            return 0;
        if(bounce) {
            uint32_t n = chunk - in_sector;
            if(size < n)
                n = size;
            memcpy(dest, buf + in_sector, n);
            size -= n;
            dest += n;
        }
        total -= chunk;
        lba += chunk >> 11;
        in_sector = 0;
    }
    return 1;
}

int ps2_func_21A0A0(const ps2_resource_t *entry, uint32_t offset, uint32_t size) {
    if(!ps2_func_21BC30(entry, g_staging, offset, size, 1))
        return -1; /* DC: read failure surfaced. */
    return ps2_func_219FB0(g_staging, size, 0, 0);
}

int ps2_func_226D40(int fd, void *buf, uint32_t n) {
    int r;
    if(fd < 0)
        return -1; /* DC: the PS2 returns an undefined $v0 here. */
    r = ps2_func_21A100(fd, buf, n);
    if(r >= 0) {
        g_bytes_read += (int32_t)n;
        g_bytes_left -= (int32_t)n;
    }
    return r;
}

int ps2_func_226D90(int fd, void *buf, uint32_t n) {
    if(!ps2_func_21A4E0(fd))
        return ps2_func_226D40(fd, buf, n);
    /* Slots opened with flag_b set stream through the gp-0x745C IOP overlay
     * decompressor; campaign scenarios are opened with flag_b == 0, so that
     * branch is not ported. */
    return -1;
}

int ps2_memfile_tell(int slot) {
    if(slot < 0 || slot >= PS2_MEMFILE_SLOTS || g_mem_base[slot] == NULL)
        return -1;
    return (int)g_mem_pos[slot];
}

int ps2_memfile_view(int slot, const uint8_t **data, size_t *size) {
    if(slot < 0 || slot >= PS2_MEMFILE_SLOTS || g_mem_base[slot] == NULL ||
       g_mem_flag_b[slot] != 0 || g_mem_pos[slot] > g_mem_size[slot] ||
       data == NULL || size == NULL) {
        fprintf(stderr, "ps2 memfile: cannot view uncompressed slot %d\n", slot);
        return -1;
    }
    *data = g_mem_base[slot] + g_mem_pos[slot];
    *size = g_mem_size[slot] - g_mem_pos[slot];
    return 0;
}

int ps2_func_226BF0(int fd) {
    if(fd < 0)
        return fd;
    /* gp-0x745C == 1 selects the IOP overlay (func_1D9BCE0/BED0); the
     * campaign path never sets it, so that branch is not ported. */
    if(ps2_func_21A4E0(fd) != 0) {
        g_stream_fd = -1;
        if(g_stream_open)
            g_stream_open = 0;
    }
    ps2_func_21A0F0(fd);
    return fd;
}

const ps2_resource_t *ps2_campaign_resource(int32_t resource) {
    if(g_table == NULL || resource < 0 || (unsigned)resource >= g_table_count)
        return NULL;
    return &g_table[resource];
}

uint8_t *ps2_campaign_load_resource(int32_t resource, size_t *size) {
    const ps2_resource_t *entry = ps2_campaign_resource(resource);
    uint8_t *buf;
    size_t capacity;
    if(entry == NULL || entry->size == 0) {
        fprintf(stderr, "ps2 campaign: private resource source missing\n");
        return NULL;
    }
    if(entry->size > UINT32_MAX - 2047u ||
       entry->size > (uint64_t)entry->sector_count * 2048u) {
        fprintf(stderr, "ps2 campaign: invalid private resource extent\n");
        return NULL;
    }
    capacity = (entry->size + 2047u) & ~2047u;
    buf = malloc(capacity);
    if(buf == NULL) {
        fprintf(stderr, "ps2 campaign: private resource allocation failed\n");
        return NULL;
    }
    if(!ps2_func_21BC30(entry, buf, 0, entry->size, 1)) {
        fprintf(stderr, "ps2 campaign: private resource read failed\n");
        free(buf);
        return NULL;
    }
    if(size != NULL)
        *size = entry->size;
    return buf;
}

int ps2_func_188C20(ps2_campaign_info_t *info, int index) {
    uint8_t head[0x14];
    const ps2_resource_t *res;
    uint8_t *entries;
    uint32_t bytes;

    if(index < 0 || index >= PS2_CAMPAIGN_COUNT)
        return 0;
    info->resource = g_campaign_resources[index];
    res = ps2_campaign_resource(info->resource);
    if(res == NULL || !ps2_func_21BC30(res, head, 0, sizeof(head), 0))
        return 0;
    memcpy(info->version, head, 4);
    memcpy(info->name, head + 4, 12);
    memcpy(&info->count, head + 0x10, 4);
    entries = g_campaign_entries + (size_t)index * PS2_CAMPAIGN_SLOT_SIZE;
    info->entries = entries;
    bytes = info->count * PS2_CAMPAIGN_ENTRY_SIZE;
    if(info->count > PS2_CAMPAIGN_MAX_STATUS ||
       entries + bytes > g_campaign_entries + sizeof(g_campaign_entries))
        return 0; /* DC: bound the unchecked PS2 copy. */
    return ps2_func_21BC30(res, entries, 0x14, bytes, 0);
}

static uint32_t entry_u32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

int ps2_func_188CF0(const ps2_campaign_info_t *info, int scenario) {
    const uint8_t *e;
    const ps2_resource_t *res;
    uint32_t size, offset;

    if(scenario < 0 || (uint32_t)scenario >= info->count)
        return -1;
    e = info->entries + (size_t)scenario * PS2_CAMPAIGN_ENTRY_SIZE;
    size = entry_u32(e);
    offset = entry_u32(e + 4);
    res = ps2_campaign_resource(info->resource);
    if(res == NULL || !ps2_func_21BC30(res, g_staging, offset, size, 1))
        return -1;
    return ps2_func_219FB0(g_staging + (offset & 0x7FFu), size, 0, 0);
}

const char *ps2_func_188DB0(const ps2_campaign_info_t *info) {
    return info->name;
}

uint32_t ps2_func_188DC0(const ps2_campaign_info_t *info) {
    return info->count;
}

const char *ps2_func_188DD0(const ps2_campaign_info_t *info, int scenario) {
    return (const char *)info->entries + (size_t)scenario * PS2_CAMPAIGN_ENTRY_SIZE + 8;
}

void ps2_func_342820(ps2_campaign_record_t *rec) {
    rec->name[0] = '\0'; /* strcpy from the empty string at 0x4D5668. */
    rec->current = 0;
    rec->count = 0;
    rec->unlocked = 0;
    memset(rec->status, 0, sizeof(rec->status));
    rec->info = NULL;
}

static void copy_info_name(char dst[16], const ps2_campaign_info_t *info) {
    /* strcpy on PS2; DC: bounded to the 12-byte field. */
    size_t n = 0;
    while(n < sizeof(info->name) && info->name[n] != '\0')
        ++n;
    memcpy(dst, info->name, n);
    dst[n] = '\0';
}

void ps2_func_342900(ps2_campaign_record_t *rec, const ps2_campaign_info_t *info) {
    rec->info = info;
    copy_info_name(rec->name, info);
    rec->count = (int32_t)ps2_func_188DC0(info);
    if(rec->count > 0) {
        rec->current = 0;
        rec->unlocked = 0;
        rec->status[0] = 2;
    }
}

int ps2_func_342B30(const char *a, const char *b) {
    return strcmp(a, b) == 0;
}

void ps2_func_3429E0(ps2_campaign_record_t *rec, const ps2_campaign_info_t *infos, int count) {
    int i;
    char name[16];
    rec->info = NULL;
    for(i = 0; i < count; ++i) {
        copy_info_name(name, &infos[i]);
        if(ps2_func_342B30(rec->name, name)) {
            rec->info = &infos[i];
            rec->count = (int32_t)ps2_func_188DC0(&infos[i]);
        }
    }
    if(rec->unlocked >= rec->count)
        rec->unlocked = rec->count - 1;
    if(rec->current > rec->unlocked)
        rec->current = rec->unlocked;
}

static int status_at(const ps2_campaign_record_t *rec, int index) {
    /* DC: status[] has 7 bytes; the PS2 reads beyond them unchecked. */
    return index >= 0 && index < PS2_CAMPAIGN_MAX_STATUS ? rec->status[index] : 0;
}

int ps2_func_342AB0(ps2_campaign_record_t *rec, int index, int force) {
    if(force) {
        if(index < rec->count) {
            rec->current = index;
            return 1;
        }
        return 0;
    }
    if(index >= rec->count || status_at(rec, index) == 0)
        return 0;
    rec->current = index < rec->unlocked ? index : rec->unlocked;
    return 1;
}

void ps2_campaign_free_list(char **list, int count) {
    int i;
    if(list == NULL)
        return;
    for(i = 0; i < count; ++i)
        free(list[i]);
    free(list);
}

/* func_1EB840: replace *slot with a calloc'd copy of src. */
static int assign_string(char **slot, const char *src) {
    size_t len = strlen(src);
    free(*slot);
    *slot = calloc(len + 1, 1);
    if(*slot == NULL)
        return 0;
    memcpy(*slot, src, len);
    return 1;
}

int ps2_func_342B60(const ps2_campaign_record_t *rec, char ***list, int *current) {
    int i, n;
    if(rec->info == NULL) {
        *current = -1;
        return -1;
    }
    n = rec->unlocked + 1;
    *list = calloc((size_t)n, sizeof(char *));
    if(*list == NULL)
        return -1; /* DC: allocation failure surfaced. */
    for(i = 0; i < n; ++i) {
        if(!assign_string(&(*list)[i], ps2_func_188DD0(rec->info, i))) {
            ps2_campaign_free_list(*list, n);
            *list = NULL;
            return -1;
        }
    }
    *current = rec->current;
    return n;
}

int ps2_func_342C20(const ps2_campaign_record_t *rec) {
    return rec->current;
}

void ps2_func_342C30(ps2_campaign_record_t *rec) {
    if(rec->current < 0)
        return;
    if(rec->current < PS2_CAMPAIGN_MAX_STATUS)
        rec->status[rec->current] = 1;
    if(!(rec->current < rec->unlocked)) {
        rec->unlocked = rec->current + 1;
        ps2_func_342AB0(rec, rec->unlocked, 0);
    }
    if(rec->unlocked >= rec->count)
        rec->unlocked = rec->count - 1;
    else if(status_at(rec, rec->unlocked) == 0 && rec->unlocked < PS2_CAMPAIGN_MAX_STATUS)
        rec->status[rec->unlocked] = 2;
}

int ps2_func_342CD0(const ps2_campaign_record_t *rec, int index) {
    return index >= 0 && index < rec->count && status_at(rec, index) == 1;
}

int ps2_func_342D20(const ps2_campaign_record_t *rec) {
    if(rec->current < 0 || rec->info == NULL)
        return -1;
    return ps2_func_188CF0(rec->info, rec->current);
}

int ps2_func_003322F0(void *self, const ps2_campaign_record_t *rec, int arg,
                      ps2_scenario_reset_t reset, ps2_scenario_body_t body,
                      char version_out[5]) {
    uint8_t word[4];
    int fd, i;

    g_scenario_flag = 0;
    if(reset != NULL)
        reset(self);
    /* func_188480 -> func_3449B0 -> func_343E00 -> func_342D20 */
    fd = ps2_func_342D20(rec);
    if(fd < 0)
        return 0;
    if(ps2_func_226D40(fd, word, sizeof(word)) < 0)
        memset(word, 0, sizeof(word)); /* PS2 compares the stale stack word. */
    if(version_out != NULL) {
        memcpy(version_out, word, 4);
        version_out[4] = '\0';
    }
    for(i = 0; i < 6; ++i) {
        if(memcmp(word, g_scenario_versions[i], 4) == 0)
            break;
    }
    if(i == 6) {
        ps2_func_226BF0(fd);
        return 0;
    }
    /* vt+0x50 owns the fd; it is followed by func_185060 on the world object. */
    if(body != NULL)
        body(self, fd, arg);
    return 1;
}

int ps2_campaign_find_tutorial(const ps2_campaign_info_t *infos, int count) {
    int i;
    char name[16];
    for(i = 0; i < count; ++i) {
        copy_info_name(name, &infos[i]);
        if(strcmp(name, "cam8") == 0)
            return i;
    }
    return -1;
}

/* ---- DC glue (not PS2 code) ---- */

typedef struct {
    ps2_scn_world_t *world;
    const char *version; /* the word func_3322F0 passes as a3 */
    const int32_t *player_slot;
    int loaded;
} try_ctx_t;

static const char *campaign_lookup(int32_t id) {
    return id < 0 ? "" : ps2_ui_string((unsigned)id);
}

static int try_body(void *self, int fd, int arg) {
    try_ctx_t *ctx = self;
    (void)arg;
    /* vt+0x50 = TRIBE func_314710; a2+0x270 maps target to source players. */
    ctx->loaded = ps2_func_314710(ctx->world, fd, ctx->player_slot,
                                  ctx->version, campaign_lookup);
    return ctx->loaded;
}

static ps2_scn_world_t *load_scenario(ps2_campaign_record_t *rec, int index,
                                     const int32_t *player_slot, char version[5],
                                     char *msg, size_t msg_size) {
    try_ctx_t ctx;
    version[0] = '\0';
    if(msg == NULL || msg_size == 0) {
        fprintf(stderr, "ps2 campaign: missing scenario status output\n");
        return NULL;
    }
    /* 255BF0 forces it: the menu only shows what can be played, and it shows
     * the seven missions of William Wallace from the first day. */
    if(rec == NULL || rec->info == NULL || !ps2_func_342AB0(rec, index, 1)) {
        snprintf(msg, msg_size, "Escenario bloqueado (func_342AB0)");
        return NULL;
    }
    ctx.world = calloc(1, sizeof(*ctx.world));
    ctx.version = version;
    ctx.player_slot = player_slot;
    ctx.loaded = 0;
    if(ctx.world == NULL) {
        snprintf(msg, msg_size, "Sin memoria");
        fprintf(stderr, "ps2 campaign: scenario allocation failed\n");
        return NULL;
    }
    if(!ps2_func_003322F0(&ctx, rec, 0, NULL, try_body, version)) {
        snprintf(msg, msg_size, "%s v'%s' rechazada",
                 ps2_func_188DD0(rec->info, rec->current), version);
        free(ctx.world);
        return NULL;
    }
    if(!ctx.loaded) {
        snprintf(msg, msg_size, "%s v%s lectura fallida",
                 ps2_func_188DD0(rec->info, rec->current), version);
        ps2_scn_world_release(ctx.world);
        free(ctx.world);
        return NULL;
    }
    return ctx.world;
}

int ps2_campaign_try_scenario(ps2_campaign_record_t *rec, int index,
                              char *msg, size_t msg_size) {
    char version[5];
    ps2_scn_world_t *world = load_scenario(rec, index, NULL, version, msg, msg_size);
    int units = 0, i;
    if(world == NULL)
        return 0;
    for(i = 0; i < PS2_SCN_MAX_PLAYERS; ++i)
        units += world->player[i].unit_count;
    snprintf(msg, msg_size, "%s v%s OK %dx%d %du %dt",
             ps2_func_188DD0(rec->info, rec->current), version,
             (int)world->map.width, (int)world->map.height, units,
             (int)world->triggers.count);
    ps2_scn_world_release(world);
    free(world);
    return 1;
}

int ps2_campaign_session_compact_definitions(ps2_campaign_session_t *session) {
    genie_unit_t *pool;
    size_t count = 0;
    if(session == NULL || session->compact_definitions != NULL)
        return -1;
    /* Two passes over the same comparison: count, then copy and rebind. */
    for(int copy = 0; copy < 2; ++copy) {
        if(copy) {
            pool = malloc((count ? count : 1) * sizeof(*pool));
            if(pool == NULL) {
                fprintf(stderr, "ps2 campaign: unit definition pool allocation failed\n");
                return -1;
            }
            session->compact_definitions = pool;
            count = 0;
        }
        for(unsigned id = 0; id < PS2_OBJECT_MASTER_LIMIT; ++id) {
            const genie_unit_t *kept[GENIE_CIV_COUNT] = {0};
            for(unsigned c = 0; c < GENIE_CIV_COUNT; ++c) {
                ps2_object_civ_t *civ = session->civilizations[c];
                genie_unit_t *unit;
                unsigned other;
                if(civ == NULL || civ->masters.master[id] == NULL)
                    continue;
                unit = &civ->unit_definitions[id];
                /* The masters own copies of these archive spans. */
                unit->attack_data = unit->armour_data = unit->damage_data = NULL;
                for(other = 0; other < c; ++other)
                    if(kept[other] != NULL &&
                       memcmp(kept[other], unit, sizeof(*unit)) == 0)
                        break;
                if(other < c) {
                    kept[c] = kept[other];
                } else if(copy) {
                    session->compact_definitions[count] = *unit;
                    kept[c] = &session->compact_definitions[count++];
                } else {
                    kept[c] = unit;
                    ++count;
                }
                if(copy)
                    civ->masters.entries[id].genie_def = kept[c];
            }
        }
    }
    for(unsigned c = 0; c < GENIE_CIV_COUNT; ++c) {
        ps2_object_civ_t *civ = session->civilizations[c];
        if(civ == NULL)
            continue;
        free(civ->unit_definitions);
        civ->unit_definitions = NULL;
        free(civ->unit_data);
        civ->unit_data = NULL;
        civ->unit_data_size = 0;
    }
    memset(session->player_unit_definitions, 0, sizeof(session->player_unit_definitions));
    return 0;
}

void ps2_campaign_session_release(ps2_campaign_session_t *session) {
    if(session == NULL)
        return;
    if(session->world != NULL) {
        ps2_scn_world_release(session->world);
        free(session->world);
    }
    for(unsigned i = 0; i < GENIE_CIV_COUNT; ++i)
        ps2_object_civ_release(session->civilizations[i]);
    free(session->compact_definitions);
    ps2_object_task_bank_release(session->commands);
    ps2_graphic_table_release(session->graphics);
    ps2_object_terrain_tables_release(session->terrain_tables);
    free(session);
}

ps2_campaign_session_t *ps2_campaign_session_load_mapped(
    ps2_campaign_record_t *rec, int index, const ps2_los_tables_t *los_tables,
    const int32_t player_slot[PS2_SCN_MAX_PLAYERS], char *msg, size_t msg_size) {
    ps2_campaign_session_t *session;
    int player_setup_pending = 0;
    if(msg == NULL || msg_size == 0) {
        fprintf(stderr, "ps2 campaign: missing native session status output\n");
        return NULL;
    }
    if(los_tables == NULL) {
        snprintf(msg, msg_size, "Faltan tablas LOS originales");
        fprintf(stderr, "ps2 campaign: missing native session LOS tables\n");
        return NULL;
    }
    if(player_slot != NULL) {
        uint16_t used = 0;
        for(int i = 0; i < PS2_SCN_MAX_PLAYERS; ++i) {
            int32_t source = player_slot[i];
            if(source < 0 || source >= PS2_SCN_MAX_PLAYERS ||
               (i == 0 && source != 0) || (used & (1u << source)) != 0) {
                snprintf(msg, msg_size, "Mapa de jugadores nativos sin resolver");
                fprintf(stderr, "ps2 campaign: player map is not a Gaia-preserving permutation\n");
                return NULL;
            }
            used |= (uint16_t)(1u << source);
            player_setup_pending |= source != i;
        }
    }
    session = calloc(1, sizeof(*session));
    if(session == NULL) {
        snprintf(msg, msg_size, "Sin memoria para recursos nativos");
        fprintf(stderr, "ps2 campaign: native session allocation failed\n");
        return NULL;
    }
    session->player_setup_pending = player_setup_pending;
    session->world = load_scenario(rec, index, player_slot, session->version, msg, msg_size);
    if(session->world == NULL)
        goto fail;
    if(session->world->player_count < 1 ||
       session->world->player_count > PS2_SCN_MAX_PLAYERS) {
        snprintf(msg, msg_size, "Numero de jugadores no valido");
        goto fail;
    }
    for(int i = 0; i < PS2_SCN_MAX_PLAYERS; ++i) {
        const ps2_scn_player_t *player = &session->world->player[i];
        int32_t source = player_slot != NULL ? player_slot[i] : i;
        int32_t civ;
        if(player->unit_count < 0 ||
           (unsigned)player->unit_count > UINT32_MAX - session->unit_count) {
            snprintf(msg, msg_size, "Numero de unidades no valido");
            goto fail;
        }
        session->unit_count += (unsigned)player->unit_count;
        if(i != 0 && (!player->present || session->world->scenario.f19B0[source - 1] == 0))
            continue;
        civ = i == 0 ? 0 : session->world->scenario.f1970[source - 1];
        if(civ < 0 || (uint32_t)civ >= GENIE_CIV_COUNT) {
            snprintf(msg, msg_size, "Civilizacion %ld del jugador %d sin resolver",
                     (long)civ, i);
            goto fail;
        }
        if(session->civilizations[civ] == NULL) {
            session->civilizations[civ] = ps2_object_civ_load_archive((int)civ);
            if(session->civilizations[civ] == NULL) {
                snprintf(msg, msg_size, "Error cargando civilizacion %ld", (long)civ);
                goto fail;
            }
            ++session->civilization_count;
        }
        session->player_civ[i] = session->civilizations[civ];
        session->player_unit_definitions[i] =
            session->player_civ[i]->unit_definitions;
    }
    session->graphics = ps2_graphic_table_load_archive();
    if(session->graphics == NULL) {
        snprintf(msg, msg_size, "Error cargando graficos nativos");
        goto fail;
    }
    const ps2_graphic_t *const *graphics = ps2_graphic_table_references(session->graphics);
    session->commands = ps2_object_task_bank_load_archive(graphics, GENIE_MAX_GRAPHICS, NULL, 0);
    if(session->commands == NULL) {
        snprintf(msg, msg_size, "Error cargando comandos nativos");
        goto fail;
    }
    for(unsigned civ = 0; civ < GENIE_CIV_COUNT; ++civ) {
        if(session->civilizations[civ] == NULL)
            continue;
        ps2_object_master_table_t *table = &session->civilizations[civ]->masters;
        for(unsigned slot = 0; slot < PS2_OBJECT_MASTER_LIMIT; ++slot) {
            if(table->master[slot] == NULL)
                continue;
            ps2_object_master_t *master = &table->entries[slot];
            if(ps2_object_master_bind_references(master, graphics, GENIE_MAX_GRAPHICS, NULL, 0) != 1 ||
               (master->type >= GENIE_UNIT_BIRD &&
                ps2_object_master_bind_tasks(master, session->commands) != 1)) {
                snprintf(msg, msg_size, "Error enlazando referencias nativas");
                goto fail;
            }
        }
    }
    session->terrain_tables = ps2_object_terrain_tables_load_archive();
    if(session->terrain_tables == NULL) {
        snprintf(msg, msg_size, "Error cargando tablas de terreno nativas");
        goto fail;
    }
    session->los_tables = los_tables;
    session->campaign_resource = rec->info->resource;
    session->difficulty = 2; /* 184340 */
    session->rules = PS2_RULES_CURRENT;
    session->scenario_index = index;
    snprintf(msg, msg_size, "Nativo %dx%d, %uu, %uciv. Partida pendiente.",
             (int)session->world->map.width, (int)session->world->map.height,
             session->unit_count, session->civilization_count);
    return session;
fail:
    fprintf(stderr, "ps2 campaign: native session: %s\n", msg);
    ps2_campaign_session_release(session);
    return NULL;
}

ps2_campaign_session_t *ps2_campaign_session_load(ps2_campaign_record_t *rec,
                                                  int index,
                                                  const ps2_los_tables_t *los_tables,
                                                  char *msg, size_t msg_size) {
    return ps2_campaign_session_load_mapped(rec, index, los_tables, NULL, msg, msg_size);
}
