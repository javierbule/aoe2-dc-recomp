/* Scenario files of every data version, written here field by field in the
 * order 0x239410, 0x304460, 0x332450 and 0x203210 read them. */
#include "ps2_campaign.h"
#include "ps2_scenario.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t file[1 << 18];
static size_t used;

static void bytes(const void *p, size_t n) {
    assert(used + n <= sizeof(file));
    memcpy(file + used, p, n);
    used += n;
}
static void w8(int v) { uint8_t b = (uint8_t)v; bytes(&b, 1); }
static void w16(int v) { int16_t b = (int16_t)v; bytes(&b, 2); }
static void w32(int32_t v) { bytes(&v, 4); }
static void wf(float v) { bytes(&v, 4); }
static void fill(int v, size_t n) { while(n-- > 0) w8(v); }
static void text(const char *s) { w16((int)strlen(s)); bytes(s, strlen(s)); }
static void name256(int i) {
    char b[256] = {0};
    snprintf(b, sizeof(b), "Player %d", i);
    bytes(b, sizeof(b));
}

/* v is the version in hundredths: 100..120. */
static void scenario(int v) {
    int i, k;
    wf((float)(v / 100.0));
    if(v > 113) for(i = 0; i < 16; ++i) name256(i);
    if(v >= 116) for(i = 0; i < 16; ++i) w32(-1);
    if(v > 113) for(i = 0; i < 16; ++i) { w32(i < 2); w32(1); w32(7 + i); w32(4); }
    if(v >= 107) w8(1);
    w16(1); w16(2); w32(3);                       /* 2D4B80 */
    w32(10); w8(1); w16(2); w8(3); w32(4); w32(5); w32(6);
    w16(7); w16(8); w16(-1); w16(9); w16(-1);
    text("Instructions");
    if(v >= 116) for(k = 0; k < 5; ++k) w32(-1);
    text("Message0.");
    if(v >= 111) for(k = 1; k < 5; ++k) text("MessageN.");
    text("pre"); text("win"); text("lose");
    if(v >= 109) text("map");
    if(v >= 110) {                                /* 201300, 3x2 pixels */
        w32(1); w32(3); w32(2); w16(1);
        fill(0x5A, 0x428 + 4 * 2);
    }
    for(i = 0; i < 16; ++i) text("ai");
    for(i = 0; i < 16; ++i) text("plan");
    if(v >= 108) for(i = 0; i < 16; ++i) text("person");
    if(v >= 120) fill(2, 16);
    if(v > 102) w32(-99);

    if(v <= 113) for(i = 0; i < 16; ++i) name256(i);   /* 304460 */
    for(i = 0; i < 16; ++i) {
        if(v <= 113) w32(i < 2);
        for(k = 0; k < 4; ++k) w32(1000 * k + i);
        if(v > 113) { if(v >= 117) { w32(55); w32(66); } }
        else { w32(1); w32(7 + i); w32(4); }
    }
    if(v > 102) w32(-99);
    for(k = 0; k < 6; ++k) w32(20 + k);
    w32(77);
    if(v >= 113) { w32(1); w32(901); w32(9001); }
    for(k = 0; k < 256; ++k) w32(k & 3);
    fill(0x11, 16 * 0x2D0);
    if(v > 102) w32(-99);
    if(v == 101) for(i = 0; i < 16; ++i) for(k = 0; k < 16; ++k) w32(100 * i + k);
    if(v >= 102) for(k = 0; k < 16; ++k) w32(300 + k);
    if(v >= 118) {
        fill(1, 0x40); fill(2, 0x780); fill(3, 0x40); fill(4, 0x780);
        fill(5, 0x40); fill(6, 0x500);
    } else if(v > 103) {
        for(k = 0; k < 0x140; ++k) w32(k);
    }
    if(v > 104) { w32(31); if(v >= 112) { w32(32); w32(33); } }
    if(v > 105) for(k = 0; k < 16; ++k) w32(k % 5);
    if(v > 102) w32(-99);
    if(v >= 119) { w32(12); w32(13); }
}

static void check_scenario(const ps2_scenario_t *s, int v) {
    assert(strcmp(s->player_name[1], "Player 1") == 0);
    assert(s->f19B0[0] == 1 && s->f19B0[1] == 1 && s->f19B0[2] == 0);
    assert(s->f1930[3] == 1 && s->f1970[3] == 10 && s->f18F0[3] == 4);
    assert(s->timeline->count == 1 && s->timeline->first->f14 == 6 && s->timeline->first->f28 == 9);
    assert(strcmp(s->instructions, "Instructions") == 0);
    assert(strcmp(s->message[0], "Message0") == 0);
    assert((s->message[4] != NULL) == (v >= 111));
    assert(strcmp(s->cinematic[2], "lose") == 0);
    assert(strcmp(s->cinematic[3], v >= 109 ? "map" : "") == 0);
    assert((s->bitmap != NULL) == (v >= 110));
    assert(strcmp(s->ai_name[15], "ai") == 0 && strcmp(s->city_plan_name[15], "plan") == 0);
    assert(strcmp(s->personality_name[15], v >= 108 ? "person" : "RandomGame") == 0);
    assert(s->ai_type[15] == (v >= 120 ? 2 : 1));
    assert(s->resources[2][3] == 3002);
    if(v > 113)
        assert(s->resources[2][4] == (v >= 117 ? 55 : 100) && s->resources[2][5] == (v >= 117 ? 66 : 0));
    assert(s->f1B74[0] == (v >= 107) && s->f1B74[5] == 25 && s->f4CCC == 77);
    assert(s->f5224 == (v >= 113 ? 1 : 4) && s->f5228 == (v >= 113 ? 901 : 900));
    assert(s->f522C == (v >= 113 ? 9001 : 9000));
    assert(s->f488C[1][2] == 2 && s->f1B8C[15][11][0x3B] == 0x11);
    assert(s->f4C8C[4] == (v == 100 ? 0 : v == 101 ? 1504 : 304)); /* 1.01: the last of 16 */
    assert(s->f5270[1][2] == (v >= 118 ? 0x02020202 : v > 103 ? 32 : -1));
    assert(s->f51D8[0] == (v > 104 ? 31 : 0) && s->f51D8[2] == (v >= 112 ? 33 : 0));
    assert(s->f51E4[4] == (v > 105 ? 4 : 0));
    assert(s->f61F0 == (v >= 119 ? 12 : -1) && s->f61F4 == (v >= 119 ? 13 : -1));
}

static void victory(float version) {
    if(version > 0.0f) wf(version);
    w32(1); w8(1);
    w8(3); w32(1); w32(1); for(int k = 0; k < 8; ++k) w32(40 + k);
    w8(1); w8(2); w8(3);
    if(version >= 1.0f) { w32(0); w32(0); }
    if(version >= 2.0f) { w32(0); w32(0); }
}

static void world(int v, const char word[4]) {
    static const ps2_scn_triggers_t none = {.version = 1.6};
    uint8_t *trig = NULL;
    size_t trig_size = 0;
    int early = memcmp(word, "1.17", 4) < 0;
    used = 0;
    w32(4); fill(0, 4);
    w32(500);
    scenario(v);
    w32(4); w32(3); for(int k = 0; k < 12; ++k) { w8(k & 1); w8(1); w8(9); }
    w32(3);
    for(int i = 1; i < 3; ++i) { wf(1); wf(2); wf(3); wf(4); wf(5); wf(6); }
    for(int i = 0; i < 3; ++i) {
        w32(1); wf(1.5f); wf(2.25f); wf(0); w32(90 + i); w16(i == 1 ? 0x66 : 4); w8(2); wf(0.5f);
        if(memcmp(word, "1.14", 4) != 0) w16(6);
        w32(-1);
    }
    w32(3);
    for(int i = 1; i < 3; ++i) {
        text("Name"); wf(1); wf(2); w16(3); w16(4); w8(1);
        w16(3); w8(0); w8(1); w8(3);
        for(int k = 0; k < 9; ++k) w32(k);
        if(!early) w32(8);
        victory(2.0f);
    }
    assert(ps2_scn_triggers_encode(&none, &trig, &trig_size) == 0);
    bytes(trig, trig_size);
    free(trig);
}

static void check_world(int v, const char word[4]) {
    static ps2_scn_world_t w;
    int fd;
    world(v, word);
    fd = ps2_func_219FB0(file, (uint32_t)used, 0, 0);
    assert(fd >= 0);
    assert(ps2_func_314710(&w, fd, NULL, word, NULL) == 1);
    assert((size_t)w.end_pos == used);
    check_scenario(&w.scenario, v);
    assert(w.next_object_id == 500 && w.map.width == 4 && w.map.height == 3);
    assert(w.player_count == 3 && w.player[2].unit_count == 1 && w.player[2].units[0].id == 92);
    assert(w.player[1].units[0].y == 2.5f);
    assert(w.player[1].units[0].frame == (memcmp(word, "1.14", 4) == 0 ? -1 : 6));
    assert(w.player[1].attr[3] == 3.0f && w.player[1].attr[2] == 4.0f && w.player[1].attr[9] == 6.0f);
    assert(strcmp(w.player[1].name, "Name") == 0 && w.player[1].victory.count == 1);
    ps2_scn_world_release(&w);
}

/* 0x203210 reads up to 1.05 and nothing above it. */
static void check_old_player(void) {
    static const int32_t map[9] = {0, 2, 1, -1, -1, -1, -1, -1, -1};
    for(int v = 100; v <= 106; ++v) {
        ps2_scn_player_t p;
        int fd;
        memset(&p, 0, sizeof(p));
        used = 0;
        if(v <= 105) {
            text("Old"); wf(10); wf(20); w16(1); w16(2);
            if(v > 100) w8(5);
            for(int k = 0; k < 0x1D; ++k) wf((float)k);
            w16(4); w8(3); w8(0); w8(1); w8(3);
            victory(0.0f);
        }
        w8(0xEE);
        fd = ps2_func_219FB0(file, (uint32_t)used, 0, 0);
        ps2_func_2DDA20(&p, fd, map, (float)(v / 100.0), 1, 3);
        assert((size_t)ps2_memfile_tell(fd) == used - 1);
        assert(p.attr[0x1E] == 0.0f && p.attr[0x15] == 0.0f);
        if(v <= 105) {
            assert(strcmp(p.name, "Old") == 0 && p.view_y == 20.0f && p.fC76 == 2);
            assert(p.fC58 == (v > 100 ? 5 : 0) && p.attr[0x1C] == 28.0f);
            /* File player 1 is world player 2; "own" goes by the file index. */
            assert(p.stance[0] == 0 && p.stance[2] == 1 && p.stance[1] == 3 && p.stance[3] == 0);
            assert(p.relation[2] == 0 && p.relation[1] == 1);
            assert(p.victory.count == 1 && p.victory.entries[0].player == 2);
        } else {
            assert(p.name == NULL && p.victory.count == 0);
        }
        ps2_func_226BF0(fd);
        free(p.name);
        free(p.victory.entries);
        free(p.victory.points);
    }
}

int main(void) {
    static const char words[6][5] = {"1.14", "1.15", "1.16", "1.17", "1.18", "1.19"};
    for(int v = 100; v <= 120; ++v)
        for(int k = 0; k < 6; ++k)
            check_world(v, words[k]);
    check_old_player();
    puts("ps2 scenario old versions: ok");
    return 0;
}
