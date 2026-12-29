#ifndef AOE2DC_PS2_ACTION_CORE_B_H
#define AOE2DC_PS2_ACTION_CORE_B_H

#include "ps2_action_dispatch.h"
#include "ps2_behavior.h"

/* Borrowed services of the pooled begin (vt+24), set_state (vt+64) and
 * cleanup (vt+68) bodies of kinds 0xC, 0xD, 0x15, 0x65 and 0x66. Each slot
 * is the actual original call target, never a fallback; a NULL slot needed
 * on a path is diagnosed at its original call position. Callbacks return
 * the original value (>=0) or -1 for a diagnosed native error. Kind 0x66
 * also uses dispatch view->make 207AB0/2E6C60/2E04D0; action vt+5C/60/64
 * go through the action's own methods with view->queue. */
typedef struct ps2_action_core_b_view {
    /* Actual game+404 world: 347BD0 target resolution and its +31 byte. */
    const ps2_object_registry_t *game_world;
    void *game;                            /* live gp-7640 game object */
    /* Game vt+44(message, player number, value, a4, a5). */
    int (*game_vt44)(void *game, int32_t message, int32_t number, int32_t value,
                     int32_t a4, int32_t a5);
    /* 1D7BB0 on the game world+7C path cache for a master: grid or NULL. */
    int (*func_1D7BB0)(const ps2_object_master_t *master, void **grid);
    /* 1D2C70(grid, start x/y, target x/y): original 0/1 reachable point,
     * writing *x and *y only when found. */
    int (*func_1D2C70)(void *grid, float start_x, float start_y,
                       float target_x, float target_y, float *x, float *y);
    /* 1E3900(owner, x0, y0, x1, y1, &x, &y): original free-tile search. */
    int (*func_1E3900)(ps2_object_t *owner, int32_t x0, int32_t y0, int32_t x1,
                       int32_t y1, int32_t *x, int32_t *y);
    /* 2D68F0(master, player, target, 0, x, y); only the low byte is used. */
    int (*func_2D68F0)(const ps2_object_master_t *master, ps2_object_player_t *player,
                       ps2_object_t *target, int32_t a3, float x, float y);
    /* Target master+A0 vt+3C(master, player, 0,0,0,0,0, 1, stack 1, target,
     * 1, target, x, y); only the low byte is used. */
    int (*master_vt3C)(const ps2_object_master_t *master, ps2_object_player_t *player,
                       ps2_object_t *target, float x, float y);
    /* 2E03F0(player, id, 1, 1.0f): original affordability AND direct payment. */
    int (*func_2E03F0)(ps2_object_player_t *player, int32_t id, int32_t a2, float f12);
    /* TRIBE player+1B30 vt+164(a1, a2, a3, t0). */
    int (*player_vt164)(ps2_object_player_t *player, int32_t a1, int32_t a2,
                        int32_t a3, int32_t t0);
    /* Behavior state vt+1C, as in kind 0x7C. */
    int (*behavior_1C)(ps2_behavior_state_t *state, int32_t a1, int32_t a2, int32_t a3,
                       int32_t t0, int32_t t1, int32_t t2, float f12, float f13, float f14,
                       float f15);
    /* 25F6E0 bound with the playback view (the unused a1=1 is omitted). */
    int (*func_25F6E0)(const ps2_sound_t *sound, int32_t pan, int32_t attenuation,
                       int32_t filter_a, int32_t filter_b);
} ps2_action_core_b_view_t;

/* Complete original bodies with the dispatcher view-table signatures.
 * Native status is 1, or -1 for a diagnosed error after any preceding
 * original mutations. */
int ps2_func_350650(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* C vt+24 */
int ps2_func_3506E0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* C vt+64 */
int ps2_func_34E230(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* D vt+24 */
int ps2_func_34E400(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 15 vt+24 */
int ps2_func_34E470(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 15 vt+64 */
int ps2_func_3523F0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 65 vt+24 */
int ps2_func_352460(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 65 vt+64 */
int ps2_func_352360(ps2_action_state_t *, const ps2_action_dispatch_view_t *);          /* 65 vt+68 */
int ps2_func_35DA00(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 66 vt+24 */
int ps2_func_35DB90(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 66 vt+64 */
int ps2_func_35D8A0(ps2_action_state_t *, const ps2_action_dispatch_view_t *);          /* 66 vt+68 */

/* Monks (68 convert, 69 heal) and repair (6A). */
int ps2_func_354D20(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 68 vt+24 */
int ps2_func_355540(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 68 vt+64 */
int ps2_func_354C30(ps2_action_state_t *, const ps2_action_dispatch_view_t *);          /* 68 vt+68 */
int ps2_func_359760(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 69 vt+24 */
int ps2_func_3597F0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 69 vt+64 */
int ps2_func_3602D0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 6A vt+24 */
int ps2_func_360320(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 6A vt+64 */
int ps2_func_360190(ps2_action_state_t *, const ps2_action_dispatch_view_t *);          /* 6A vt+68 */

#endif
