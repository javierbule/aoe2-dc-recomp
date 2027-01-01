#include "ps2_score.h"

#include <string.h>
#include <stdio.h>

#include "ps2_math.h"

int ps2_score_history_second(ps2_score_history_t *h, ps2_event_t *head,
                             float civilian, float military) {
    int i;
    if(h == NULL || h->count < 0 || h->count > PS2_SCORE_HISTORY_SAMPLES) {
        fprintf(stderr, "ps2_score: invalid history recorder\n");
        return 0;
    }
    if(h->interval == 0)
        h->interval = 30;
    if(++h->seconds < h->interval)
        return 0;
    h->seconds -= h->interval;
    if(h->count == PS2_SCORE_HISTORY_SAMPLES) {
        for(i = 0; i < PS2_SCORE_HISTORY_SAMPLES / 2; ++i)
            h->samples[i] = h->samples[i * 2];
        h->count /= 2;
        h->interval *= 2;
        for(i = 0; head != NULL && i < PS2_EVENT_POOL_COUNT; ++i, head = head->next)
            head->gate >>= 1;
    }
    if(civilian + military < 0.0f) {
        civilian = military = 0.0f;
    }
    h->samples[h->count].civilian = (int16_t)ps2_func_123350(civilian);
    h->samples[h->count].military = (int16_t)ps2_func_123350(military);
    ++h->count;
    return 1;
}

int ps2_score_battle_sample(ps2_score_battle_t *b, const float *r, const ps2_event_view_t *events) {
    static const uint8_t ids[PS2_SCORE_BATTLE_LOSSES] = {170, 172, 152, 153};
    int32_t now[PS2_SCORE_BATTLE_LOSSES], all = 0, taken = 0;
    float strong = 0.0f, size = 0.0f, most = 0.0f;
    int foe = 0, result = 1;
    for(int i = 0; i < PS2_SCORE_BATTLE_LOSSES; ++i) {
        now[i] = ps2_func_123350(r[ids[i]]);
        all += now[i] - b->value[i];
        if(i < 2)
            taken += now[i] - b->value[i];
        b->value[i] = now[i];
    }
    if(b->worth >= 1) {
        strong = (float)taken / (float)b->worth;
        size = (float)all / (float)b->worth;
    }
    if((double)strong >= 0.12) { /* 4E27E8 */
        b->fighting = 1;
        b->size += size;
    } else if(b->fighting) {
        if((double)b->size >= 0.15) { /* 4E27F0 */
            for(int i = 0; i < PS2_SCORE_BATTLE_FOES; ++i) {
                const int32_t from = ps2_func_123350(r[110 + i]) + ps2_func_123350(r[126 + i]);
                const float part = b->worth >= 1 ? (float)(from - b->foe[i]) / (float)b->worth
                                                 : 0.0f;
                if(most < part) {
                    most = part;
                    foe = i + 1;
                }
            }
            result = ps2_func_27B700(events, 11, (float)foe, b->size, 0);
        }
        b->fighting = 0;
        b->size = 0.0f;
    }
    b->worth = ps2_func_123350(r[164]) + ps2_func_123350(r[165]);
    if(!b->fighting)
        for(int i = 0; i < PS2_SCORE_BATTLE_FOES; ++i)
            b->foe[i] = ps2_func_123350(r[110 + i]) + ps2_func_123350(r[126 + i]);
    return result < 0 ? -1 : 1;
}

void ps2_score_timeline_heights(const ps2_score_summary_t *sm, int sample,
                                int height, int out[PS2_SCORE_MAX_PLAYERS][2]) {
    int p, total = 0, used = 0;
    float carry = 0.0f;
    if(sm == NULL || out == NULL || sample < 0 ||
       sample >= PS2_SCORE_HISTORY_SAMPLES || height < 0 ||
       sm->player_count < 2 || sm->player_count > PS2_SCORE_MAX_PLAYERS) {
        fprintf(stderr, "ps2_score: invalid timeline sample\n");
        return;
    }
    memset(out, 0, sizeof(int) * PS2_SCORE_MAX_PLAYERS * 2);
    for(p = 1; p < sm->player_count; ++p)
        if(sample < sm->history[p].count) {
            const ps2_score_sample_t *s = &sm->history[p].samples[sample];
            total += s->civilian + s->military;
        }
    for(p = 1; p < sm->player_count; ++p) {
        const ps2_score_sample_t *s = &sm->history[p].samples[sample];
        int value = sample < sm->history[p].count ? s->civilian + s->military : 0;
        int pixels = 0;
        if(value > 0 && total > 0) {
            float scaled = ((float)value / (float)total) * (float)height;
            pixels = ps2_func_123350(scaled);
            if(pixels < 2)
                pixels = 2;
            else {
                carry += scaled - (float)pixels;
                if(carry >= 1.0f) {
                    carry -= 1.0f;
                    ++pixels;
                }
            }
            if(pixels + used > height)
                pixels = height - used;
        }
        /* The native last slot receives the remainder even when it is empty. */
        if(p == sm->player_count - 1 && total > 0)
            pixels = height - used;
        out[p][0] = pixels;
        if(value > 0 && s->civilian >= 0) {
            int split = ps2_func_123350((float)s->civilian / (float)value *
                                        (float)pixels + 0.5f);
            out[p][1] = split < 1 ? 1 : split;
        }
        used += pixels;
    }
}

float ps2_score_timeline_interpolate(int a, int b, int span, int offset) {
    float value;
    if(a < 1)
        return 0.0f;
    if(a == 1)
        a = 2;
    if(b < 2)
        b = 2;
    value = (float)a;
    if(span > 1) {
        if(offset < span) {
            value += (float)offset / (float)span * ((float)b - value);
            if(value < 1.0f)
                value += 1.0f;
        } else
            value = (float)b;
    }
    return value;
}

typedef struct {
    uint8_t type, category;
    int16_t key, attr, attr_b;
    int32_t div, points_per;
} score_row_t;

static size_t add_row(score_row_t *rows, size_t n, int type, int category, int key,
                      int attr, int attr_b, int div, int points_per) {
    rows[n].type = (uint8_t)type;
    rows[n].category = (uint8_t)category;
    rows[n].key = (int16_t)key;
    rows[n].attr = (int16_t)attr;
    rows[n].attr_b = (int16_t)attr_b;
    rows[n].div = div;
    rows[n].points_per = points_per;
    return n + 1;
}

/* 310960 order; (category, key, attribute, divisor, points). */
static size_t build_rows(score_row_t *rows) {
    size_t n = 0;
    int i;
    n = add_row(rows, n, 0, 0, 31, 170, -1, 5, 1);
    n = add_row(rows, n, 0, 0, 0, 20, -1, 1, 0);
    n = add_row(rows, n, 0, 0, 88, 154, -1, 1, 0);
    for(i = 0; i < 8; ++i)
        n = add_row(rows, n, 0, 0, 49 + i, 69 + i, -1, 1, 0);
    n = add_row(rows, n, 0, 0, 80, 172, -1, 1, 0);
    n = add_row(rows, n, 0, 0, 1, 43, -1, 1, 0);
    n = add_row(rows, n, 0, 0, 89, 155, -1, 1, 0);
    for(i = 0; i < 8; ++i)
        n = add_row(rows, n, 0, 0, 64 + i, 118 + i, -1, 1, 0);
    n = add_row(rows, n, 3, 0, 3, 40, -1, 1, 0);
    n = add_row(rows, n, 0, 0, 10, 41, -1, 1, 0);
    n = add_row(rows, n, 0, 1, 24, 0, -1, 10, 1);
    n = add_row(rows, n, 0, 1, 25, 1, -1, 10, 1);
    n = add_row(rows, n, 0, 1, 26, 2, -1, 10, 1);
    n = add_row(rows, n, 0, 1, 4, 3, -1, 10, 1);
    for(i = 0; i < 4; ++i)
        n = add_row(rows, n, 0, 1, 84 + i, 166 + i, -1, 1, 0);
    n = add_row(rows, n, 0, 1, 28, 101, -1, 1, 0);
    n = add_row(rows, n, 0, 1, 29, 98, -1, 5, 1);
    n = add_row(rows, n, 7, 1, 9, 175, 171, 10, 1);
    n = add_row(rows, n, 0, 1, 91, 53, -1, 1, 0);
    for(i = 0; i < 8; ++i)
        n = add_row(rows, n, 0, 1, 33 + i, 102 + i, -1, 1, 0);
    n = add_row(rows, n, 0, 1, 32, 171, -1, 1, 0);
    n = add_row(rows, n, 3, 5, 6, 37, -1, 1, 0);
    n = add_row(rows, n, 4, 5, 5, 37, -1, 1, 0);
    n = add_row(rows, n, 0, 5, 13, 7, -1, 1, 0);
    n = add_row(rows, n, 0, 5, 81, 173, -1, 1, 0);
    n = add_row(rows, n, 0, 5, 83, 174, -1, 1, 0);
    n = add_row(rows, n, 0, 5, 27, 100, -1, 1, 0);
    n = add_row(rows, n, 0, 5, 22, 45, -1, 1, 0);
    n = add_row(rows, n, 0, 5, 123, 184, -1, 5, 1);
    n = add_row(rows, n, 0, 3, 30, 99, -1, 5, 1);
    n = add_row(rows, n, 0, 3, 17, 21, -1, 1, 0);
    n = add_row(rows, n, 0, 3, 7, 22, -1, 1, 10);
    return n;
}

void ps2_score_init(ps2_score_t *score) {
    score_row_t rows[PS2_SCORE_ENTRY_COUNT + 4];
    size_t i, n;

    if(score == NULL)
        return;
    memset(score, 0, sizeof *score);
    n = build_rows(rows);
    for(i = 0; i < n && i < PS2_SCORE_ENTRY_COUNT; ++i) {
        ps2_score_entry_t *e = &score->entries[i];
        e->type = rows[i].type;
        e->category = rows[i].category;
        e->key = rows[i].key;
        e->attr = rows[i].attr;
        e->attr_b = rows[i].attr_b;
        e->div = rows[i].div;
        e->points_per = rows[i].points_per;
    }
}

static float attr_of(const ps2_score_attrs_t *attrs, int player, int attr) {
    if(attrs == NULL || player < 0 || player >= PS2_SCORE_MAX_PLAYERS ||
       attrs->rows[player] == NULL || attr < 0 || (size_t)attr >= attrs->counts[player])
        return 0.0f;
    return attrs->rows[player][attr];
}

static void set_points(ps2_score_t *score, ps2_score_entry_t *e, int32_t points) {
    score->total += points - e->points;
    e->points = points;
}

void ps2_score_update(ps2_score_t *score, const ps2_score_attrs_t *attrs, int self) {
    int i, q;

    if(score == NULL || attrs == NULL)
        return;
    for(i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i) {
        ps2_score_entry_t *e = &score->entries[i];
        int32_t v, p;
        switch(e->type) {
        case 0:
        case 7:
            v = ps2_func_123350(attr_of(attrs, self, e->attr));
            e->value_a = (float)v;
            if(e->type == 7) {
                int32_t b = ps2_func_123350(attr_of(attrs, self, e->attr_b));
                e->value_b = (float)b;
                v -= b;
            }
            p = e->div != 0 ? v / e->div : 0;
            if(p < 0)
                p = 0;
            set_points(score, e, p * e->points_per);
            break;
        case 3:
            v = ps2_func_123350(attr_of(attrs, self, e->attr));
            if(e->value_a < (float)v)
                e->value_a = (float)v;
            for(q = 1; q < attrs->player_count && q < PS2_SCORE_MAX_PLAYERS; ++q) {
                float other;
                if(q == self)
                    continue;
                other = attr_of(attrs, q, e->attr);
                if((float)e->div <= other)
                    e->div = ps2_func_123350(other);
            }
            if((float)e->div <= e->value_a)
                p = e->points_per;
            else
                p = v == e->div ? e->points : 0;
            set_points(score, e, p);
            break;
        case 4:
            v = ps2_func_123350(attr_of(attrs, self, e->attr));
            if(e->value_a < (float)v)
                e->value_a = (float)v;
            p = e->div != 0 ? ps2_func_123350(e->value_a / (float)e->div) : 0;
            set_points(score, e, p * e->points_per);
            break;
        default:
            break;
        }
    }
}

int32_t ps2_score_total(const ps2_score_t *score) {
    return score != NULL ? score->total : 0;
}

int32_t ps2_score_category(const ps2_score_t *score, int category) {
    int32_t sum = 0;
    int i;
    if(score == NULL)
        return 0;
    for(i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i)
        if(category == PS2_SCORE_ALL_CATEGORIES || score->entries[i].category == category)
            sum += score->entries[i].points;
    return sum;
}

int32_t ps2_score_value(const ps2_score_t *score, int key) {
    int i;
    if(score == NULL)
        return 0;
    for(i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i)
        if(score->entries[i].key == key)
            return ps2_func_123350(score->entries[i].value_a);
    return 0;
}

int32_t ps2_score_military(const ps2_score_t *score) {
    return ps2_score_value(score, 31) + ps2_score_value(score, 80);
}

int ps2_score_team_best(const ps2_score_summary_t *summary, int player) {
    int32_t mine;
    int q;
    if(summary == NULL || player < 1 || player >= summary->player_count ||
       player >= PS2_SCORE_MAX_PLAYERS || !summary->present[player] ||
       summary->team[player] < 2)
        return 0;
    mine = ps2_score_military(&summary->score[player]);
    if(mine <= 0)
        return 0;
    for(q = 1; q < summary->player_count && q < PS2_SCORE_MAX_PLAYERS; ++q)
        if(q != player && summary->present[q] && summary->team[q] == summary->team[player] &&
           ps2_score_military(&summary->score[q]) >= mine + (q > player))
            return 0;
    return 1;
}
