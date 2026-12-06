#include "ps2_command_buffer.h"
#include "ps2_math.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int command_error(const char *message) {
    fprintf(stderr, "ps2 command buffer: %s\n", message);
    return -1;
}

static int command_valid(const ps2_command_buffer_t *self) {
    if(self == NULL || self->arena == NULL ||
       self->capacity != PS2_COMMAND_CAPACITY ||
       self->max_slot != PS2_COMMAND_CAPACITY - 1 ||
       self->write_slot >= PS2_COMMAND_CAPACITY || self->history_cursor >= 4 ||
       self->arena->cursor > PS2_COMMAND_ARENA_SIZE + 4u ||
       (self->arena->cursor & 3u) != 0)
        return command_error("invalid native buffer/arena state");
    return 1;
}

static void command_record_clear(ps2_command_record_t *record) {
    memset(record, 0, sizeof *record);
    record->processed = -1;
}

int ps2_func_197FF0(ps2_command_buffer_t *self, ps2_command_arena_t *arena) {
    if(self == NULL || arena == NULL)
        return command_error("missing native initialization storage");
    memset(self, 0, sizeof *self);
    self->arena = arena;
    self->capacity = PS2_COMMAND_CAPACITY;
    self->max_slot = PS2_COMMAND_CAPACITY - 1;
    self->sequence = 1;
    self->peak_player = self->peak_turn = -1;
    arena->cursor = 0;
    for(size_t i = 0; i <= PS2_COMMAND_CAPACITY; ++i)
        command_record_clear(&self->records[i]);
    return 1;
}

int ps2_func_198190(ps2_command_buffer_t *self) {
    if(command_valid(self) < 0)
        return -1;
    for(size_t i = 0; i <= PS2_COMMAND_CAPACITY; ++i)
        command_record_clear(&self->records[i]);
    return 1;
}

int ps2_func_1983D0(ps2_command_buffer_t *self, int32_t turn,
                    const uint8_t *data, int32_t size, int32_t origin,
                    uint32_t sequence, int32_t context_owner,
                    int32_t contributor) {
    uint32_t start, next, slot;
    ps2_command_record_t *record;
    if(command_valid(self) < 0)
        return -1;
    if(size < 0 || size > PS2_COMMAND_ARENA_SIZE || (size != 0 && data == NULL))
        return command_error("invalid native packet size/data");
    start = self->arena->cursor;
    next = (start + (uint32_t)size + 4u) & ~3u;
    if(next > 59999u) {
        start = 0;
        next = ((uint32_t)size + 4u) & ~3u;
    }
    self->arena->cursor = next;
    slot = self->write_slot++;
    if(self->write_slot == self->capacity)
        self->write_slot = 0;
    record = &self->records[slot];
    if(record->size != 0)
        command_record_clear(record);
    record->data = self->arena->data + start;
    if(size != 0)
        memcpy(self->arena->data + start, data, (size_t)size);
    record->size = size;
    record->sequence = (uint8_t)sequence;
    record->turn = turn;
    record->origin = origin;
    record->key = (uint32_t)origin * 1000u + (sequence & 0xFFu);
    record->context_owner = context_owner;
    record->processed = -1;
    if(contributor > 0 && contributor < 9) {
        int32_t *count = &self->history[contributor - 1][self->history_cursor];
        uint32_t word = (uint32_t)*count + 1u;
        memcpy(count, &word, sizeof word);
        if(self->peak < *count) {
            self->peak = *count;
            self->peak_player = contributor;
            self->peak_turn = turn;
        }
    }
    self->last_slot = slot;
    return 1;
}

int ps2_func_1985F0(ps2_command_buffer_t *self, size_t slot) {
    if(command_valid(self) < 0)
        return -1;
    if(slot >= self->capacity)
        return command_error("native acknowledgment slot outside buffer");
    self->records[slot].processed = 1;
    return 1;
}

static int command_select(ps2_command_buffer_t *self, size_t slot,
                           const uint8_t **data, int32_t *size, int write_size) {
    ps2_command_record_t *record = &self->records[slot];
    uintptr_t begin = (uintptr_t)self->arena->data, address = (uintptr_t)record->data;
    if(record->size < 1 || record->size > PS2_COMMAND_ARENA_SIZE ||
       address < begin || address - begin > PS2_COMMAND_ARENA_SIZE ||
       (size_t)record->size > PS2_COMMAND_ARENA_SIZE - (address - begin))
        return command_error("native record references invalid packet storage");
    *data = record->data;
    if(write_size)
        *size = record->size;
    return ps2_func_1985F0(self, slot);
}

int ps2_func_198620(ps2_command_buffer_t *self, const uint8_t **data,
                    int32_t *size) {
    if(command_valid(self) < 0)
        return -1;
    if(data == NULL || size == NULL)
        return command_error("missing native scan outputs");
    for(size_t i = 0; i <= self->max_slot; ++i)
        if(self->records[i].size != 0 && self->records[i].processed == -1)
            return command_select(self, i, data, size, 1);
    *data = NULL;
    return 0;
}

int ps2_func_1986A0(ps2_command_buffer_t *self, int32_t turn,
                    const uint8_t **data, int32_t *size) {
    size_t slot = PS2_COMMAND_CAPACITY;
    uint32_t key = UINT32_MAX;
    if(command_valid(self) < 0)
        return -1;
    if(data == NULL || size == NULL)
        return command_error("missing native turn outputs");
    for(size_t i = 0; i <= self->max_slot; ++i) {
        const ps2_command_record_t *record = &self->records[i];
        if(record->key != 0 && record->size != 0 && record->processed == -1 &&
           record->key < key && record->turn == turn) {
            slot = i;
            key = record->key;
        }
    }
    if(slot == PS2_COMMAND_CAPACITY) {
        *data = NULL;
        return 0;
    }
    return command_select(self, slot, data, size, *size != 0);
}

int ps2_func_198790(ps2_command_buffer_t *self, int32_t turn) {
    if(command_valid(self) < 0)
        return -1;
    if(turn == self->sequence_turn) {
        self->sequence = (uint8_t)(self->sequence + 1u);
        return self->sequence == 0xFFu ? 0 : self->sequence;
    }
    self->sequence = 1;
    self->sequence_turn = turn;
    return 1;
}

int ps2_func_198270(ps2_command_buffer_t *self, uint32_t first, uint32_t last) {
    int count = 0;
    if(command_valid(self) < 0)
        return -1;
    for(size_t i = 0; i <= self->max_slot; ++i) {
        uint32_t turn = (uint32_t)self->records[i].turn;
        if((turn < first || turn > last) && (first != 0 || last != 0))
            continue;
        ++count;
        if(self->records[i].size != 0 && ps2_func_1985F0(self, i) < 0)
            return -1;
    }
    return count;
}

int ps2_func_198330(ps2_command_buffer_t *self, int32_t origin) {
    if(command_valid(self) < 0)
        return -1;
    for(size_t i = 0; i <= self->max_slot; ++i)
        if(self->records[i].origin == origin && self->records[i].size != 0 &&
           self->records[i].processed == -1 && ps2_func_1985F0(self, i) < 0)
            return -1;
    return 1;
}

int ps2_command_comms_init(ps2_command_comms_t *self,
                           ps2_command_buffer_t *buffer,
                           uint32_t configured_slots,
                           int network_session_active,
                           void (*publish)(void *, uint32_t, uint32_t, int32_t),
                           void *userdata) {
    uint8_t count = (uint8_t)configured_slots;
    if(self == NULL || publish == NULL || count >= PS2_COMMAND_SLOT_COUNT)
        return command_error("invalid native comms storage/publisher/slot count");
    if(command_valid(buffer) < 0)
        return -1;
    memset(self, 0, sizeof *self);
    self->buffer = buffer;
    self->slot_count = count;
    self->current_turn = 4;
    self->delivery_delay = 2;
    self->state = 3;
    self->network_session_active = network_session_active;
    self->publish = publish;
    self->publish_userdata = userdata;
    return 1;
}

int ps2_func_18A840(ps2_command_comms_t *self, const uint8_t *data, int32_t size,
                    int32_t context_owner, int32_t contributor) {
    int32_t turn;
    uint32_t word;
    int sequence;
    if(self == NULL)
        return command_error("missing native comms field view");
    if(command_valid(self->buffer) < 0)
        return -1;
    if(self->network_mode != 0)
        return command_error("18F910/1898B0 network submission is not ported");
    if(size < 0 || size > PS2_COMMAND_ARENA_SIZE || (size != 0 && data == NULL))
        return command_error("invalid native comms packet size/data");
    word = (uint32_t)self->current_turn + self->delivery_delay;
    memcpy(&turn, &word, sizeof turn);
    sequence = ps2_func_198790(self->buffer, self->current_turn);
    if(sequence < 0)
        return -1;
    return ps2_func_1983D0(self->buffer, turn, data, size, self->origin,
                          (uint32_t)sequence, context_owner, contributor);
}

int ps2_func_18A810(ps2_command_comms_t *self, const uint8_t *data, int32_t size,
                    int32_t contributor) {
    return ps2_func_18A840(self, data, size, 0, contributor);
}

int ps2_func_18A780(ps2_command_comms_t *self, const uint8_t **data, int32_t *size) {
    int result;
    int32_t native_size = 1;
    if(self == NULL || data == NULL || size == NULL)
        return command_error("missing native comms polling view");
    if(self->state == 3 || self->network_mode == 0)
        result = ps2_func_198620(self->buffer, data, &native_size);
    else
        result = ps2_func_1986A0(self->buffer, self->current_turn, data, &native_size);
    if(result >= 0)
        self->last_poll_timestamp = self->poll_timestamp;
    if(result > 0)
        *size = native_size;
    return result;
}

int ps2_func_18A9C0(ps2_command_comms_t *self) {
    if(self == NULL)
        return command_error("missing native comms processing view");
    if(self->network_mode != 0)
        return command_error("18A9C0 network peer processing is not ported");
    return self->state == 4 ? 0 : -1;
}

static int command_set_state(ps2_command_comms_t *self, int32_t state,
                             uint32_t subtype, int32_t origin) {
    if(self == NULL || self->publish == NULL)
        return command_error("missing native comms notification publisher");
    self->state = state;
    self->publish(self->publish_userdata, 0x400, subtype, origin);
    return 1;
}

int ps2_func_190B90(ps2_command_comms_t *self, int32_t origin) {
    return command_set_state(self, 5, 0x17A3, origin);
}

int ps2_func_190BB0(ps2_command_comms_t *self, int32_t origin) {
    return command_set_state(self, 4, 0x17A2, origin);
}

int ps2_func_190CB0(ps2_command_comms_t *self) {
    if(self == NULL)
        return command_error("missing native comms pause view");
    if(self->network_mode != 0)
        return command_error("190CB0 network pause is not ported");
    return ps2_func_190BB0(self, self->origin);
}

int ps2_func_190D30(ps2_command_comms_t *self) {
    if(self == NULL)
        return command_error("missing native comms resume view");
    if(self->network_mode != 0)
        return command_error("190D30 network resume is not ported");
    return ps2_func_190B90(self, self->origin);
}

static int command_slot_change_valid(const ps2_command_comms_t *self,
                                      uint32_t slot, int32_t state) {
    if(self == NULL || self->slot_count >= PS2_COMMAND_SLOT_COUNT)
        return command_error("invalid native comms slot view");
    if(slot == 0 || slot > self->slot_count)
        return 0;
    if(self->publish == NULL)
        return command_error("missing native comms slot publisher");
    if(self->network_mode != 0 || self->network_session_active)
        return command_error("190EF0 network slot updates are not ported");
    if(state < 0 || state > 6)
        return command_error("1920C0 unknown slot-state labels are not ported");
    if((state == 2 || state == 5 || state == 6) && self->slot_peers[slot] != 0)
        return command_error("1920C0 network peer lookup is not ported");
    return 1;
}

int ps2_func_190EF0(ps2_command_comms_t *self, uint32_t slot, int32_t state) {
    int valid = command_slot_change_valid(self, slot, state);
    if(valid <= 0)
        return valid < 0 ? -1 : 1;
    self->slot_states[slot] = state;
    if(state == 0 || state == 1 || state == 3 || state == 4) {
        self->slot_peers[slot] = 0;
        self->slot_ready[slot] = state == 1 || state == 4;
        self->publish(self->publish_userdata, 0x400, 0x17AC, 0);
    } else if(state == 6) {
        self->slot_ready[slot] = 1;
    }
    self->publish(self->publish_userdata, 0x400, 0x17AE, 0);
    if(self->host != 0 && self->state == 3)
        self->slot_update_pending = 1;
    return 1;
}

int ps2_func_37D040(ps2_command_comms_t *self, uint8_t scenario_file_mode,
                    uint8_t orders[8]) {
    if(orders == NULL)
        return command_error("missing native setup-dialog slot orders");
    for(uint32_t slot = 1; slot < PS2_COMMAND_SLOT_COUNT; ++slot)
        if(command_slot_change_valid(self, slot, slot == 1 ? 2 : slot == 9 ? 0 : 4) < 0)
            return -1;
    if(scenario_file_mode == 0)
        for(size_t i = 0; i < 8; ++i)
            orders[i] = (uint8_t)(i + 1);
    for(uint32_t slot = 1; slot < PS2_COMMAND_SLOT_COUNT; ++slot)
        if(ps2_func_190EF0(self, slot, slot == 1 ? 2 : slot == 9 ? 0 : 4) < 0)
            return -1;
    return 1;
}

int ps2_func_189B40(ps2_command_comms_t *self) {
    if(self == NULL)
        return command_error("missing native comms reset view");
    if(self->sync_pending != 0 && self->sync_resource_active)
        return command_error("189BC0 synchronization resource release is not ported");
    if((self->buffer != NULL && command_valid(self->buffer) < 0) ||
       (self->secondary_buffer != NULL && command_valid(self->secondary_buffer) < 0))
        return -1;
    if(self->buffer != NULL && ps2_func_198270(self->buffer, 0, 0) < 0)
        return -1;
    if(self->secondary_buffer != NULL &&
       ps2_func_198270(self->secondary_buffer, 0, 0) < 0)
        return -1;
    self->current_turn = 0;
    self->sync_pending = 0;
    return 1;
}

int ps2_command_prepare_tutorial_slots(ps2_command_comms_t *self,
                                       ps2_command_player_setup_t *setup,
                                       const int32_t active[9],
                                       const int32_t human[9]) {
    ps2_command_player_setup_t prepared;
    size_t count = 0, human_slot = 9;
    if(setup == NULL || active == NULL || human == NULL)
        return command_error("missing native tutorial player setup inputs");
    prepared = *setup;
    for(size_t source = 0; source < 9; ++source) {
        if(active[source] == 0)
            continue;
        prepared.source_players[count] = (int32_t)source;
        prepared.orders[count] = (uint8_t)(source + 1);
        prepared.enabled[count] = 1;
        if(human_slot == 9 && human[source] == 1)
            human_slot = count;
        ++count;
    }
    if(count == 0)
        return 0;
    for(uint32_t slot = 1; slot < PS2_COMMAND_SLOT_COUNT; ++slot)
        if(command_slot_change_valid(self, slot, slot == 1 ? 2 : slot <= count ? 4 : 0) < 0)
            return -1;
    if(human_slot != 9) {
        int32_t source = prepared.source_players[0];
        uint8_t order = prepared.orders[0];
        prepared.source_players[0] = prepared.source_players[human_slot];
        prepared.orders[0] = prepared.orders[human_slot];
        prepared.source_players[human_slot] = source;
        prepared.orders[human_slot] = order;
    }
    prepared.player_count = (uint8_t)count;
    *setup = prepared;
    for(uint32_t slot = 1; slot < PS2_COMMAND_SLOT_COUNT; ++slot)
        if(ps2_func_190EF0(self, slot, slot == 1 ? 2 : slot <= count ? 4 : 0) < 0)
            return -1;
    return 1;
}

static uint32_t command_word(const uint8_t *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static void command_put_word(uint8_t *data, uint32_t word) {
    for(size_t i = 0; i < 4; ++i)
        data[i] = (uint8_t)(word >> (i * 8));
}

static float command_float(const uint8_t *data) {
    uint32_t word = command_word(data);
    float value;
    memcpy(&value, &word, sizeof value);
    return value;
}

static int command_manager_valid(const ps2_command_manager_t *self) {
    if(self == NULL || self->comms == NULL || self->guard == NULL ||
       self->clock == NULL ||
       self->pending_count > PS2_COMMAND_CONSTRUCTION_CAPACITY ||
       (self->previous != NULL && self->previous_size < 1))
        return command_error("invalid native command manager view");
    return command_valid(self->comms->buffer);
}

int ps2_command_manager_init(ps2_command_manager_t *self,
                             ps2_command_comms_t *comms,
                             ps2_command_flush_guard_t *guard,
                             uint32_t (*clock)(void *), void *userdata) {
    if(self == NULL || comms == NULL || guard == NULL || clock == NULL)
        return command_error("missing native command manager storage/bindings");
    if(command_valid(comms->buffer) < 0)
        return -1;
    self->comms = comms;
    self->guard = guard;
    self->clock = clock;
    self->clock_userdata = userdata;
    self->previous = NULL;
    self->previous_size = 0;
    self->previous_time = 0;
    self->pending_count = 0;
    return 1;
}

void ps2_command_manager_release(ps2_command_manager_t *self) {
    if(self != NULL) {
        free(self->previous);
        self->previous = NULL;
        self->previous_size = 0;
        self->comms = NULL;
        self->pending_count = 0;
    }
}

int ps2_func_19EF50(ps2_command_manager_t *self,
                    const ps2_command_construction_t *construction) {
    uint8_t *data;
    if(command_manager_valid(self) < 0)
        return -1;
    if(construction == NULL || self->pending_count == PS2_COMMAND_CONSTRUCTION_CAPACITY)
        return command_error("missing construction or native pending list full");
    data = self->pending[self->pending_count++];
    data[0] = 10;
    data[1] = 1;
    data[2] = construction->player;
    data[3] = construction->flags;
    command_put_word(data + 4, (uint32_t)construction->object_id);
    data[8] = (uint8_t)construction->master_id;
    data[9] = (uint8_t)((uint32_t)construction->master_id >> 8);
    data[10] = construction->option;
    command_put_word(data + 12, (uint32_t)construction->target);
    data[16] = construction->mode;
    for(size_t i = 0; i < 4; ++i) {
        uint32_t word;
        memcpy(&word, &construction->coordinates[i], sizeof word);
        command_put_word(data + 20 + i * 4, word);
    }
    data[36] = construction->tail0;
    data[37] = construction->tail1;
    if(construction->master_id == 700 || construction->master_id == 729)
        command_put_word(data + 32, 0);
    return 1;
}

static int command_same_construction(const uint8_t *a, const uint8_t *b) {
    if(a[3] != b[3] || a[8] != b[8] || a[9] != b[9] || a[10] != b[10] ||
       command_word(a + 12) != command_word(b + 12) || a[16] != b[16] ||
       a[36] != b[36] || a[37] != b[37])
        return 0;
    for(size_t i = 0; i < 4; ++i)
        if(command_float(a + 20 + i * 4) != command_float(b + 20 + i * 4))
            return 0;
    return 1;
}

int ps2_func_19EFF0(ps2_command_manager_t *self) {
    size_t first = 0;
    if(command_manager_valid(self) < 0)
        return -1;
    if(!self->guard->initialized) {
        self->guard->initialized = 1;
        self->guard->entered = 0;
    }
    if(self->pending_count == 0 || self->guard->entered)
        return 1;
    self->guard->entered = 1;
    while(first < self->pending_count) {
        size_t last = first, count;
        int32_t size;
        uint8_t *data;
        while(last + 1 < self->pending_count &&
              command_same_construction(self->pending[last], self->pending[last + 1]))
            ++last;
        count = last - first + 1;
        size = count > 1 ? 40 + (int32_t)count * 4 : 40;
        data = malloc((size_t)size);
        if(data == NULL) {
            command_error("native construction packet allocation failed");
            goto failed;
        }
        memcpy(data, self->pending[last], 40);
        data[1] = (uint8_t)count;
        if(count > 1)
            for(size_t i = 0; i < count; ++i)
                memcpy(data + 40 + i * 4, self->pending[first + i] + 4, 4);
        if(ps2_func_19E680(self, data, size, data[2]) < 0) {
            free(data);
            goto failed;
        }
        first = last + 1;
    }
    self->pending_count = 0;
    self->guard->entered = 0;
    return 1;

failed:
    self->pending_count -= first;
    if(first != 0)
        memmove(self->pending, self->pending[first], self->pending_count * 40);
    self->guard->entered = 0;
    return -1;
}

static int command_packet_valid(const uint8_t *data, int32_t size) {
    size_t required;
    if(data == NULL || size < 1 || size > PS2_COMMAND_ARENA_SIZE)
        return command_error("invalid owned native command packet");
    if(data[0] > 3)
        return 1;
    if(data[0] == 1) {
        if(size < 4)
            return command_error("truncated native stop command header");
        required = 4u + (size_t)data[1] * 4u;
    } else {
        if(size < 20)
            return command_error("truncated native order command header");
        required = 20u + (size_t)data[8] * 4u;
    }
    return (size_t)size >= required ? 1
        : command_error("truncated native command object list");
}

static int command_duplicate(ps2_command_manager_t *self, const uint8_t *data,
                              int32_t size) {
    const uint8_t *previous = self->previous;
    size_t count, offset;
    uint32_t word;
    int32_t elapsed;
    if(previous == NULL || self->previous_size != size || previous[0] != data[0])
        return 0;
    word = self->clock(self->clock_userdata) - self->previous_time;
    memcpy(&elapsed, &word, sizeof elapsed);
    if(elapsed >= 500 || data[0] > 3)
        return 0;
    if(data[0] == 1) {
        count = data[1];
        offset = 4;
        if(previous[1] != count)
            return 0;
    } else {
        count = data[8];
        offset = 20;
        if(previous[8] != count ||
           command_word(previous + 4) != command_word(data + 4))
            return 0;
        for(size_t i = 12; i <= 16; i += 4)
            if((uint16_t)ps2_func_123350(command_float(previous + i)) !=
               (uint16_t)ps2_func_123350(command_float(data + i)))
                return 0;
    }
    return memcmp(previous + offset, data + offset, count * 4) == 0;
}

int ps2_func_19E680(ps2_command_manager_t *self, uint8_t *data, int32_t size,
                    int32_t contributor) {
    int duplicate;
    if(command_manager_valid(self) < 0 || command_packet_valid(data, size) < 0)
        return -1;
    if(data == self->previous)
        return command_error("owned native packet aliases prior allocation");
    if(ps2_func_19EFF0(self) < 0)
        return -1;
    duplicate = command_duplicate(self, data, size);
    if(!duplicate && ps2_func_18A810(self->comms, data, size, contributor) < 0)
        return -1;
    free(self->previous);
    self->previous = data;
    self->previous_size = size;
    self->previous_time = self->clock(self->clock_userdata);
    return !duplicate;
}
