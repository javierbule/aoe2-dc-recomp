#include "ps2_technology.h"
#include "ps2_math.h"
#include "ps2_tribe.h"
#include "ps2_sprite.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(ps2_technology_state_t) == 16, "original stride16");
_Static_assert(sizeof(ps2_technology_command_t) == 12, "original stride12");
_Static_assert(sizeof(ps2_technology_attack_t) == 4, "original attack stride4");

static int technology_error(const char *message) {
    fprintf(stderr, "ps2_technology: %s\n", message);
    return -1;
}

static int16_t half(uint32_t value) {
    return value & 0x8000u ? (int16_t)((int32_t)(value & 0xFFFFu) - 65536) :
                            (int16_t)(value & 0xFFFFu);
}

static uint16_t technology_le16(const uint8_t *data) {
    return (uint16_t)(data[0] | (uint16_t)data[1] << 8);
}

static uint32_t technology_le32(const uint8_t *data) {
    return technology_le16(data) | (uint32_t)technology_le16(data + 2) << 16;
}

int ps2_technology_parse_definitions(const uint8_t *data, size_t size,
                     ps2_technology_definition_t *records, size_t capacity,
                     int16_t *count) {
    enum { fixed_bytes = 62 };
    if(data == NULL || records == NULL || count == NULL || size < 2)
        return technology_error("invalid entry 165 definition data");
    uint16_t n = technology_le16(data);
    if(n > 0x6B00u / sizeof(*records) || n > capacity || n > (size - 2) / fixed_bytes)
        return technology_error("entry 165 definition count out of bounds");
    size_t off = 2;
    for(size_t i = 0; i < n; ++i) {
        if(size - off < fixed_bytes)
            return technology_error("truncated entry 165 definition");
        const uint8_t *raw = data + off;
        uint16_t name_bytes = technology_le16(raw + 60);
        if(name_bytes > size - off - fixed_bytes)
            return technology_error("truncated entry 165 name");
        uint8_t *dst = records[i].bytes;
        memset(dst, 0, sizeof(records[i].bytes));
        memcpy(dst + 0x04, raw, 12);
        for(size_t k = 0; k < 3; ++k) {
            memcpy(dst + 0x14 + 2 * k, raw + 12 + 5 * k, 2);
            memcpy(dst + 0x1A + 2 * k, raw + 14 + 5 * k, 2);
            dst[0x3C + k] = raw[16 + 5 * k];
        }
        memcpy(dst + 0x10, raw + 27, 4);
        memcpy(dst + 0x34, raw + 31, 8);
        memcpy(dst + 0x20, raw + 39, 8);
        dst[0x3F] = raw[47];
        memcpy(dst + 0x28, raw + 48, 12);
        if(i == 0x17Du) {
            /* The PS2 loader patches the Chinese TC bonus prerequisite. */
            dst[0x04] = 102; dst[0x05] = 0;
            dst[0x10] = 1; dst[0x11] = 0;
        }
        off += fixed_bytes + name_bytes;
    }
    if(off != size)
        return technology_error("unexpected bytes after entry 165 definitions");
    *count = (int16_t)n;
    return 1;
}

int ps2_technology_parse_effects(const uint8_t *data, size_t size,
                     ps2_technology_effect_record_t *records, size_t capacity,
                     ps2_technology_command_t *commands, size_t command_capacity,
                     int32_t *count) {
    enum { header_bytes = 33, command_bytes = 11 };
    if(data == NULL || records == NULL || commands == NULL || count == NULL || size < 4)
        return technology_error("invalid entry 166 effect data");
    uint32_t n = technology_le32(data);
    if(n > INT32_MAX || n > capacity || n > (size - 4) / header_bytes)
        return technology_error("entry 166 effect count out of bounds");
    size_t off = 4, used = 0;
    for(uint32_t i = 0; i < n; ++i) {
        if(size - off < header_bytes)
            return technology_error("truncated entry 166 effect");
        uint16_t len = technology_le16(data + off + 31);
        off += header_bytes;
        if(len > INT16_MAX || len > command_capacity - used ||
           len > (size - off) / command_bytes)
            return technology_error("entry 166 command count out of bounds");
        records[i].count = (int16_t)len;
        records[i].commands = len != 0 ? commands + used : NULL;
        for(uint16_t j = 0; j < len; ++j, off += command_bytes) {
            const uint8_t *raw = data + off;
            ps2_technology_command_t *cmd = &commands[used++];
            uint32_t bits = technology_le32(raw + 7);
            cmd->opcode = raw[0];
            cmd->reserved = 0;
            cmd->unit = half(technology_le16(raw + 1));
            cmd->unit_class = half(technology_le16(raw + 3));
            cmd->attribute = technology_le16(raw + 5);
            memcpy(&cmd->value, &bits, sizeof(bits));
            if(i == 0x17Bu)
                cmd->attribute = 104;
            if(cmd->attribute == 12 &&
               (i == 0x14Fu || (i >= 0xC0u && i <= 0xC2u &&
                (cmd->unit == 109 || cmd->unit == 71 ||
                 cmd->unit == 141 || cmd->unit == 142))))
                cmd->value = 0.0f;
        }
    }
    if(off != size)
        return technology_error("unexpected bytes after entry 166 effects");
    *count = (int32_t)n;
    return 1;
}

static void copy_base_members(ps2_object_master_t *self,
                               const ps2_object_master_t *source) {
#define COPY(field) memcpy(&self->field, &source->field, sizeof(self->field))
    COPY(f01); COPY(elevation_mode); COPY(f03);
    COPY(f04); COPY(f06); COPY(id); COPY(base_id); COPY(f0C); COPY(unit_class);
    COPY(standing_graphic); COPY(secondary_graphic); COPY(dying_graphic);
    COPY(los); COPY(size_x); COPY(size_y); COPY(size_z);
    COPY(f2C); COPY(creation_sound); COPY(f34); COPY(f38);
    COPY(f3C); COPY(hitpoints); COPY(f40); COPY(f41); COPY(f42); COPY(f43);
    COPY(f44); COPY(f46); COPY(f48); COPY(f4A); COPY(f4C); COPY(f50);
    COPY(f54); COPY(f56); COPY(f57); COPY(terrain_effect_id);
    for(unsigned i = 0; i < 3; ++i) {
        COPY(storage[i].id); COPY(storage[i].amount); COPY(storage[i].mode);
    }
    COPY(f6C); COPY(f73); COPY(f74); COPY(f75); COPY(f76); COPY(f77); COPY(f78);
    COPY(f81); COPY(obstruction_kind); COPY(obstruction_category); COPY(f84); COPY(f88);
    COPY(f8C); COPY(f90); COPY(f91); COPY(f92); COPY(f93);
    COPY(f94); COPY(f98); COPY(f9C);
    /* Serialized lookup keys accompany their loaded native references. */
    COPY(standing_graphic_id); COPY(secondary_graphic_id); COPY(dying_graphic_id);
    COPY(creation_sound_id); COPY(f2C_id); COPY(f34_id); COPY(f38_id);
#undef COPY
}

int ps2_func_1C5B50(ps2_object_master_t *self, const ps2_object_master_t *source,
                   ps2_object_damage_graphic_t *damage, size_t capacity) {
    uint8_t count;
    if(self == NULL || source == NULL || self == source)
        return technology_error("base master construction requires distinct masters");
    count = source->damage_count;
    if(count != 0) {
        uintptr_t destination, origin;
        size_t bytes = (size_t)count * sizeof(*damage);
        if(source->damage_graphics == NULL || count > source->damage_capacity ||
           damage == NULL || count > capacity)
            return technology_error("missing independent base master damage storage");
        destination = (uintptr_t)damage;
        origin = (uintptr_t)source->damage_graphics;
        if((destination <= origin ? origin - destination : destination - origin) < bytes)
            return technology_error("base master damage storage overlaps source entries");
    }
    copy_base_members(self, source);
    self->type = 10;
    self->base_id = self->id;
    self->f0C = self->id;
    self->damage_count = count;
    self->damage_graphics = count != 0 ? damage : NULL;
    self->damage_capacity = count != 0 ? capacity : 0;
    for(unsigned i = 0; i < count; ++i) {
        damage[i].graphic = source->damage_graphics[i].graphic;
        damage[i].graphic_id = source->damage_graphics[i].graphic_id;
        damage[i].f04 = source->damage_graphics[i].f04;
        damage[i].f05 = source->damage_graphics[i].f05;
    }
    return 1;
}

int ps2_func_1C57C0(ps2_object_master_t *self, float period) {
    if(self == NULL)
        return technology_error("missing native turn-period master");
    memcpy(&self->fC0, &period, sizeof(period));
    self->fC4 = period == 0.0f ? FLT_MAX : 6.283185482025146484375f / period;
    return 1;
}

int ps2_func_1C5700(ps2_object_master_t *self, int32_t *initialized) {
    if(self == NULL || initialized == NULL)
        return technology_error("missing native motion initialization fields");
    if(self->fB0 == 0.0f) {
        self->fBC = self->fC4 = FLT_MAX;
        self->fC0 = 0.0f;
        *initialized = 0;
    } else if(self->walking_graphic == NULL) {
        *initialized = 0;
    } else {
        float period = (float)self->walking_graphic->angles * self->fB0;
        if(ps2_func_1C57C0(self, period) != 1)
            return -1;
        memcpy(&self->fBC, &self->fC4, sizeof(self->fBC));
        *initialized = 1;
    }
    return 1;
}

static void copy_motion_members(ps2_object_master_t *self,
                                 const ps2_object_master_t *source) {
    self->walking_graphic = source->walking_graphic;
    self->secondary_walking_graphic = source->secondary_walking_graphic;
    memcpy(&self->fB0, &source->fB0, sizeof(self->fB0));
    self->trail_master_id = source->trail_master_id;
    self->trail_mode = source->trail_mode;
    memcpy(&self->trail_spacing, &source->trail_spacing, sizeof(self->trail_spacing));
    self->walking_graphic_id = source->walking_graphic_id;
    self->secondary_walking_graphic_id = source->secondary_walking_graphic_id;
}

static void copy_task_members(ps2_object_master_t *self,
                               const ps2_object_master_t *source) {
    self->fCC = source->fCC;
    memcpy(&self->fD0, &source->fD0, sizeof(self->fD0));
    memcpy(&self->fD4, &source->fD4, sizeof(self->fD4));
    self->fD8 = source->fD8;
    self->fDA = source->fDA;
    self->fCE = source->fCE;
    self->fDC = source->fDC;
    self->fE0 = source->fE0;
    self->tasks = source->tasks;
    self->fDC_id = source->fDC_id;
    self->fE0_id = source->fE0_id;
}

static void copy_combat_members(ps2_object_master_t *self,
                                 const ps2_object_master_t *source) {
#define COPY(field) memcpy(&self->field, &source->field, sizeof(self->field))
    COPY(attack_graphic); COPY(attack_graphic_id); COPY(fE8); COPY(fE9);
    COPY(fF6); COPY(fF8); COPY(fFC); COPY(f100);
    COPY(f104); COPY(f106); COPY(f108); COPY(weapon_offset); COPY(f118);
    COPY(f11C); COPY(f11E); COPY(f120); COPY(f124); COPY(f128);
#undef COPY
}

static void copy_tribe_members(ps2_object_master_t *self,
                                const ps2_object_master_t *source) {
#define COPY(field) memcpy(&self->field, &source->field, sizeof(self->field))
    for(unsigned i = 0; i < 3; ++i) {
        COPY(costs[i].id); COPY(costs[i].amount); COPY(costs[i].mode);
        COPY(cost_reserved[i]);
    }
    COPY(build_time); COPY(train_location); COPY(f144); COPY(f142);
    COPY(f148); COPY(f145); COPY(f14C); COPY(f150); COPY(f154);
    COPY(f158); COPY(f15C); COPY(f160); COPY(f164); COPY(f164_id);
#undef COPY
}

static void copy_building_members(ps2_object_master_t *self,
                                   const ps2_object_master_t *source) {
#define COPY(field) memcpy(&self->field, &source->field, sizeof(self->field))
    COPY(construction_graphic); COPY(construction_graphic_id);
    COPY(f1B0); COPY(f170); COPY(f1B1); COPY(f172); COPY(f174); COPY(f176);
    COPY(f178); COPY(f180); COPY(f190); COPY(f1A0); COPY(f1A2);
    COPY(f1A4); COPY(f1A4_id); COPY(building_sound); COPY(building_sound_id);
    COPY(f1A8); COPY(f1AC); COPY(f1B2);
#undef COPY
}

int ps2_func_1C2C60(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    if(storage == NULL)
        return technology_error("missing master clone storage");
    if(ps2_func_1C5B50(self, source, storage->damage, storage->damage_capacity) != 1)
        return -1;
    self->type = 20;
    memcpy(&self->speed, &source->speed, sizeof(self->speed));
    return 1;
}

int ps2_func_1C47A0(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    if(ps2_func_1C2C60(self, source, storage) != 1)
        return -1;
    self->type = 25;
    self->f57 = 3;
    return 1;
}

int ps2_func_1C52B0(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    int32_t initialized;
    if(ps2_func_1C2C60(self, source, storage) != 1)
        return -1;
    self->type = 30;
    copy_motion_members(self, source);
    self->fBC = self->fC4 = FLT_MAX;
    self->fC0 = 0.0f;
    return ps2_func_1C5700(self, &initialized);
}

int ps2_func_1C2220(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    if(ps2_func_1C52B0(self, source, storage) != 1)
        return -1;
    self->type = 40;
    copy_task_members(self, source);
    return 1;
}

static int independent_attributes(const ps2_technology_attack_t *destination,
                                    size_t capacity,
                                    const ps2_technology_attack_t *source,
                                    size_t source_capacity, int16_t count) {
    uintptr_t a, b;
    if(count < 1)
        return 1;
    if(destination == NULL || source == NULL ||
       (size_t)count > capacity || (size_t)count > source_capacity)
        return technology_error("missing independent combat attribute storage");
    a = (uintptr_t)destination;
    b = (uintptr_t)source;
    if((a <= b ? b - a : a - b) < (size_t)count * sizeof(*source))
        return technology_error("combat attribute storage overlaps source records");
    return 1;
}

int ps2_func_1C3220(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    if(self == NULL || source == NULL || storage == NULL || !source->native_attributes)
        return technology_error("missing complete native combat clone fields");
    if(independent_attributes(storage->attacks, storage->attack_capacity, source->attacks,
                               source->attack_capacity, source->attack_count) != 1 ||
       independent_attributes(storage->armor, storage->armor_capacity, source->armor,
                               source->armor_capacity, source->armor_count) != 1)
        return -1;
    if(source->attack_count > 0 && source->armor_count > 0) {
        uintptr_t a = (uintptr_t)storage->attacks, b = (uintptr_t)storage->armor;
        if(a <= b ? b - a < (size_t)source->attack_count * sizeof(*storage->attacks) :
                    a - b < (size_t)source->armor_count * sizeof(*storage->armor))
            return technology_error("attack and armor clone buffers overlap");
    }
    if(ps2_func_1C2220(self, source, storage) != 1)
        return -1;
    self->type = 50;
    copy_combat_members(self, source);
    self->native_attributes = 1;
    self->attack_count = source->attack_count;
    self->armor_count = source->armor_count;
    self->attacks = source->attack_count > 0 ? storage->attacks : NULL;
    self->armor = source->armor_count > 0 ? storage->armor : NULL;
    self->attack_capacity = source->attack_count > 0 ? storage->attack_capacity : 0;
    self->armor_capacity = source->armor_count > 0 ? storage->armor_capacity : 0;
    if(self->attack_count > 0)
        memcpy(self->attacks, source->attacks, (size_t)self->attack_count * sizeof(*self->attacks));
    if(self->armor_count > 0)
        memcpy(self->armor, source->armor, (size_t)self->armor_count * sizeof(*self->armor));
    return 1;
}

int ps2_func_1C4B80(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    if(ps2_func_1C3220(self, source, storage) != 1)
        return -1;
    self->type = 60;
    self->f12C = source->f12C;
    self->f12D = source->f12D;
    self->f12E = source->f12E;
    memcpy(&self->f130, &source->f130, sizeof(self->f130));
    return 1;
}

int ps2_func_2D6F60(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    if(ps2_func_1C3220(self, source, storage) != 1)
        return -1;
    self->type = 70;
    copy_tribe_members(self, source);
    return 1;
}

int ps2_func_2D53B0(ps2_object_master_t *self, const ps2_object_master_t *source,
                   const ps2_technology_master_clone_storage_t *storage) {
    if(ps2_func_2D6F60(self, source, storage) != 1)
        return -1;
    self->type = 80;
    copy_building_members(self, source);
    return 1;
}

int ps2_func_1C6C20(ps2_object_master_t *self, ps2_object_master_t *source) {
    int16_t id, upgrade_id, unit_class;
    uint8_t flag, enabled, locked;
    uint32_t f8C;
    if(self == NULL || source == NULL)
        return technology_error("missing complete base master copy input");
    id = self->id;
    upgrade_id = self->f0C;
    unit_class = self->unit_class;
    flag = self->f41;
    enabled = self->f42;
    locked = self->f43;
    f8C = self->f8C;
    if(self != source) {
        copy_base_members(self, source);
#define COPY(field) memcpy(&self->field, &source->field, sizeof(self->field))
        COPY(type); COPY(padding79); COPY(damage_graphics); COPY(damage_count);
        COPY(base_methods);
        /* Lookup keys/capacity and factory capabilities accompany their
         * native references. They are not another copy of base payload. */
        COPY(damage_capacity); COPY(create); COPY(create_ghost);
        COPY(motion_limit_58); COPY(motion_limit_5C); COPY(turn_rate);
#undef COPY
    }
    self->f41 = flag;
    source->f41 = 1;
    if(self->damage_count != 0) {
        if(self->damage_graphics == NULL || source->damage_graphics == NULL ||
           self->damage_count > self->damage_capacity ||
           self->damage_count > source->damage_capacity)
            return technology_error("missing complete base master damage entries");
        for(unsigned i = 0; i < self->damage_count; ++i) {
            self->damage_graphics[i].graphic = source->damage_graphics[i].graphic;
            self->damage_graphics[i].f04 = source->damage_graphics[i].f04;
            self->damage_graphics[i].f05 = source->damage_graphics[i].f05;
        }
    } else {
        self->damage_graphics = NULL;
        self->damage_capacity = 0;
    }
    self->id = id;
    self->f0C = upgrade_id;
    self->unit_class = unit_class;
    self->f42 = enabled;
    self->f43 = locked;
    self->f8C = f8C;
    source->f0C = self->id;
    return 1;
}

int ps2_func_1C2ED0(ps2_object_master_t *self, ps2_object_master_t *source) {
    if(ps2_func_1C6C20(self, source) != 1)
        return -1;
    memcpy(&self->speed, &source->speed, sizeof(self->speed));
    return 1;
}

int ps2_func_1C49E0(ps2_object_master_t *self, ps2_object_master_t *source) {
    return ps2_func_1C2ED0(self, source);
}

int ps2_func_1C5850(ps2_object_master_t *self, ps2_object_master_t *source) {
    if(ps2_func_1C2ED0(self, source) != 1)
        return -1;
    copy_motion_members(self, source);
    return 1;
}

int ps2_func_1C2740(ps2_object_master_t *self, ps2_object_master_t *source) {
    if(ps2_func_1C5850(self, source) != 1)
        return -1;
    copy_task_members(self, source);
    return 1;
}

int ps2_func_1C39F0(ps2_object_master_t *self, ps2_object_master_t *source) {
    ps2_technology_attack_t *attacks = NULL, *armor = NULL;
    if(self == NULL || source == NULL || self == source || !source->native_attributes)
        return technology_error("invalid native combat upgrade copy");
    if((source->attack_count > 0 && (source->attacks == NULL ||
       (size_t)source->attack_count > source->attack_capacity)) ||
       (source->armor_count > 0 && (source->armor == NULL ||
       (size_t)source->armor_count > source->armor_capacity)))
        return technology_error("missing native upgrade attribute records");
    if(source->attack_count > 0)
        attacks = malloc((size_t)source->attack_count * sizeof(*attacks));
    if(source->armor_count > 0)
        armor = malloc((size_t)source->armor_count * sizeof(*armor));
    if((source->attack_count > 0 && attacks == NULL) ||
       (source->armor_count > 0 && armor == NULL)) {
        free(attacks); free(armor);
        return technology_error("native upgrade attribute allocation failed");
    }
    if(attacks != NULL)
        memcpy(attacks, source->attacks, (size_t)source->attack_count * sizeof(*attacks));
    if(armor != NULL)
        memcpy(armor, source->armor, (size_t)source->armor_count * sizeof(*armor));
    if(ps2_func_1C2740(self, source) != 1) {
        free(attacks); free(armor);
        return -1;
    }
    if(self->dynamic_attributes) {
        free(self->attacks); free(self->armor);
    }
    self->attacks = attacks; self->armor = armor;
    self->attack_count = source->attack_count; self->armor_count = source->armor_count;
    self->attack_capacity = source->attack_count > 0 ? (size_t)source->attack_count : 0;
    self->armor_capacity = source->armor_count > 0 ? (size_t)source->armor_count : 0;
    self->native_attributes = 1;
    self->dynamic_attributes = attacks != NULL || armor != NULL;
    copy_combat_members(self, source);
    self->genie_def = source->genie_def;
    return 1;
}

int ps2_func_1C4E50(ps2_object_master_t *self, ps2_object_master_t *source) {
    if(ps2_func_1C39F0(self, source) != 1)
        return -1;
    self->f12C = source->f12C; self->f12D = source->f12D; self->f12E = source->f12E;
    memcpy(&self->f130, &source->f130, sizeof(self->f130));
    return 1;
}

int ps2_func_2D75E0(ps2_object_master_t *self, ps2_object_master_t *source) {
    if(ps2_func_1C39F0(self, source) != 1)
        return -1;
    copy_tribe_members(self, source);
    return 1;
}

int ps2_func_2D5950(ps2_object_master_t *self, ps2_object_master_t *source) {
    if(ps2_func_2D75E0(self, source) != 1)
        return -1;
    copy_building_members(self, source);
    return 1;
}

static int upgrade_master_copy(ps2_object_master_t *self, ps2_object_master_t *source) {
    switch(self->type) {
    case 10: return ps2_func_1C6C20(self, source);
    case 20: return ps2_func_1C2ED0(self, source);
    case 25: return ps2_func_1C49E0(self, source);
    case 30: return ps2_func_1C5850(self, source);
    case 40: return ps2_func_1C2740(self, source);
    case 50: return ps2_func_1C39F0(self, source);
    case 60: return ps2_func_1C4E50(self, source);
    case 70: return ps2_func_2D75E0(self, source);
    case 80: return ps2_func_2D5950(self, source);
    default: return technology_error("unported native upgrade copy family");
    }
}

int ps2_func_2056E0(ps2_object_player_t *self, int16_t from_id, int16_t to_id,
                   const ps2_technology_player_upgrade_view_t *view) {
    ps2_object_master_t *from, *to;
    int16_t index, count_a, count_b;
    if(self == NULL || view == NULL || view->masters == NULL || self->master == NULL ||
       from_id < 0 || to_id < 0 || (size_t)from_id >= self->master_count ||
       (size_t)to_id >= self->master_count || self->master_count > PS2_OBJECT_MASTER_LIMIT)
        return technology_error("invalid native player upgrade binding");
    if(self->master[from_id] == NULL || self->master[to_id] == NULL)
        return 1;
    from = ps2_object_master_table_entry(view->masters, from_id);
    to = ps2_object_master_table_entry(view->masters, to_id);
    if(from == NULL || to == NULL || self->master[from_id] != from || self->master[to_id] != to || from == to ||
       (from->type != to->type && !(from->type == 20 && to->type == 25) &&
        !(from->type == 25 && to->type == 20)))
        return technology_error("mismatched native player upgrade identities/families");
    ps2_object_list_t *lists[] = {&self->objects, &self->flag1_objects};
    for(unsigned list = 0; list < 2; ++list) {
        if(lists[list]->count < 0 || lists[list]->count > lists[list]->capacity ||
           (lists[list]->count > 0 && lists[list]->items == NULL))
            return technology_error("invalid native player upgrade object list");
        for(int i = 0; i < lists[list]->count; ++i) {
            ps2_object_t *object = lists[list]->items[i];
            if(object == NULL)
                return technology_error("missing native player upgrade object");
            if(object->master != from)
                continue;
            /* vt+6C, not vt+68: the object keeps `from`, whose table entry
             * receives the data of `to` below. */
            if(object->vtable == NULL || object->vtable->upgrade_master == NULL)
                return technology_error("unbound native object type-upgrade method");
            if(object->vtable->upgrade_master(object, to, view->queue) < 0)
                return -1;
        }
    }
    index = from->f77 == 2 || from->f77 == 10 ? from_id : from->base_id;
    if(index < 0 || index >= PS2_OBJECT_MASTER_LIMIT)
        return technology_error("native upgrade count index outside backing");
    count_a = self->counts_a.by_id[index];
    count_b = self->counts_b.by_id[index];
    if(count_a > 0 && ps2_func_207AB0(self, from_id, -(int32_t)count_a) < 0)
        return -1;
    if(count_b > 0 && ps2_func_207C30(self, from_id, -(int32_t)count_b) < 0)
        return -1;
    if(upgrade_master_copy(from, to) != 1)
        return -1;
    if(count_a > 0 && ps2_func_207AB0(self, from_id, count_a) < 0)
        return -1;
    if(count_b > 0 && ps2_func_207C30(self, from_id, count_b) < 0)
        return -1;
    return 1;
}

static int upgrade_cargo_fields(ps2_object_player_t *self,
                                 const ps2_technology_player_upgrade_view_t *view) {
    if(view->cargo_records == NULL || view->cargo_attacks == NULL ||
       view->cargo_capacity < self->master_count)
        return technology_error("missing native upgrade cargo field backing");
    for(size_t i = 0; i < self->master_count; ++i) {
        ps2_technology_cargo_master_t *fields = &view->cargo_records[i];
        const ps2_object_master_t *master = self->master[i];
        memset(fields, 0, sizeof(*fields));
        view->cargo_attacks[i] = master != NULL ? master->attacks : NULL;
        if(master == NULL) continue;
        fields->identity = master;
        fields->fF8 = &master->fF8; fields->f100 = &master->f100; fields->f158 = &master->f158;
        fields->fF4 = &master->attack_count; fields->fF0 = &view->cargo_attacks[i];
        fields->attack_capacity = master->attack_capacity;
    }
    return 1;
}

int ps2_func_2E4140(ps2_object_player_t *self, int16_t from_id, int16_t to_id,
                   const ps2_technology_player_upgrade_view_t *view) {
    ps2_object_t **objects;
    int16_t count;
    if(self == NULL || view == NULL || view->masters == NULL ||
       self->master == NULL ||
       self->master_count > PS2_OBJECT_MASTER_LIMIT ||
       self->objects.count < 0 || self->objects.count > self->objects.capacity ||
       (self->objects.count > 0 && self->objects.items == NULL))
        return technology_error("invalid native TRIBE upgrade object snapshot");
    objects = self->objects.items;
    count = self->objects.count;
    ps2_technology_cargo_view_t cargo = {
        .masters = view->cargo_records, .count = self->master_count, .foreign = 1};
    if(upgrade_cargo_fields(self, view) != 1)
        return -1;
    for(int pass = 0; pass < 2; ++pass) {
        for(int i = 0; i < count; ++i) {
            ps2_object_t *object = objects[i];
            if(object == NULL || object->master == NULL)
                return technology_error("missing native TRIBE upgrade snapshot object");
            if(object->master->type != 70 && object->master->type != 80)
                continue;
            int result = pass == 0 ? ps2_func_278EE0(&cargo, object) :
                                    ps2_func_278FA0(&cargo, object);
            if(result != 1) return -1;
        }
        if(pass == 0) {
            if(ps2_func_2056E0(self, from_id, to_id, view) != 1)
                return -1;
            if(upgrade_cargo_fields(self, view) != 1)
                return -1;
        }
    }
    return 1;
}

static int attribute_float(float *field, float value, unsigned operation) {
    if(field == NULL)
        return technology_error("missing live master float attribute");
    if(operation == 0) *field = value;
    else if(operation == 1) *field = *field + value;
    else *field = *field * value;
    return 1;
}

static int base_master_attribute(const ps2_technology_master_attributes_t *self,
                                 uint32_t attribute, float value,
                                 unsigned operation) {
    int16_t *word;
    int32_t converted;
    float product;
    if(self == NULL)
        return technology_error("missing live master attribute fields");
    switch(attribute & 255u) {
    case 1: return attribute_float(self->f1C, value, operation);
    case 3: return attribute_float(self->f20, value, operation);
    case 4: return attribute_float(self->f24, value, operation);
    case 2:
        if(self->f01 == NULL)
            return technology_error("missing live master byte attribute");
        if(operation == 2) {
            product = (float)*self->f01 * value;
            value = 0.5f + product;
        }
        {
            uint32_t result = ps2_func_1233E0(value);
            if(operation == 1) result += *self->f01;
            *self->f01 = (uint8_t)result;
        }
        return 1;
    case 0:
    case 14:
        word = (attribute & 255u) == 0 ? self->f3E : self->f54;
        if(word == NULL)
            return technology_error("missing live master signed attribute");
        if(operation == 2) {
            product = (float)*word * value;
            value = 0.5f + product;
        }
        converted = ps2_func_123350(value);
        if(operation == 1)
            *word = half((uint32_t)(int32_t)*word + (uint32_t)converted);
        else
            *word = half((uint32_t)converted);
        return 1;
    case 21:
        if(self->f60 == NULL)
            return technology_error("missing live master resource attribute");
        if(operation == 2) {
            product = *self->f60 * value;
            value = 0.5f + product;
        }
        converted = ps2_func_123350(value);
        if(operation == 1)
            *self->f60 = *self->f60 + (float)converted;
        else
            *self->f60 = (float)converted;
        return 1;
    default:
        return 1;
    }
}

int ps2_func_1C6D60(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return base_master_attribute(self, attribute, value, 0);
}

int ps2_func_1C6E40(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return base_master_attribute(self, attribute, value, 1);
}

int ps2_func_1C6F60(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return base_master_attribute(self, attribute, value, 2);
}

static int moving_master_attribute(const ps2_technology_master_attributes_t *self,
                                   uint32_t attribute, float value,
                                   unsigned operation) {
    if(self == NULL)
        return technology_error("missing live moving master attribute fields");
    if((attribute & 255u) == 5)
        return attribute_float(self->fA4, value, operation);
    return base_master_attribute(self, attribute, value, operation);
}

int ps2_func_1C2F10(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return moving_master_attribute(self, attribute, value, 0);
}

int ps2_func_1C2F50(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return moving_master_attribute(self, attribute, value, 1);
}

int ps2_func_1C2F90(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return moving_master_attribute(self, attribute, value, 2);
}

static int animated_master_attribute(const ps2_technology_master_attributes_t *self,
                                     uint32_t attribute, float value,
                                     unsigned operation) {
    if(self == NULL)
        return technology_error("missing live animated master attribute fields");
    if((attribute & 255u) == 6)
        return attribute_float(self->fB0, value, operation);
    return moving_master_attribute(self, attribute, value, operation);
}

int ps2_func_1C58B0(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return animated_master_attribute(self, attribute, value, 0);
}

int ps2_func_1C58F0(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return animated_master_attribute(self, attribute, value, 1);
}

int ps2_func_1C5930(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return animated_master_attribute(self, attribute, value, 2);
}

static int projectile_master_attribute(const ps2_technology_master_attributes_t *self,
                                       uint32_t attribute, float value,
                                       unsigned operation) {
    if(self == NULL)
        return technology_error("missing live projectile master attribute fields");
    if((attribute & 255u) == 13)
        return attribute_float(self->fD4, value, operation);
    if((attribute & 255u) == 23)
        return attribute_float(self->fD0, value, operation);
    return animated_master_attribute(self, attribute, value, operation);
}

int ps2_func_1C27C0(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return projectile_master_attribute(self, attribute, value, 0);
}

int ps2_func_1C2810(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return projectile_master_attribute(self, attribute, value, 1);
}

int ps2_func_1C2870(const ps2_technology_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return projectile_master_attribute(self, attribute, value, 2);
}

static int combat_array_attribute(const ps2_technology_combat_attributes_t *self,
                                   uint32_t attribute, float value,
                                   unsigned operation) {
    ps2_technology_attack_t *const *entries;
    const int16_t *count;
    size_t capacity;
    uint32_t packet = (uint32_t)ps2_func_123350(value) & 0xFFFFu;
    uint32_t selector = packet >> 8, amount = packet & 255u;
    int32_t i;
    if((attribute & 255u) == 8) {
        entries = self->armor;
        count = self->armor_count;
        capacity = self->armor_capacity;
    } else {
        entries = self->attacks;
        count = self->attack_count;
        capacity = self->attack_capacity;
    }
    if(entries == NULL)
        return technology_error("missing live combat array pointer");
    if(*entries == NULL)
        return 1;
    if(count == NULL)
        return technology_error("missing live combat array count");
    /* SET uses a positional index; ADD/MULTIPLY search the first kind. */
    if(operation == 0) {
        if((int32_t)selector < *count) {
            if(selector >= capacity)
                return technology_error("out-of-bounds combat set entry");
            (*entries)[selector].amount = (int16_t)amount;
        }
        return 1;
    }
    for(i = 0; i < *count; ++i) {
        ps2_technology_attack_t *entry;
        if((size_t)i >= capacity)
            return technology_error("out-of-bounds combat search entry");
        entry = &(*entries)[i];
        if(entry->kind == (int32_t)selector) {
            if(operation == 1) {
                entry->amount = half((uint32_t)(int32_t)entry->amount + amount);
            } else {
                float fraction = (float)amount / 100.0f;
                float product = (float)entry->amount * fraction;
                entry->amount = half((uint32_t)ps2_func_123350(0.5f + product));
            }
            return 1;
        }
    }
    return 1;
}

static int combat_master_attribute(const ps2_technology_combat_attributes_t *self,
                                    uint32_t attribute, float value,
                                    unsigned operation) {
    int16_t *word;
    int32_t converted;
    float product;
    if(self == NULL)
        return technology_error("missing live combat master attribute fields");
    switch(attribute & 255u) {
    case 8:
    case 9:
        return combat_array_attribute(self, attribute, value, operation);
    case 10: return attribute_float(self->f100, value, operation);
    case 12: return attribute_float(self->fF8, value, operation);
    case 20: return attribute_float(self->f118, value, operation);
    case 22: return attribute_float(self->fFC, value, operation);
    case 15:
        if(self->fE8 == NULL)
            return technology_error("missing live combat byte attribute");
        if(operation == 2) {
            product = (float)*self->fE8 * value;
            value = 0.5f + product;
        }
        if(operation == 1)
            *self->fE8 = (uint8_t)(*self->fE8 + (uint32_t)ps2_func_123350(value));
        else
            *self->fE8 = (uint8_t)ps2_func_1233E0(value);
        return 1;
    case 11:
    case 16:
    case 18:
        word = (attribute & 255u) == 11 ? self->f106 :
               ((attribute & 255u) == 16 ? self->f104 : self->fF6);
        if(word == NULL)
            return technology_error("missing live combat signed attribute");
        if(operation == 2) {
            product = (float)*word * value;
            value = 0.5f + product;
        }
        if(operation == 0 && (attribute & 255u) == 16) {
            *word = (int16_t)(ps2_func_1233E0(value) & 255u);
            return 1;
        }
        converted = ps2_func_123350(value);
        /* Original ADD attribute18 replaces the value, unlike 11/16. */
        if(operation == 1 && (attribute & 255u) != 18)
            *word = half((uint32_t)(int32_t)*word + (uint32_t)converted);
        else
            *word = half((uint32_t)converted);
        return 1;
    default:
        if(operation == 0) return ps2_func_1C27C0(self->base, attribute, value);
        if(operation == 1) return ps2_func_1C2810(self->base, attribute, value);
        return ps2_func_1C2870(self->base, attribute, value);
    }
}

int ps2_func_1C3B70(const ps2_technology_combat_attributes_t *self,
                   uint32_t attribute, float value) {
    return combat_master_attribute(self, attribute, value, 0);
}

int ps2_func_1C3CB0(const ps2_technology_combat_attributes_t *self,
                   uint32_t attribute, float value) {
    return combat_master_attribute(self, attribute, value, 1);
}

int ps2_func_1C3F00(const ps2_technology_combat_attributes_t *self,
                   uint32_t attribute, float value) {
    return combat_master_attribute(self, attribute, value, 2);
}

static int master_12c_attribute(const ps2_technology_combat_attributes_t *self,
                                uint32_t attribute, float value,
                                unsigned operation) {
    if(self == NULL)
        return technology_error("missing live master+12C attribute fields");
    if((attribute & 255u) == 19) {
        if(self->f12C == NULL)
            return technology_error("missing live master+12C byte");
        *self->f12C = (uint8_t)ps2_func_1233E0(value);
    }
    return combat_master_attribute(self, attribute, value, operation);
}

int ps2_func_1C4EF0(const ps2_technology_combat_attributes_t *self,
                   uint32_t attribute, float value) {
    return master_12c_attribute(self, attribute, value, 0);
}

int ps2_func_1C4F60(const ps2_technology_combat_attributes_t *self,
                   uint32_t attribute, float value) {
    return master_12c_attribute(self, attribute, value, 1);
}

int ps2_func_1C4FD0(const ps2_technology_combat_attributes_t *self,
                   uint32_t attribute, float value) {
    return master_12c_attribute(self, attribute, value, 2);
}

static int tribe_master_attribute(const ps2_technology_tribe_master_attributes_t *self,
                                   uint32_t attribute, float value,
                                   unsigned operation) {
    uint32_t code = attribute & 255u;
    float product;
    int32_t converted;
    if(self == NULL)
        return technology_error("missing live TRIBE master attribute fields");
    if(code == 100 || (code >= 103 && code <= 106)) {
        static const int16_t ids[] = {0, 1, 3, 2};
        int32_t i, id = code == 100 ? -1 : ids[code - 103];
        for(i = 0; i < 3; ++i) {
            const ps2_technology_cost_fields_t *cost = &self->costs[i];
            if(cost->mode == NULL)
                return technology_error("missing live TRIBE cost mode");
            if(*cost->mode == 0)
                continue;
            if(id != -1) {
                if(cost->id == NULL)
                    return technology_error("missing live TRIBE cost resource id");
                if(*cost->id != id)
                    continue;
            }
            if(cost->amount == NULL)
                return technology_error("missing live TRIBE cost amount");
            if(operation == 2) {
                product = (float)*cost->amount * value;
                converted = ps2_func_123350(0.5f + product);
            } else {
                converted = ps2_func_123350(value);
            }
            if(operation == 1)
                *cost->amount = half((uint32_t)(int32_t)*cost->amount +
                                     (uint32_t)converted);
            else
                *cost->amount = half((uint32_t)converted);
        }
        return 1;
    }
    if(code == 101) {
        if(self->f13E == NULL)
            return technology_error("missing live TRIBE build-time attribute");
        if(operation == 2) {
            product = (float)*self->f13E * value;
            value = 0.5f + product;
        }
        converted = ps2_func_123350(value);
        if(operation == 1)
            *self->f13E = half((uint32_t)(int32_t)*self->f13E + (uint32_t)converted);
        else
            *self->f13E = half((uint32_t)converted);
        return 1;
    }
    if(code == 102)
        return attribute_float(self->f148, value, operation);
    if(code == 107) {
        uint32_t result;
        if(self->f145 == NULL)
            return technology_error("missing live TRIBE byte145 attribute");
        if(operation == 2) {
            product = (float)*self->f145 * value;
            value = 0.5f + product;
        }
        result = ps2_func_1233E0(value);
        if(operation == 1) result += *self->f145;
        *self->f145 = (uint8_t)result;
        return 1;
    }
    return combat_master_attribute(self->base, attribute, value, operation);
}

int ps2_func_2D76C0(const ps2_technology_tribe_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return tribe_master_attribute(self, attribute, value, 0);
}

int ps2_func_2D7860(const ps2_technology_tribe_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return tribe_master_attribute(self, attribute, value, 1);
}

int ps2_func_2D7A20(const ps2_technology_tribe_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return tribe_master_attribute(self, attribute, value, 2);
}

static int building_master_attribute(const ps2_technology_tribe_master_attributes_t *self,
                                      uint32_t attribute, float value,
                                      unsigned operation) {
    if(self == NULL)
        return technology_error("missing live building master attribute fields");
    /* Original MULTIPLY is only a tail call: it does not change field170. */
    if((attribute & 255u) == 17 && operation != 2) {
        int32_t converted;
        if(self->f170 == NULL)
            return technology_error("missing live building master field170");
        converted = ps2_func_123350(value);
        if(operation == 1)
            *self->f170 = half((uint32_t)(int32_t)*self->f170 + (uint32_t)converted);
        else
            *self->f170 = half((uint32_t)converted);
    }
    return tribe_master_attribute(self, attribute, value, operation);
}

int ps2_func_2D5A60(const ps2_technology_tribe_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return building_master_attribute(self, attribute, value, 0);
}

int ps2_func_2D5AB0(const ps2_technology_tribe_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return building_master_attribute(self, attribute, value, 1);
}

int ps2_func_2D5B10(const ps2_technology_tribe_master_attributes_t *self,
                   uint32_t attribute, float value) {
    return ps2_func_2D7A20(self, attribute, value);
}

static ps2_object_master_t *native_master_fields(
        ps2_object_master_table_t *table, const ps2_object_master_t *identity) {
    uintptr_t address = (uintptr_t)identity;
    uintptr_t base = table != NULL ? (uintptr_t)table->entries : 0;
    if(table != NULL && table->entries != NULL && identity != NULL && address >= base &&
       (address - base) % sizeof(*identity) == 0) {
        size_t slot = (address - base) / sizeof(*identity);
        /* Every entry of a packed clone is present; a loaded table has holes. */
        if(slot < table->entry_count &&
           (table->entry_count < PS2_OBJECT_MASTER_LIMIT || table->master[slot] == identity))
            return &table->entries[slot];
    }
    technology_error("attribute master identity outside native owner table");
    return NULL;
}

static const ps2_technology_cargo_master_t *cargo_master(
        const ps2_technology_cargo_view_t *view,
        const ps2_object_master_t *master,
        ps2_technology_cargo_master_t *fields,
        const ps2_technology_attack_t **attacks) {
    size_t i;
    if(view != NULL && view->native_table == NULL && view->masters != NULL && master != NULL) {
        for(i = 0; i < view->count; ++i)
            if(view->masters[i].identity == master)
                return &view->masters[i];
    }
    if(view != NULL && (view->native_table != NULL || view->foreign)) {
        /* An ally inside keeps the master of its own player: read it as it is. */
        const ps2_object_master_t *native = master;
        if(native == NULL) {
            technology_error("missing attached-unit master");
            return NULL;
        }
        *attacks = native->attacks;
        *fields = (ps2_technology_cargo_master_t){
            native, &native->fF8, &native->f100, &native->f158,
            &native->attack_count, attacks, native->attack_capacity};
        return fields;
    }
    technology_error("missing live attached-unit master metadata");
    return NULL;
}

static int attack_sum(const ps2_technology_cargo_master_t *master,
                       int include_four, float *sum) {
    int32_t i;
    if(master->fF4 == NULL)
        return technology_error("missing live attack count");
    for(i = 0; i < *master->fF4; ++i) {
        const ps2_technology_attack_t *attack;
        if(master->fF0 == NULL || *master->fF0 == NULL ||
           (size_t)i >= master->attack_capacity)
            return technology_error("missing/out-of-bounds live attack entry");
        attack = &(*master->fF0)[i];
        if(attack->kind == 3 || (include_four && attack->kind == 4))
            *sum = *sum + (float)attack->amount;
    }
    return 1;
}

int ps2_func_2786F0(const ps2_technology_cargo_view_t *view,
                   const ps2_object_t *self, float *result) {
    const ps2_technology_cargo_master_t *master;
    ps2_technology_cargo_master_t fields, target_fields;
    const ps2_technology_attack_t *attacks, *target_attacks;
    float sum = 0.0f, divisor;
    int32_t projectile;
    if(self == NULL || self->master == NULL || result == NULL)
        return technology_error("invalid attached-unit rate object/result");
    master = cargo_master(view, self->master, &fields, &attacks);
    if(master == NULL)
        return -1;
    if(master->f100 == NULL)
        return technology_error("missing live attached-unit rate divisor");
    divisor = *master->f100;
    /* 278704: archers go on even without a reload time. */
    if(divisor <= 0.0f && self->master->unit_class != 4) {
        *result = sum;
        return 1;
    }
    if(master->fF8 == NULL)
        return technology_error("missing live attached-unit rate gate");
    if(*master->fF8 <= 1.0f && self->master->unit_class != 4) {
        *result = sum;
        return 1;
    }
    if(master->f158 == NULL)
        return technology_error("missing live attached-unit projectile id");
    projectile = *master->f158;
    if(projectile >= 0) {
        const ps2_object_player_t *owner = self->owner;
        if(owner == NULL)
            return technology_error("missing attached-unit owning player");
        if((size_t)projectile < owner->master_count &&
           self->master->unit_class != 4) {
            const ps2_technology_cargo_master_t *target;
            if(owner->master == NULL)
                return technology_error("missing attached-unit master table");
            target = cargo_master(view, owner->master[projectile],
                                   &target_fields, &target_attacks);
            if(target == NULL)
                return -1;
            if(target->fF0 == NULL)
                return technology_error("missing live projectile attack pointer");
            if(*target->fF0 != NULL && attack_sum(target, 0, &sum) < 0)
                return -1;
            *result = sum / divisor;
            return 1;
        }
    }
    if(self->master->unit_class == 4) {
        *result = 2.5f;
        return 1;
    }
    if(attack_sum(master, 1, &sum) < 0)
        return -1;
    *result = sum / divisor;
    return 1;
}

/* Keep subtraction separate: merging it into selected negation + addition
 * changes the NaN sign stored by the original sub.s. */
static __attribute__((noinline)) float attached_subtract(float left, float right) {
    return left - right;
}

static int attached_unit_amount(const ps2_technology_cargo_view_t *view,
                                 const ps2_object_t *self, float *amount,
                                 float divisor, int remove) {
    int16_t unit_class;
    float rate, change;
    if(self == NULL || self->master == NULL)
        return technology_error("invalid attached-unit contribution object");
    unit_class = self->master->unit_class;
    if(unit_class != 0 && unit_class != 44 && unit_class != 4 && unit_class != 36)
        return 1;
    if(divisor <= 0.0f)
        return 1;
    if(ps2_func_2786F0(view, self, &rate) < 0)
        return -1;
    if(amount == NULL)
        return technology_error("missing live attached-unit amount");
    change = rate / divisor;
    if(remove) *amount = attached_subtract(*amount, change);
    else *amount = *amount + change;
    return 1;
}

int ps2_func_278870(const ps2_technology_cargo_view_t *view,
                   const ps2_object_t *self, float *amount, float divisor) {
    return attached_unit_amount(view, self, amount, divisor, 0);
}

int ps2_func_278900(const ps2_technology_cargo_view_t *view,
                   const ps2_object_t *self, float *amount, float divisor) {
    return attached_unit_amount(view, self, amount, divisor, 1);
}

static int attached_units_account(const ps2_technology_cargo_view_t *view,
                                  ps2_object_t *self, int remove) {
    const ps2_technology_cargo_master_t *master;
    ps2_technology_cargo_master_t fields;
    const ps2_technology_attack_t *attacks;
    ps2_object_t *child;
    float divisor;
    int enabled = ps2_func_268500(self);
    if(enabled < 0)
        return -1;
    if(!enabled)
        return 1;
    master = cargo_master(view, self->master, &fields, &attacks);
    if(master == NULL)
        return -1;
    if(master->f100 == NULL)
        return technology_error("missing live attached-parent rate gate");
    if(*master->f100 <= 0.0f)
        return 1;
    if(ps2_func_2786F0(view, self, &divisor) < 0)
        return -1;
    if(divisor <= 0.0f)
        return 1;
    for(child = self->f20; child != NULL; child = child->f20) {
        if(child->master == NULL)
            return technology_error("missing live attached child master");
        if(child->master->type == 70 &&
           attached_unit_amount(view, child, &self->f120, divisor, remove) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_278EE0(const ps2_technology_cargo_view_t *view, ps2_object_t *self) {
    return attached_units_account(view, self, 1);
}

int ps2_func_278FA0(const ps2_technology_cargo_view_t *view, ps2_object_t *self) {
    return attached_units_account(view, self, 0);
}

static int object_master_attribute(ps2_object_t *self, uint32_t attribute,
                                   float value, unsigned operation) {
    float amount, old, product;
    int32_t range;
    if(self == NULL)
        return technology_error("missing attribute object");
    switch(attribute & 255u) {
    case 0:
        if(operation == 2) {
            product = self->hitpoints * value;
            amount = 0.5f + product;
        } else {
            if(self->master == NULL)
                return technology_error("missing hitpoint attribute master");
            old = (float)self->master->hitpoints;
            if(operation == 1) value = value + old;
            product = self->hitpoints * value;
            amount = product / old;
            if(operation == 1) amount = 0.5f + amount;
        }
        self->hitpoints = (float)ps2_func_123350(amount);
        return 1;
    case 1:
        if(self->tile == NULL || self->state != 2)
            return 1;
        if(self->vtable == NULL || self->vtable->remove_vision == NULL)
            return technology_error("unbound real attribute object vt+F8 vision");
        if(self->vtable->remove_vision(self, self->owner, 0, -1, 0) < 0)
            return -1;
        if(operation != 0) {
            if(self->master == NULL)
                return technology_error("missing live vision attribute master");
            if(operation == 1) value = self->master->los + value;
            else value = self->master->los * value;
        }
        range = ps2_func_123350(value);
        if(self->vtable == NULL || self->vtable->reveal == NULL)
            return technology_error("unbound real attribute object vt+F4 vision");
        return self->vtable->reveal(self, self->owner, 0, range, 0) < 0 ? -1 : 1;
    case 21:
        if(operation != 0)
            return 1;
        if(self->master == NULL)
            return technology_error("missing storage attribute master");
        if(self->master->storage[0].mode != 2)
            return 1;
        if(self->master->storage[0].id >= 0) {
            if(self->owner == NULL || self->owner->vtable == NULL ||
               self->owner->vtable->add_resource == NULL)
                return technology_error("unbound real storage attribute resource add");
            if(self->owner->vtable->add_resource(self->owner,
                    self->master->storage[0].id,
                    -self->master->storage[0].amount, 0) < 0)
                return -1;
        }
        /* Even a negative storage id reaches the original second call. */
        if(self->master == NULL || self->owner == NULL ||
           self->owner->vtable == NULL || self->owner->vtable->add_resource == NULL)
            return technology_error("missing live storage attribute resource add");
        return self->owner->vtable->add_resource(self->owner,
                    self->master->storage[0].id, value, 0) < 0 ? -1 : 1;
    default:
        return 1;
    }
}

int ps2_func_267750(ps2_object_t *self, uint32_t attribute, float value) {
    return object_master_attribute(self, attribute, value, 0);
}

int ps2_func_2678A0(ps2_object_t *self, uint32_t attribute, float value) {
    return object_master_attribute(self, attribute, value, 1);
}

int ps2_func_2679A0(ps2_object_t *self, uint32_t attribute, float value) {
    return object_master_attribute(self, attribute, value, 2);
}

static int object_120_attribute(ps2_object_t *self, uint32_t attribute,
                                float value, unsigned operation) {
    if(self == NULL)
        return technology_error("missing object+120 attribute object");
    if((attribute & 255u) == 102 &&
       attribute_float(&self->f120, value, operation) < 0)
        return -1;
    return object_master_attribute(self, attribute, value, operation);
}

int ps2_func_273810(ps2_object_t *self, uint32_t attribute, float value) {
    return object_120_attribute(self, attribute, value, 0);
}

int ps2_func_273840(ps2_object_t *self, uint32_t attribute, float value) {
    return object_120_attribute(self, attribute, value, 1);
}

int ps2_func_273870(ps2_object_t *self, uint32_t attribute, float value) {
    return object_120_attribute(self, attribute, value, 2);
}

int ps2_func_26E1E0(ps2_object_t *self, uint32_t attribute, float value) {
    if(self == NULL)
        return technology_error("missing building heading attribute object");
    if((attribute & 255u) == 17)
        self->heading = (uint8_t)ps2_func_1233E0(value);
    return ps2_func_273810(self, attribute, value);
}

static int attribute_object(const ps2_technology_attribute_view_t *view,
                             ps2_object_t *object, uint32_t attribute,
                             float value, unsigned operation) {
    size_t i;
    if(object == NULL || object->vtable == NULL)
        return technology_error("missing live attribute object/vtable identity");
    if(view->native_table != NULL) {
        ps2_object_master_t *master =
            native_master_fields(view->native_table, object->master);
        if(master == NULL)
            return -1;
        if(master->type == 80 && operation == 0)
            return ps2_func_26E1E0(object, attribute, value);
        if(master->type == 70 || master->type == 80)
            return object_120_attribute(object, attribute, value, operation);
        return object_master_attribute(object, attribute, value, operation);
    }
    if(view->objects != NULL)
        for(i = 0; i < view->object_binding_count; ++i) {
            uint32_t entry;
            if(view->objects[i].vtable_identity != object->vtable)
                continue;
            entry = view->objects[i].set_entry;
            if(entry == 0x267750)
                return object_master_attribute(object, attribute, value, operation);
            if(entry == 0x273810)
                return object_120_attribute(object, attribute, value, operation);
            if(entry == 0x26E1E0) {
                if(operation == 0) return ps2_func_26E1E0(object, attribute, value);
                return object_120_attribute(object, attribute, value, operation);
            }
            return technology_error("unported real object attribute method family");
        }
    return technology_error("missing actual object attribute method association");
}

static int attribute_master(const ps2_technology_attribute_view_t *view,
                             const ps2_object_master_t *master,
                             uint32_t attribute, float value, unsigned operation) {
    size_t i;
    if(view->native_table != NULL) {
        ps2_object_master_t *native = native_master_fields(view->native_table, master);
        if(native == NULL)
            return -1;
        ps2_technology_master_attributes_t scalar = {
            &native->f01, &native->los, &native->size_x, &native->size_y,
            &native->hitpoints, &native->f54, &native->storage[0].amount,
            &native->speed, &native->fB0, &native->fD0, &native->fD4};
        ps2_technology_combat_attributes_t combat = {
            &scalar, &native->fF8, &native->fFC, &native->f100, &native->f118,
            &native->fF6, &native->f104, &native->f106, &native->fE8, &native->f12C,
            &native->armor, &native->attacks, &native->armor_count, &native->attack_count,
            native->armor_capacity, native->attack_capacity};
        ps2_technology_tribe_master_attributes_t tribe = {
            .base = &combat, .f13E = &native->build_time, .f170 = &native->f170,
            .f148 = &native->f148, .f145 = &native->f145};
        for(unsigned cost = 0; cost < 3; ++cost)
            tribe.costs[cost] = (ps2_technology_cost_fields_t){
                &native->costs[cost].id, &native->costs[cost].amount,
                &native->costs[cost].mode};
        switch(native->type) {
        case 10: return base_master_attribute(&scalar, attribute, value, operation);
        case 20: case 25:
            return moving_master_attribute(&scalar, attribute, value, operation);
        case 30: return animated_master_attribute(&scalar, attribute, value, operation);
        case 40: return projectile_master_attribute(&scalar, attribute, value, operation);
        case 50: return combat_master_attribute(&combat, attribute, value, operation);
        case 60: return master_12c_attribute(&combat, attribute, value, operation);
        case 70: return tribe_master_attribute(&tribe, attribute, value, operation);
        case 80: return building_master_attribute(&tribe, attribute, value, operation);
        default: return technology_error("unported native attribute master family");
        }
    }
    if(master != NULL && view->masters != NULL)
        for(i = 0; i < view->master_binding_count; ++i) {
            const ps2_technology_attribute_master_t *binding = &view->masters[i];
            if(binding->identity != master)
                continue;
            switch(binding->set_entry) {
            case 0x1C6D60:
                return base_master_attribute(binding->scalar, attribute, value, operation);
            case 0x1C2F10:
                return moving_master_attribute(binding->scalar, attribute, value, operation);
            case 0x1C58B0:
                return animated_master_attribute(binding->scalar, attribute, value, operation);
            case 0x1C27C0:
                return projectile_master_attribute(binding->scalar, attribute, value, operation);
            case 0x1C3B70:
                return combat_master_attribute(binding->combat, attribute, value, operation);
            case 0x1C4EF0:
                return master_12c_attribute(binding->combat, attribute, value, operation);
            case 0x2D76C0:
                return tribe_master_attribute(binding->tribe, attribute, value, operation);
            case 0x2D5A60:
                return building_master_attribute(binding->tribe, attribute, value, operation);
            default:
                return technology_error("unported real master attribute method family");
            }
        }
    return technology_error("missing actual master attribute field association");
}

static int attribute_slot(const ps2_technology_attribute_view_t *view,
                           size_t index, const ps2_object_master_t **master) {
    if(view->player->master == NULL || index >= view->master_capacity)
        return technology_error("missing/out-of-bounds live attribute master slot");
    *master = view->player->master[index];
    return 1;
}

static int attribute_one_slot(const ps2_technology_attribute_view_t *view,
                               size_t slot, uint32_t attribute, float value,
                               unsigned operation) {
    unsigned which;
    const ps2_object_master_t *master;
    for(which = 0; which < 2; ++which) {
        int32_t i;
        for(i = 0;; ++i) {
            ps2_object_list_t *list = which == 0 ? &view->player->objects :
                                                 &view->player->flag1_objects;
            ps2_object_t *object;
            if(i >= list->count)
                break;
            if(list->items == NULL || i >= list->capacity)
                return technology_error("missing/out-of-bounds live attribute object list");
            object = list->items[i];
            if(object == NULL)
                return technology_error("missing live attribute list object");
            if(attribute_slot(view, slot, &master) < 0)
                return -1;
            if(object->master == master &&
               attribute_object(view, object, attribute, value, operation) < 0)
                return -1;
        }
    }
    if(attribute_slot(view, slot, &master) < 0)
        return -1;
    return attribute_master(view, master, attribute, value, operation);
}

static int player_attribute(const ps2_technology_attribute_view_t *view,
                             int16_t unit, int16_t unit_class, uint32_t attribute,
                             float value, unsigned operation) {
    size_t i;
    const ps2_object_master_t *master;
    if(view == NULL || view->player == NULL)
        return technology_error("missing actual attribute player/view");
    if(view->player->master_count > INT32_MAX)
        return technology_error("invalid signed original attribute master count");
    if(unit >= 0 && (size_t)unit < view->player->master_count) {
        if(attribute_slot(view, (size_t)unit, &master) < 0)
            return -1;
        if(master == NULL)
            return 1;
        return attribute_one_slot(view, (size_t)unit, attribute, value, operation);
    }
    if(unit_class < 0)
        return 1;
    for(i = 0;; ++i) {
        if(view->player->master_count > INT32_MAX)
            return technology_error("invalid live signed attribute master count");
        if(i >= view->player->master_count)
            return 1;
        if(attribute_slot(view, i, &master) < 0)
            return -1;
        if(master != NULL && master->unit_class == unit_class &&
           attribute_one_slot(view, i, attribute, value, operation) < 0)
            return -1;
    }
}

int ps2_func_204EA0(const ps2_technology_attribute_view_t *view,
                   int16_t unit, int16_t unit_class, uint32_t attribute, float value) {
    return player_attribute(view, unit, unit_class, attribute, value, 0);
}

int ps2_func_205160(const ps2_technology_attribute_view_t *view,
                   int16_t unit, int16_t unit_class, uint32_t attribute, float value) {
    return player_attribute(view, unit, unit_class, attribute, value, 1);
}

int ps2_func_205420(const ps2_technology_attribute_view_t *view,
                   int16_t unit, int16_t unit_class, uint32_t attribute, float value) {
    return player_attribute(view, unit, unit_class, attribute, value, 2);
}

static int tribe_attribute_scan(const ps2_technology_attribute_view_t *view,
                                ps2_object_t *const *items, int16_t count,
                                int16_t capacity, int after) {
    int32_t i;
    for(i = 0; i < count; ++i) {
        ps2_object_t *object;
        if(items == NULL || i >= capacity)
            return technology_error("missing/out-of-bounds saved TRIBE attribute list");
        object = items[i];
        if(object == NULL || object->master == NULL)
            return technology_error("missing saved TRIBE attribute object/master");
        if(object->master->type == 70 || object->master->type == 80) {
            int status = after ? ps2_func_278FA0(view->cargo, object) :
                                 ps2_func_278EE0(view->cargo, object);
            if(status < 0)
                return -1;
        }
    }
    return 1;
}

static int tribe_attribute(const ps2_technology_attribute_view_t *view,
                            int16_t unit, int16_t unit_class, uint32_t attribute,
                            float value, unsigned operation) {
    ps2_object_t **items;
    int16_t count, capacity;
    if(view == NULL || view->player == NULL)
        return technology_error("missing actual TRIBE attribute player/view");
    items = view->player->objects.items;
    count = view->player->objects.count;
    capacity = view->player->objects.capacity;
    if(tribe_attribute_scan(view, items, count, capacity, 0) < 0 ||
       player_attribute(view, unit, unit_class, attribute, value, operation) < 0)
        return -1;
    return tribe_attribute_scan(view, items, count, capacity, 1);
}

int ps2_func_2E3DE0(const ps2_technology_attribute_view_t *view,
                   int16_t unit, int16_t unit_class, uint32_t attribute, float value) {
    return tribe_attribute(view, unit, unit_class, attribute, value, 0);
}

int ps2_func_2E3F00(const ps2_technology_attribute_view_t *view,
                   int16_t unit, int16_t unit_class, uint32_t attribute, float value) {
    return tribe_attribute(view, unit, unit_class, attribute, value, 1);
}

int ps2_func_2E4020(const ps2_technology_attribute_view_t *view,
                   int16_t unit, int16_t unit_class, uint32_t attribute, float value) {
    return tribe_attribute(view, unit, unit_class, attribute, value, 2);
}

static int16_t field(const ps2_technology_definition_t *record, size_t offset) {
    return half(technology_le16(record->bytes + offset));
}

static int valid(const ps2_technology_view_t *self) {
    return self != NULL && self->count != NULL;
}

static int construct_states(ps2_technology_view_t *self, int16_t *count,
                            const ps2_technology_table_view_t *table,
                            ps2_technology_player_view_t *player, int16_t n) {
    if(self == NULL || count == NULL || table == NULL || table->count == NULL ||
       count == table->count)
        return technology_error("missing/aliased research constructor count binding");
    if(n < 0 || n > PS2_TECHNOLOGY_STATE_CAPACITY)
        return technology_error("research constructor count exceeds inline backing");
    if(n > 0 && (self->states == NULL ||
                 self->capacity < PS2_TECHNOLOGY_STATE_CAPACITY))
        return technology_error("research constructor requires full inline state backing");
    self->table = table;
    self->player = player;
    self->count = count;
    *count = n;
    if(n > 0)
        memset(self->states, 0,
               PS2_TECHNOLOGY_STATE_CAPACITY * sizeof(*self->states));
    return 1;
}

int ps2_func_2D3310(ps2_technology_view_t *self, int16_t *count,
                    const ps2_technology_table_view_t *table,
                    ps2_technology_player_view_t *player, int32_t initialize) {
    if(table == NULL || table->count == NULL)
        return technology_error("missing research constructor definition count");
    if(construct_states(self, count, table, player, *table->count) < 0)
        return -1;
    if(initialize != 0 && ps2_func_2D42A0(self) < 0)
        return -1;
    return 1;
}

int ps2_func_2D3150(ps2_technology_view_t *self, int16_t *count,
                    const ps2_technology_table_view_t *table,
                    ps2_technology_player_view_t *player,
                    const uint8_t *data, size_t size, float version,
                    int32_t reapply_completed, size_t *consumed) {
    int16_t n;
    size_t stride, end, off = 2;
    int costs, time;
    if(data == NULL || size < 2 || consumed == NULL || !isfinite(version))
        return technology_error("invalid saved research data/version/output");
    n = half(technology_le16(data));
    if(n < 0 || n > PS2_TECHNOLOGY_STATE_CAPACITY)
        return technology_error("saved research count exceeds inline backing");
    costs = version >= 10.09f;
    time = version >= 10.45f;
    stride = 6u + (costs ? 6u : 0u) + (time ? 2u : 0u);
    end = 2u + (size_t)n * stride;
    if(size < end)
        return technology_error("truncated saved research records");
    if(construct_states(self, count, table, player, n) < 0)
        return -1;
    for(int32_t i = 0; i < n; ++i) {
        ps2_technology_state_t *state = &self->states[i];
        uint32_t bits = technology_le32(data + off);
        memcpy(&state->progress, &bits, sizeof bits);
        state->status = half(technology_le16(data + off + 4));
        off += 6;
        if(costs) {
            for(size_t j = 0; j < 3; ++j) {
                state->cost_delta[j] = half(technology_le16(data + off));
                off += 2;
            }
        }
        if(time) {
            state->time_delta = half(technology_le16(data + off));
            off += 2;
        }
    }
    *consumed = end;
    if(n > 0 && reapply_completed != 0) {
        for(int32_t i = 0; i < *self->count; ++i) {
            if(self->states == NULL || (size_t)i >= self->capacity)
                return technology_error("out-of-bounds saved research reapplication");
            if(self->states[i].status == 3) {
                self->states[i].status = 1;
                if(ps2_func_2D34A0(self, (int16_t)i) < 0)
                    return -1;
            }
        }
        if(ps2_func_2D42A0(self) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_2D33E0(const ps2_technology_view_t *self, int16_t id,
                    int16_t *status) {
    if(!valid(self) || status == NULL)
        return technology_error("missing research status count/output binding");
    if(id < 0 || id >= *self->count) {
        *status = -1;
        return 1;
    }
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds research status backing");
    *status = self->states[id].status;
    return 1;
}

static void technology_put16(uint8_t *data, int16_t value) {
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)((uint16_t)value >> 8);
}

int ps2_func_2D4540(const ps2_technology_view_t *self, uint8_t *data,
                    size_t capacity, size_t *written) {
    int16_t n;
    size_t end, off = 2;
    if(!valid(self) || data == NULL || written == NULL)
        return technology_error("missing research save count/output binding");
    n = *self->count;
    if(n < 0 || n > PS2_TECHNOLOGY_STATE_CAPACITY ||
       (n > 0 && (self->states == NULL || (size_t)n > self->capacity)))
        return technology_error("out-of-bounds research save state");
    end = 2u + (size_t)n * 14u;
    if(capacity < end)
        return technology_error("research save output too small");
    technology_put16(data, n);
    for(int32_t i = 0; i < n; ++i) {
        const ps2_technology_state_t *state = &self->states[i];
        uint32_t bits;
        memcpy(&bits, &state->progress, sizeof bits);
        for(size_t j = 0; j < 4; ++j)
            data[off++] = (uint8_t)(bits >> (8u * j));
        technology_put16(data + off, state->status);
        off += 2;
        for(size_t j = 0; j < 3; ++j) {
            technology_put16(data + off, state->cost_delta[j]);
            off += 2;
        }
        technology_put16(data + off, state->time_delta);
        off += 2;
    }
    *written = end;
    return 1;
}

static const ps2_technology_definition_t *definition(
        const ps2_technology_table_view_t *table, size_t index) {
    if(table == NULL || table->records == NULL || index >= table->capacity) {
        technology_error("missing/out-of-bounds technology definition");
        return NULL;
    }
    return &table->records[index];
}

int ps2_func_2D4630(const ps2_technology_view_t *self, int16_t id,
                    int16_t *percentage) {
    const ps2_technology_state_t *state;
    int16_t result = 0;
    if(!valid(self) || percentage == NULL)
        return technology_error("missing research percentage count/output binding");
    if(id < 0 || id >= *self->count) {
        *percentage = 0;
        return 1;
    }
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds research percentage state");
    state = &self->states[id];
    if(state->status == 2) {
        const ps2_technology_definition_t *record = definition(self->table, (size_t)id);
        int32_t duration;
        if(record == NULL)
            return -1;
        duration = (int32_t)field(record, 0x20) + state->time_delta;
        if(duration > 0)
            result = half((uint32_t)ps2_func_123350((state->progress * 100.0f) / (float)duration));
    } else if(state->status == 3) {
        result = 100;
    }
    *percentage = result;
    return 1;
}

static int grant_prerequisites(ps2_technology_view_t *self, int16_t id,
                               uint8_t active[PS2_TECHNOLOGY_STATE_CAPACITY]) {
    if(!valid(self))
        return technology_error("missing prerequisite grant count");
    if(id < 0 || id >= *self->count)
        return 1;
    if(*self->count > PS2_TECHNOLOGY_STATE_CAPACITY || self->states == NULL ||
       (size_t)id >= self->capacity)
        return technology_error("out-of-bounds prerequisite grant state");
    if(active[id])
        return technology_error("cyclic research prerequisite graph");
    active[id] = 1;
    for(size_t j = 0; j < 6; ++j) {
        const ps2_technology_definition_t *record = definition(self->table, (size_t)id);
        int16_t prerequisite, status;
        if(record == NULL)
            return -1;
        prerequisite = field(record, 4 + j * 2);
        if(prerequisite < 0)
            continue;
        if(self->states == NULL || prerequisite >= PS2_TECHNOLOGY_STATE_CAPACITY ||
           (size_t)prerequisite >= self->capacity)
            return technology_error("out-of-bounds prerequisite status");
        status = self->states[prerequisite].status;
        if(status >= 0 && status < 3 &&
           grant_prerequisites(self, prerequisite, active) < 0)
            return -1;
    }
    if(ps2_func_2D34A0(self, id) < 0)
        return -1;
    active[id] = 0;
    return 1;
}

int ps2_func_2D47E0(ps2_technology_view_t *self, int16_t id) {
    uint8_t active[PS2_TECHNOLOGY_STATE_CAPACITY] = {0};
    return grant_prerequisites(self, id, active);
}

int ps2_func_2D48B0(ps2_technology_view_t *self, int16_t id) {
    if(!valid(self))
        return technology_error("missing dependent research count");
    if(id < 0 || id >= *self->count)
        return 0;
    if(*self->count > PS2_TECHNOLOGY_STATE_CAPACITY)
        return technology_error("dependent research count exceeds inline backing");
    if(ps2_func_2D34A0(self, id) < 0)
        return -1;
    for(int32_t i = 0;; ++i) {
        if(!valid(self))
            return technology_error("missing live dependent research count");
        if(i >= *self->count)
            break;
        if(*self->count > PS2_TECHNOLOGY_STATE_CAPACITY)
            return technology_error("live dependent count exceeds inline backing");
        for(size_t j = 0; j < 6; ++j) {
            const ps2_technology_definition_t *record = definition(self->table, (size_t)i);
            if(record == NULL)
                return -1;
            if(field(record, 4 + j * 2) == id && i != 408 &&
               ps2_func_2D47E0(self, (int16_t)i) < 0)
                return -1;
        }
    }
    return 1;
}

static int player_resources(const ps2_technology_player_view_t *player, size_t i) {
    if(player == NULL || player->resources == NULL || i >= player->resource_capacity)
        return technology_error("missing/out-of-bounds player resource");
    return 1;
}

static const ps2_technology_app_view_t *application(const ps2_technology_view_t *self) {
    if(self->app == NULL || *self->app == NULL) {
        technology_error("missing live global application binding");
        return NULL;
    }
    return *self->app;
}

int ps2_func_2D2E40(const ps2_technology_table_view_t *self, int16_t id,
                   ps2_technology_player_view_t *player) {
    const ps2_technology_definition_t *record;
    int16_t effect;
    if(self == NULL || self->count == NULL)
        return technology_error("missing definition table count");
    /* The original permits id == count here, unlike the other bodies. */
    if(id < 0 || *self->count < id)
        return 0;
    record = definition(self, (size_t)id);
    if(record == NULL)
        return -1;
    effect = field(record, 0x22);
    if(effect >= 0) {
        if(ps2_func_1AED60(self->effects, effect, player) < 0)
            return -1;
    }
    return 1;
}

static int change_research(ps2_technology_view_t *self, int16_t id, int restore) {
    int32_t i, end;
    if(!valid(self))
        return technology_error("missing research disable/restore count");
    i = id < 0 ? 0 : id;
    end = id < 0 ? *self->count : (id < *self->count ? id + 1 : id);
    for(; i < end; ++i) {
        int16_t *status;
        if(self->states == NULL || (size_t)i >= self->capacity)
            return technology_error("out-of-bounds research disable/restore state");
        status = &self->states[i].status;
        if(restore) {
            if(*status == -1) *status = 0;
        } else if(*status != 3) {
            *status = -1;
        }
        /* These leaf bodies do not call recalculate. */
    }
    return 1;
}

int ps2_func_2D4990(ps2_technology_view_t *self, int16_t id) {
    return change_research(self, id, 0);
}

int ps2_func_2D4A30(ps2_technology_view_t *self, int16_t id) {
    return change_research(self, id, 1);
}

int ps2_func_2E05F0(ps2_technology_player_view_t *self, int16_t id, uint32_t restore) {
    if(self == NULL)
        return technology_error("missing research owner");
    return restore != 0 ? ps2_func_2D4A30(self->technology, id) :
                          ps2_func_2D4990(self->technology, id);
}

int ps2_func_1C8490(const ps2_technology_master_view_t *self, uint32_t enabled) {
    if(self == NULL || self->locked == NULL)
        return technology_error("missing master+43 availability guard");
    if(*self->locked == 0) {
        if(self->enabled == NULL)
            return technology_error("missing master+42 availability byte");
        *self->enabled = (uint8_t)enabled;
    }
    return 1;
}

int ps2_func_204290(ps2_technology_player_view_t *self, int16_t id, uint32_t enabled) {
    const ps2_technology_master_view_t *master;
    if(self != NULL && self->native_table != NULL) {
        if(id < 0 || (size_t)id >= self->master_capacity ||
           id >= PS2_OBJECT_MASTER_LIMIT)
            return technology_error("out-of-bounds native master availability slot");
        if(self->native_table->master[id] == NULL)
            return 1;
        ps2_object_master_t *native =
            native_master_fields(self->native_table, self->native_table->master[id]);
        if(native == NULL)
            return -1;
        ps2_technology_master_view_t fields = {&native->f42, &native->f43};
        return ps2_func_1C8490(&fields, enabled);
    }
    if(self == NULL || self->masters == NULL || id < 0 ||
       (size_t)id >= self->master_capacity)
        return technology_error("out-of-bounds master availability slot");
    master = &self->masters[id];
    /* A NULL original master is an original skip, not an absent callback. */
    if(master->enabled == NULL && master->locked == NULL)
        return 1;
    return ps2_func_1C8490(master, enabled);
}

int ps2_func_204090(ps2_object_player_t *self, int16_t id, float amount) {
    float value;
    if(self == NULL)
        return technology_error("missing resource-set owner");
    if(id < 0 || (size_t)id >= self->resource_count)
        return 1;
    if(self->resources == NULL)
        return technology_error("missing resource-set backing array");
    self->resources[id] = amount;
    if(self->resource_f00 == 0 || id >= 4)
        return 1;
    if(!(amount <= 0.0f) && !(self->resource_f5C[id] <= 0.0f))
        self->resource_f4C[id] = amount * self->resource_f5C[id];
    value = self->resources[id];
    if(!(self->resource_f4C[id] <= value))
        self->resource_f4C[id] = value < 0.0f ? 0.0f : value;
    return 1;
}

static int technology_shared_los(ps2_object_player_t *self,
                                 const ps2_tribe_resource_view_t *view, int set) {
    ps2_object_registry_t *world = self->registry;
    size_t i;
    if(set) {
        if(world == NULL || world->players == NULL || view == NULL ||
           view->players == NULL || view->player_count < world->player_count)
            return technology_error("missing TRIBE shared-LOS player fields");
        for(i = 0; i < world->player_count; ++i)
            if(world->players[i] == self)
                break;
        if(i == world->player_count)
            return technology_error("resource-set owner absent from world");
        view->players[i].shared_los = 1;
    }
    return ps2_func_3330A0(world, view);
}

int ps2_func_2E2950(ps2_object_player_t *self,
                   const ps2_tribe_resource_view_t *view, int16_t id, float amount) {
    const ps2_tribe_app_view_t *app;
    if(self == NULL)
        return technology_error("missing TRIBE resource-set owner");
    if(id == 50 && technology_shared_los(self, view, 1) < 0)
        return -1;
    if(ps2_func_204090(self, id, amount) < 0)
        return -1;
    if(id != 183)
        return 1;
    if(technology_shared_los(self, view, 0) < 0)
        return -1;
    if(view == NULL || (app = view->app) == NULL ||
       app->self == NULL || app->notify == NULL)
        return technology_error("missing TRIBE resource-set application vt+44");
    return app->notify(app->self, 139, self->number, 0, 0, 0) < 0 ? -1 : 1;
}

int ps2_technology_tribe_set_resource(void *self, int16_t id, float amount) {
    ps2_object_player_t *player = self;
    if(player == NULL || player->tribe_resources == NULL)
        return technology_error("missing TRIBE resource-set borrowed view");
    return ps2_func_2E2950(player, player->tribe_resources, id, amount);
}

static int get_program(const ps2_technology_effect_view_t *self, int16_t id,
                        const ps2_technology_program_view_t **result) {
    *result = NULL;
    if(self == NULL || self->count == NULL)
        return technology_error("missing real effect-manager fields");
    if(id < 0 || id >= *self->count)
        return 1;
    if(self->programs == NULL && id == 0)
        return 1;                    /* Original computed record pointer is NULL. */
    if(self->programs == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds effect-manager program");
    *result = &self->programs[id];
    if((*result)->count == NULL)
        return technology_error("missing live effect command count");
    return 1;
}

static const ps2_technology_command_t *get_command(
        const ps2_technology_program_view_t *program, size_t i) {
    if(program->commands == NULL || *program->commands == NULL || i >= program->capacity) {
        technology_error("missing/out-of-bounds live effect commands");
        return NULL;
    }
    return &(*program->commands)[i];
}

int ps2_func_2D3D80(ps2_technology_view_t *self, int16_t id,
                    int16_t resource, int16_t amount, uint8_t absolute) {
    const ps2_technology_definition_t *record;
    if(!valid(self))
        return technology_error("missing civilization cost adjustment count");
    if(id < 0 || id >= *self->count)
        return 1;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds civilization cost state");
    record = definition(self->table, (size_t)id);
    if(record == NULL)
        return -1;
    for(size_t i = 0; i < 3; ++i) {
        if(record->bytes[0x3C + i] == 0 ||
           field(record, 0x14 + 2 * i) != resource)
            continue;
        int32_t delta = absolute ? amount :
            (int32_t)amount - field(record, 0x1A + 2 * i);
        self->states[id].cost_delta[i] = half((uint32_t)delta);
        break;
    }
    return 1;
}

int ps2_func_2D3E30(ps2_technology_view_t *self, int16_t id,
                    int16_t time, uint8_t absolute) {
    if(!valid(self))
        return technology_error("missing civilization time adjustment count");
    if(id < 0 || id >= *self->count)
        return 1;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds civilization time state");
    if(absolute == 0) {
        const ps2_technology_definition_t *record =
            definition(self->table, (size_t)id);
        if(record == NULL)
            return -1;
        time = half((uint32_t)((int32_t)time - field(record, 0x20)));
    }
    self->states[id].time_delta = time;
    return 1;
}

int ps2_func_1AEE80(const ps2_technology_effect_view_t *effects,
                    int16_t bonus, ps2_technology_player_view_t *player) {
    const ps2_technology_program_view_t *program;
    if(player == NULL || player->technology == NULL)
        return technology_error("missing civilization-effect player research state");
    if(get_program(effects, bonus, &program) < 0)
        return -1;
    if(program == NULL)
        return 1;
    if(*program->count < 0 || (size_t)*program->count > program->capacity)
        return technology_error("invalid civilization-effect command count");
    for(int32_t i = 0; i < *program->count; ++i) {
        const ps2_technology_command_t *command = get_command(program, (size_t)i);
        int32_t value;
        int16_t converted;
        if(command == NULL)
            return -1;
        if(command->opcode != 'e' && command->opcode != 'f' &&
           command->opcode != 'g')
            continue;
        value = ps2_func_123350(command->value);
        if(command->opcode == 'f') {
            if(value != -1 &&
               ps2_func_2E05F0(player, half((uint32_t)value), 0) < 0)
                return -1;
            continue;
        }
        converted = half((uint32_t)value);
        if(command->opcode == 'g') {
            if(ps2_func_2D3E30(player->technology, command->unit, converted,
                               (uint8_t)command->attribute) < 0)
                return -1;
        } else if(ps2_func_2D3D80(player->technology, command->unit,
                                  command->unit_class, converted,
                                  (uint8_t)command->attribute) < 0) {
            return -1;
        }
    }
    return 1;
}

int ps2_func_1AED60(const ps2_technology_effect_view_t *self, int16_t id,
                   ps2_technology_player_view_t *player) {
    const ps2_technology_program_view_t *program;
    int32_t i;
    if(get_program(self, id, &program) < 0)
        return -1;
    if(program == NULL)
        return 1;
    for(i = 0; i < *program->count; ++i) {
        const ps2_technology_command_t *command = get_command(program, (size_t)i);
        if(command == NULL)
            return -1;
        if(command->opcode == 102) {
            int32_t research = ps2_func_123350(command->value);
            if(research != -1 &&
               ps2_func_2E05F0(player, half((uint32_t)research), 0) < 0)
                return -1;
        }
    }
    if(self->applied != NULL)
        self->applied(self->context, id, player);
    return ps2_func_1AEAE0(self, id, player);
}

int ps2_func_1AEAE0(const ps2_technology_effect_view_t *self, int16_t id,
                   ps2_technology_player_view_t *player) {
    const ps2_technology_program_view_t *program;
    int32_t i;
    if(get_program(self, id, &program) < 0)
        return -1;
    if(program == NULL)
        return 1;
    for(i = 0; i < *program->count; ++i) {
        const ps2_technology_command_t *command = get_command(program, (size_t)i);
        const ps2_technology_opcode_services_t *opcodes;
        if(command == NULL)
            return -1;
        if(command->opcode > 5)
            continue;
        if(player == NULL)
            return technology_error("missing opcode target player");
        switch(command->opcode) {
        case 1:
            if(command->unit < 0)
                break;
            if(player->self == NULL)
                return technology_error("missing resource opcode player");
            if(command->unit_class == 0) {
                if(player->set_resource == NULL)
                    return technology_error("unbound real player vt+78");
                if(player->set_resource(player->self, command->unit, command->value) < 0)
                    return -1;
            } else {
                if(player->add_resource == NULL)
                    return technology_error("unbound real player vt+7C");
                if(player->add_resource(player->self, command->unit, command->value, 0) < 0)
                    return -1;
            }
            break;
        case 2:
            if(command->unit >= 0 &&
               ps2_func_204290(player, command->unit, (uint8_t)command->unit_class) < 0)
                return -1;
            break;
        default:
            if(command->opcode == 3) {
                opcodes = player->opcodes;
                if(opcodes == NULL || player->self == NULL || opcodes->upgrade == NULL)
                    return technology_error("unported real player vt+A0 upgrade");
                if(opcodes->upgrade(player->self, command->unit, command->unit_class) < 0)
                    return -1;
                break;
            }
            if(player->attributes == NULL ||
               player->attributes->player != player->self)
                return technology_error("missing/mismatched actual attribute player view");
            if(command->opcode == 0) {
                if(ps2_func_2E3DE0(player->attributes, command->unit, command->unit_class,
                                  (uint8_t)command->attribute, command->value) < 0)
                    return -1;
            } else if(command->opcode == 4) {
                if(ps2_func_2E3F00(player->attributes, command->unit, command->unit_class,
                                  (uint8_t)command->attribute, command->value) < 0)
                    return -1;
            } else if(ps2_func_2E4020(player->attributes, command->unit, command->unit_class,
                                    (uint8_t)command->attribute, command->value) < 0) {
                return -1;
            }
            break;
        }
    }
    return 1;
}

int ps2_func_2E6DB0(const ps2_technology_player_view_t *self, int32_t *result) {
    const ps2_technology_world_view_t *world;
    uint32_t total = 0;
    int32_t i;
    if(self == NULL || self->world == NULL || self->id == NULL || result == NULL ||
       self->world->count == NULL)
        return technology_error("missing population world/player binding");
    world = self->world;
    for(i = 1;; ++i) {
        ps2_technology_player_view_t *other;
        int allied;
        world = self->world;
        if(world == NULL || world->count == NULL || self->id == NULL)
            return technology_error("missing live population world/id binding");
        if(i >= *world->count)
            break;
        if(i == *self->id)
            continue;
        if(world->players == NULL || (size_t)i >= world->capacity ||
           (other = world->players[i]) == NULL || other->state == NULL)
            return technology_error("missing population player slot/state");
        if(*other->state != 0)
            continue;
        if(self->self == NULL || self->is_ally == NULL ||
           self->is_ally(self->self, i, &allied) < 0)
            return technology_error("unbound/failed player vt+24");
        if(allied) {
            /* The original reloads world/player after the first virtual call. */
            world = self->world;
            if(world == NULL || world->count == NULL || world->players == NULL ||
               (size_t)i >= world->capacity || (other = world->players[i]) == NULL ||
               self->id == NULL || other->self == NULL || other->is_ally == NULL ||
               other->is_ally(other->self, *self->id, &allied) < 0)
                return technology_error("unbound/failed reciprocal player vt+24");
            if(allied)
                continue;
        }
        world = self->world;
        if(world == NULL || world->count == NULL || world->players == NULL ||
           (size_t)i >= world->capacity || (other = world->players[i]) == NULL ||
           player_resources(other, 37) < 0)
            return technology_error("invalid population resource binding");
        total += (uint32_t)ps2_func_123350(other->resources[37]);
    }
    memcpy(result, &total, sizeof(total));
    return 1;
}

static int research_cost_multiplier(const ps2_technology_player_view_t *player,
                                    int16_t id, float *out) {
    float multiplier;
    if(player_resources(player, 85) < 0)
        return -1;
    multiplier = player->resources[85];
    if(id >= 101 && id < 104)
        multiplier = 0.0f;
    if(id == 408) {
        int32_t population;
        if(ps2_func_2E6DB0(player, &population) < 0)
            return -1;
        if(population <= 0) population = 1;
        if(population >= 151) population = 150;
        if(multiplier <= 0.0f) multiplier = 1.0f;
        multiplier *= (float)population;
    }
    *out = multiplier;
    return 1;
}

int ps2_func_2D3880(const ps2_technology_view_t *self, int16_t id,
                   int16_t *r0, int16_t *c0, int16_t *r1, int16_t *c1,
                   int16_t *r2, int16_t *c2) {
    const ps2_technology_definition_t *record;
    int16_t *resources[3] = {r0, r1, r2}, *costs[3] = {c0, c1, c2};
    float multiplier;
    int i;
    if(!valid(self) || r0 == NULL || c0 == NULL || r1 == NULL ||
       c1 == NULL || r2 == NULL || c2 == NULL)
        return technology_error("invalid cost view/outputs");
    if(research_cost_multiplier(self->player, id, &multiplier) < 0)
        return -1;
    *r0 = -1; *c0 = 0; *r1 = -1; *c1 = 0; *r2 = -1; *c2 = 0;
    if(id < 0 || id >= *self->count)
        return 1;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds cost state");
    record = definition(self->table, (size_t)id);
    if(record == NULL)
        return -1;
    for(i = 0; i < 3; ++i) {
        if(record->bytes[0x3C + i] == 0)
            continue;
        *resources[i] = field(record, 0x14 + (size_t)i * 2);
        if(*resources[i] < 0)
            continue;
        *costs[i] = half((uint32_t)((int32_t)field(record, 0x1A + (size_t)i * 2) +
                                  self->states[id].cost_delta[i]));
        if(!(multiplier <= 0.0f))
            *costs[i] = half((uint32_t)ps2_func_123350(multiplier * (float)*costs[i]));
    }
    if(*c0 <= 0) *r0 = -1;
    if(*c1 <= 0) *r1 = -1;
    if(*c2 <= 0) *r2 = -1;
    return 1;
}

int ps2_func_2E4240(const ps2_object_player_t *self, int16_t id, int32_t research,
                   int16_t *food, int16_t *wood, int16_t *stone, int16_t *gold) {
    int16_t resources[3], amounts[3];
    int16_t *outputs[4] = {food, wood, stone, gold};
    if(self == NULL || food == NULL || wood == NULL || stone == NULL || gold == NULL)
        return technology_error("missing command cost player/outputs");
    if(research == 0) {
        const ps2_object_master_t *master;
        if(id < 0 || (size_t)id >= self->master_count)
            return 1;
        if(self->master == NULL)
            return technology_error("missing command cost private master bank");
        master = self->master[id];
        if(master == NULL || (master->type != GENIE_UNIT_CREATABLE &&
                              master->type != GENIE_UNIT_BUILDING))
            return 1;
        for(int i = 0; i < 3; ++i) {
            resources[i] = master->costs[i].id;
            amounts[i] = master->costs[i].amount;
        }
    } else {
        const ps2_technology_view_t *view = self->technology;
        if(view == NULL)
            return 1;
        if(view->count == NULL)
            return technology_error("missing command cost research count");
        if(id < 0 || id >= *view->count)
            return 1;
        if(ps2_func_2D3880(view, id, &resources[0], &amounts[0],
                          &resources[1], &amounts[1], &resources[2], &amounts[2]) < 0)
            return -1;
    }
    for(int i = 0; i < 3; ++i)
        if(resources[i] >= 0 && resources[i] < 4) {
            int16_t *out = outputs[resources[i]];
            *out = half((uint32_t)((int32_t)*out + amounts[i]));
        }
    return 1;
}

int ps2_func_2E44A0(ps2_object_player_t *self, int16_t id, int32_t research) {
    int16_t costs[4] = {0};
    if(ps2_func_2E4240(self, id, research, &costs[0], &costs[1], &costs[2], &costs[3]) < 0)
        return -1;
    for(int i = 0; i < 4; ++i)
        self->resource_f3C[i] += (float)costs[i];
    return 1;
}

int ps2_func_2E4580(ps2_object_player_t *self, int16_t id, int32_t research) {
    int16_t costs[4] = {0};
    if(ps2_func_2E4240(self, id, research, &costs[0], &costs[1], &costs[2], &costs[3]) < 0)
        return -1;
    for(int i = 0; i < 4; ++i)
        self->resource_f3C[i] -= (float)costs[i];
    return 1;
}

static int add_resource(ps2_technology_view_t *self, int16_t id, float amount) {
    ps2_technology_player_view_t *player = self->player;
    if(player == NULL || player->self == NULL || player->add_resource == NULL)
        return technology_error("unbound real player vt+7C");
    return player->add_resource(player->self, id, amount, 0) < 0 ? -1 : 1;
}

int ps2_func_2D34A0(ps2_technology_view_t *self, int16_t id) {
    const ps2_technology_definition_t *record;
    const ps2_technology_app_view_t *app;
    int16_t r0, c0, r1, c1, r2, c2;
    if(!valid(self))
        return technology_error("missing technology count");
    if(id < 0 || id >= *self->count)
        return 0;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds grant state");
    if(self->states[id].status < 0 || self->states[id].status >= 3)
        return 0;
    self->states[id].status = 3;
    if(ps2_func_2D2E40(self->table, id, self->player) < 0 ||
       ps2_func_2D42A0(self) < 0)
        return -1;
    if(self->table == NULL || self->table->count == NULL)
        return technology_error("missing grant definition count");
    if(id < *self->table->count) {
        record = definition(self->table, (size_t)id);
        if(record == NULL)
            return -1;
        if(field(record, 0x36) >= 0 && record->bytes[0x3F] > 0) {
            if(add_resource(self, 21, 1.0f) < 0 ||
               ps2_func_2D3880(self, id, &r0, &c0, &r1, &c1, &r2, &c2) < 0 ||
               add_resource(self, 99, (float)((int32_t)c0 + c1 + c2)) < 0)
                return -1;
        }
    }
    if(id >= 101 && id <= 103) {
        ps2_technology_player_view_t *player = self->player;
        if(player == NULL || player->events == NULL)
            return technology_error("unbound complete 27B700 event service");
        if(ps2_func_27B700(player->events, (uint32_t)(id - 101), 0.0f, 0.0f, 0) < 0)
            return -1;
    }
    if(id >= 101 && id <= 104) {
        if(self->player == NULL || self->player->cheat_resources == NULL)
            return technology_error("missing player+00 cheat binding");
        if(*self->player->cheat_resources == 0)
            return 1;
        app = application(self);
        if(app == NULL || app->f9A6 == NULL)
            return technology_error("missing application+9A6 binding");
        if(*app->f9A6 != 0)
            return 1;
        if(add_resource(self, id == 104 ? 91 : 0, 500.0f) < 0 ||
           add_resource(self, id == 104 ? 92 : 1, 500.0f) < 0 ||
           add_resource(self, id == 104 ? 94 : 3, 500.0f) < 0 ||
           add_resource(self, id == 104 ? 93 : 2, 500.0f) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_2D3790(ps2_technology_view_t *self, int16_t id, float work) {
    const ps2_technology_definition_t *record;
    ps2_technology_state_t *state;
    float time, multiplier;
    if(!valid(self))
        return technology_error("missing research progress count");
    if(id < 0 || id >= *self->count)
        return 0;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds research progress state");
    state = &self->states[id];
    if(state->status != 2)
        return 0;
    state->progress += work;
    if(player_resources(self->player, 86) < 0)
        return -1;
    record = definition(self->table, (size_t)id);
    if(record == NULL)
        return -1;
    time = (float)field(record, 0x20);
    multiplier = self->player->resources[86];
    if(multiplier > 0.0f)
        time *= multiplier;
    if(state->progress < time + (float)state->time_delta)
        return 1;
    return ps2_func_2D34A0(self, id) < 0 ? -1 : 0;
}

int ps2_func_2D3EA0(ps2_technology_view_t *self, int16_t id, int32_t charge,
                    int16_t *failure, int16_t building) {
    const ps2_technology_definition_t *record;
    ps2_technology_state_t *state;
    int16_t location, resources[3] = {-1, -1, -1};
    float multiplier, costs[3];
    if(!valid(self))
        return technology_error("missing research admission count");
    if(id < 0 || id >= *self->count)
        goto refused;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds research admission state");
    record = definition(self->table, (size_t)id);
    if(record == NULL)
        return -1;
    location = field(record, 0x36);
    if(building >= 0 && location >= 0 && building != location)
        return 0;
    state = &self->states[id];
    if(state->status != 1)
        goto refused;
    if(research_cost_multiplier(self->player, id, &multiplier) < 0)
        return -1;
    /* Payment uses the full signed sum, unlike the UI's 16-bit cost query. */
    for(size_t i = 0; i < 3; ++i) {
        int16_t resource = field(record, 0x14 + i * 2);
        float amount;
        if(resource < 0 || record->bytes[0x3C + i] == 0)
            continue;
        if(player_resources(self->player, (size_t)resource) < 0)
            return -1;
        amount = (float)((int32_t)field(record, 0x1A + i * 2) +
                         state->cost_delta[i]);
        if(multiplier > 0.0f)
            amount = (float)ps2_func_123350(amount * multiplier);
        if(self->player->resources[resource] < amount)
            goto refused;
        resources[i] = resource;
        costs[i] = amount;
    }
    if(charge != 0) {
        float *balance = self->player->resources;
        for(size_t i = 0; i < 3; ++i) {
            int16_t resource = resources[i];
            if(resource < 0)
                continue;
            if(balance[resource] < costs[i]) {
                balance[3] -= costs[i] - balance[resource];
                balance[resource] = 0.0f;
            } else {
                balance[resource] -= costs[i];
            }
        }
        state->status = 2;
    }
    return 1;
refused:
    if(failure != NULL)
        *failure = -1;
    return 0;
}

int ps2_func_2D4110(ps2_technology_view_t *self, int16_t id, int32_t refund) {
    const ps2_technology_definition_t *record;
    ps2_technology_state_t *state;
    float multiplier;
    if(!valid(self))
        return technology_error("missing research cancel count");
    if(id < 0 || id >= *self->count)
        return 1;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds research cancel state");
    if(player_resources(self->player, 85) < 0)
        return -1;
    record = definition(self->table, (size_t)id);
    if(record == NULL)
        return -1;
    state = &self->states[id];
    if(state->status != 2)
        return 1;
    multiplier = id >= 101 && id <= 103 ? 0.0f : self->player->resources[85];
    if(refund != 0) {
        /* Cancellation restores the recorded costs without resource events. */
        for(size_t i = 0; i < 3; ++i) {
            int16_t resource = field(record, 0x14 + i * 2);
            if(resource < 0 || record->bytes[0x3C + i] == 0)
                continue;
            if(player_resources(self->player, (size_t)resource) < 0)
                return -1;
            float amount = (float)((int32_t)field(record, 0x1A + i * 2) +
                                   state->cost_delta[i]);
            if(multiplier > 0.0f)
                amount = (float)ps2_func_123350(multiplier * amount);
            self->player->resources[resource] += amount;
        }
    }
    state->status = 1;
    state->progress = 0.0f;
    return 1;
}

int ps2_func_2D42A0(ps2_technology_view_t *self) {
    const ps2_technology_table_view_t *table;
    int16_t remaining = 0;
    int32_t i;
    if(!valid(self))
        return technology_error("missing recalculation count");
    table = self->table;              /* Original retains s7 across recursion. */
    for(i = 0; i < *self->count; ++i) {
        ps2_technology_state_t *state;
        const ps2_technology_definition_t *record;
        const ps2_technology_app_view_t *app;
        int j, completed = 0;
        if(self->states == NULL || (size_t)i >= self->capacity)
            return technology_error("out-of-bounds recalculation state");
        state = &self->states[i];
        if(state->status == 2) {
            remaining = half((uint32_t)((int32_t)remaining + 1));
            continue;
        }
        if(state->status < 0 || state->status >= 2)
            continue;
        record = definition(table, (size_t)i);
        if(record == NULL)
            return -1;
        if(field(record, 0x12) > 0) {
            if(self->player == NULL || self->player->civilization == NULL)
                return technology_error("missing player civilization binding");
            if(*self->player->civilization != field(record, 0x12)) {
                state->status = -1;
                continue;
            } else {
                app = application(self);
                if(app == NULL || app->f11FD == NULL)
                    return technology_error("missing application+11FD binding");
                if(*app->f11FD != 0 && field(record, 0x34) == 0) {
                    state->status = -1;
                    continue;
                }
            }
        }
        if(i == 408) {
            app = application(self);
            if(app == NULL || app->f120A == NULL)
                return technology_error("missing application+120A binding");
            if(*app->f120A != 0) {
                state->status = -1;
                continue;
            }
            app = application(self);
            if(app == NULL || app->f1209 == NULL)
                return technology_error("missing application+1209 binding");
            if(*app->f1209 != 0) {
                state->status = -1;
                continue;
            }
        }
        remaining = half((uint32_t)((int32_t)remaining + 1));
        for(j = 0; j < 6; ++j) {
            int16_t prerequisite = field(record, 4 + (size_t)j * 2);
            if(prerequisite < 0)
                continue;
            /* Original indexes inline backing storage, not count. */
            if(self->states == NULL || (size_t)prerequisite >= self->capacity)
                return technology_error("out-of-bounds prerequisite state");
            if(self->states[prerequisite].status == 3)
                ++completed;
        }
        if(completed < field(record, 0x10)) {
            if(state->status > 0) state->status = 0;
        } else if((float)((int32_t)field(record, 0x20) + state->time_delta) <=
                  state->progress) {
            if(ps2_func_2D34A0(self, (int16_t)i) < 0)
                return -1;
            remaining = half((uint32_t)((int32_t)remaining - 1));
        } else if(state->status <= 0) {
            state->status = 1;
        }
    }
    if(remaining == 0) {
        if(player_resources(self->player, 39) < 0)
            return -1;
        if(self->player->resources[39] == 0.0f)
            self->player->resources[39] = 1.0f;
    }
    return 1;
}

int ps2_func_2D3430(ps2_technology_view_t *self, int16_t id) {
    if(!valid(self))
        return technology_error("missing revoke count");
    if(id < 0 || id >= *self->count)
        return 0;
    if(self->states == NULL || (size_t)id >= self->capacity)
        return technology_error("out-of-bounds revoke state");
    if(self->states[id].status <= 0)
        return 0;
    self->states[id].status = 0;
    if(ps2_func_2D42A0(self) < 0)
        return -1;
    return 1;
}
