/* PS2_RULES_HEIGHTS: blows from above and over a cliff (277450), relics in a
 * building that shoots (2709B0), meat spoilt by soldiers (276CA0). And what is
 * remembered under the fog in a saved game. */
#include "ps2_live_test_game.h"
#include "ps2_combat.h"

enum { DEER = 65, CLIFF = 264, WATCH_TOWER = 79, BUSH = 59, SEED = 5 };

static float factor(ps2_live_world_t *w, const ps2_object_t *a, const ps2_object_t *b) {
    float f = 0.0f;
    assert(ps2_func_368B60(a, b, &w->combat_damage_view, &f) == 1);
    return f;
}

static void check_heights(int rules) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *a, *b, *cliff, *tower;
    float from[2], to[2], f, g;
    find_field(w, 9.0f, from, to);
    a = ps2_live_world_spawn_unit(w, 1, ARCHER, from[0], from[1], 0.0f, 2);
    b = ps2_live_world_spawn_unit(w, 2, MILITIA, to[0], to[1], 0.0f, 2);
    tower = ps2_live_world_spawn_unit(w, 1, WATCH_TOWER, from[0], from[1] - 3.0f, 0.0f, 2);
    assert(a != NULL && b != NULL && tower != NULL);
    a->z = b->z = tower->z = 1.0f;
    assert(factor(w, a, b) == 1.0f && factor(w, b, a) == 1.0f);
    a->z = 2.0f;
    assert(factor(w, a, b) == (now ? 1.25f : 1.0f) && factor(w, b, a) == 0.75f);
    a->z = 1.0f;

    /* Each picture of a cliff looks down one way: never both. */
    cliff = ps2_live_world_spawn_unit(w, 0, CLIFF, (from[0] + to[0]) / 2.0f, from[1], 0.0f, 2);
    assert(cliff != NULL && cliff->master->unit_class == 0x22);
    for(int k = 0, over = 0; k < PS2_CLIFF_ARC_COUNT; ++k) {
        cliff->heading = (uint8_t)k;
        f = factor(w, a, b);
        g = factor(w, b, a);
        assert(!(f > 1.0f && g > 1.0f) && (now || (f == 1.0f && g == 1.0f)));
        over += f > 1.0f || g > 1.0f;
        if(k == PS2_CLIFF_ARC_COUNT - 1)
            assert(now ? over > 5 : over == 0);
    }
    cliff->heading = 1; /* 1.58 to 4.70: it is seen from its top looking west */
    assert(factor(w, b, a) == (now ? 1.25f : 1.0f) && factor(w, a, b) == 1.0f);

    tower->f16C = 1;
    a->z = b->z = 1.0f;
    assert(fabsf(factor(w, tower, b) - (now ? 1.1f : 1.0f)) < 1e-6f);
    assert(factor(w, a, tower) == 1.0f);
    tower->f16C = 0;
    stop(w, session);
}

static void check_meat(int rules, int killer, int left) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_technology_attack_t blow = {.kind = 4, .amount = 500};
    ps2_object_t *man, *deer;
    float from[2], to[2];
    find_field(w, 9.0f, from, to);
    man = ps2_live_world_spawn_unit(w, 1, (int16_t)killer, from[0], from[1], 0.0f, 2);
    deer = ps2_live_world_spawn_unit(w, 0, DEER, from[0] + 1.0f, from[1], 0.0f, 2);
    assert(man != NULL && deer != NULL && deer->master->unit_class == 9);
    assert(deer->carried_amount > 0.0f);
    assert(ps2_func_274320(deer, 1.0f, 1, &blow, man->owner, man, &w->combat_damage_view) >= 0);
    assert(deer->hitpoints < 1.0f && (deer->carried_amount > 0.0f) == left);
    ticks(w, 40);
    reload(&w, &session, SEED);
    stop(w, session);
}

static int remembered(const ps2_live_world_t *w, int32_t *first) {
    int n = 0;
    for(int32_t i = w->registry.capacity - 1; i >= 0; --i) {
        const ps2_object_t *o = w->registry.objects[i];
        if(o != NULL && o->pool_type == 0x19) {
            assert(o->owner != NULL && o->master != NULL);
            *first = i;
            ++n;
        }
    }
    return n;
}

/* A bush seen once and lost under the fog is still drawn, also after loading. */
static void check_memory(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *scout, *bush;
    float from[2], to[2], f84;
    int32_t id = -1, owner, source;
    int count;
    find_field(w, 9.0f, from, to);
    bush = ps2_live_world_spawn_unit(w, 0, BUSH, to[0], to[1], 0.0f, 2);
    scout = ps2_live_world_spawn_unit(w, 1, SCOUT, to[0] - 3.0f, to[1], 0.0f, 2);
    assert(bush != NULL && scout != NULL);
    ticks(w, 10);
    assert(ps2_live_world_destroy_object(w, scout) >= 0);
    ticks(w, 200);
    assert(bush->vtable->state7(bush) >= 0); /* picked bare */
    ticks(w, 10);
    count = remembered(w, &id);
    assert(count >= 1);
    owner = w->registry.objects[id]->owner->number;
    source = w->registry.objects[id]->ghost_id;
    f84 = w->registry.objects[id]->x;
    reload(&w, &session, SEED);
    assert(remembered(w, &id) == count && w->registry.objects[id]->owner->number == owner &&
           w->registry.objects[id]->ghost_id == source && w->registry.objects[id]->x == f84);
    ticks(w, 100);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_heights(PS2_RULES_PERSONALITY);
    check_heights(PS2_RULES_CURRENT);
    check_meat(PS2_RULES_PERSONALITY, MILITIA, 1);
    check_meat(PS2_RULES_CURRENT, MILITIA, 0);
    check_meat(PS2_RULES_CURRENT, VILLAGER, 1);
    check_memory();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live heights: ok");
    return 0;
}
