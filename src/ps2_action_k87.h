#ifndef AOE2DC_PS2_ACTION_K87_H
#define AOE2DC_PS2_ACTION_K87_H

#include "ps2_action.h"

struct ps2_sprite_list;
struct ps2_visibility;

/* Borrowed services of the pooled kind0x87/0x88 action bodies. Every slot is
 * the actual original call target, never a fallback; a NULL slot needed on
 * a path is diagnosed at its original call position. Callbacks return native
 * status >=0 (writing the original v0 to *result where present) or -1. */
typedef struct ps2_action_k87_view {
    const ps2_action_queue_view_t *queue;  /* action vt+64 / child-list vt+18 */
    const float *world_step;               /* owner player's world+AC time step */
    /* Owner+0C sprite list vt+30(owner+10 graphic); only the low byte is used. */
    int (*sprites_30)(struct ps2_sprite_list *, const struct ps2_graphic *,
                      int32_t *result);
    /* Object vt+E4(a1, a2): result ignored. */
    int (*object_vtE4)(ps2_object_t *self, ps2_object_t *a1, int32_t a2);
    /* Object vt+58(player): result ignored. */
    int (*object_vt58)(ps2_object_t *self, ps2_object_player_t *player);
    /* Owner vt+2E4(target, 0.0, 0.0): full-word result. */
    int (*owner_vt2E4)(ps2_object_t *self, ps2_object_t *target, float a, float b,
                       int32_t *result);
    /* 2697C0 member placement (ps2_func_2697C0 with the owner's placement
     * view); the original uses only the returned low byte. */
    int (*func_2697C0)(ps2_object_t *owner, int32_t region);
    /* Kind0x88: gaia (world+54[0]) player vt+A4(master id, 0, x, y, z),
     * returning the created object or NULL in *result. */
    int (*player_vtA4)(ps2_object_player_t *player, int32_t id, int32_t a2,
                       float x, float y, float z, ps2_object_t **result);
    /* Kind0x88 sound: 26A700 bound to ps2_func_26A700 with the owner's audio
     * view (original 0/1, writing pan/attenuation when audible), the owner
     * world+44 -> +660 sound (NULL is the original skip) and 25F6E0 bound to
     * ps2_func_25F6E0 with the playback view (the unused a1=1 is omitted). */
    int (*func_26A700)(const ps2_object_t *owner, int32_t *pan, int32_t *attenuation);
    const ps2_sound_t *sound_660;
    int (*func_25F6E0)(const ps2_sound_t *sound, int32_t pan, int32_t attenuation,
                       int32_t filter_a, int32_t filter_b);
    /* Kind0x86: target vt+E0(), full-word result. */
    int (*object_vtE0)(ps2_object_t *self, int32_t *result);
    /* Kind0x95 services. 1378C0 on owner player+B94 (ps2_func_1378C0 with
     * the live visibility view; result 0x0F/0x80/0); 362EE0(self) and
     * 362DF0(self, a1) are the actual unported kind0x95 helpers (results
     * ignored); object vt+94(1, 0, amount) and owner vt+150(master id)
     * (low byte used); owner player vt+60(owner id, resource, amount). */
    const int32_t *game_f9C4;                 /* live gp-7640 game+9C4 word */
    int (*func_1378C0)(const struct ps2_visibility *visibility, int32_t x, int32_t y);
    int (*func_362EE0)(ps2_action_state_t *self);
    int (*func_362DF0)(ps2_action_state_t *self, int32_t a1);
    int (*object_vt94)(ps2_object_t *self, int32_t a1, int32_t a2, float amount);
    int (*object_vt150)(ps2_object_t *self, int32_t id, int32_t *result);
    int (*player_vt60)(ps2_object_player_t *player, int32_t id, int32_t resource,
                       int32_t amount);
} ps2_action_k87_view_t;

/* Complete original kind0x87 virtuals of the unified action class.
 * 353C10 (vt+30) releases a stale/dead/foreign-attached target and stale/dead
 * secondary, then runs the f0C machine: 0B/04 child moves, 06 approach
 * (owner vt+2E4), 07 attach (target vt+E4, owner vt+90 0x39/1.0, sprite
 * vt+30 end), 08 timed child moves with the member release through
 * 268530/268590/2697C0 (raw +10 store, target vt+58, vt+5C, owner vt+90
 * -1/0.0, 0x1FA notify). Notifications 0x1F9/0x1FA (0x277) are gated by
 * owner vt+164. Returns the original 0/1/3, or -1 diagnosed.
 * 3544E0 (vt+34): gated 0x1F9 notify, state1, returns1. vt+38 is the
 * existing ps2_func_354560. 3546A0 (vt+3C) returns0/1: an own-player
 * 0x6D target (type80 redirects through +130 for the id only) with the
 * owner carrying 0x39 becomes the secondary in state8. */
int ps2_func_353C10(ps2_action_state_t *self, const ps2_action_k87_view_t *view);
int ps2_func_3544E0(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
int ps2_func_3546A0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view);

/* Complete original kind0x88 virtuals. 35D1D0 (vt+30): 0D notifies
 * 0x1F9/0x267 and returns3 (state2); 1 returns1; 04 waits on a negative
 * f2C timer or runs children (1/2 -> state6, 5 clears target -> 0D, 3/4 set
 * f2C=-0.5); 06 creates gaia master0x11D at the owner (returns6 when
 * none), calls its vt+E4(target, 0), plays the world+44+660 sound and
 * changes the owner to player master[0x7D]. 35D5A0 (vt+34) sets state2
 * and returns1; vt+38 is ps2_func_35D5D0; 35D660 (vt+3C) accepts a 0x68
 * target (state4, 1) or sets state0D and returns0. */
int ps2_func_35D1D0(ps2_action_state_t *self, const ps2_action_k87_view_t *view);
int ps2_func_35D5A0(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
int ps2_func_35D660(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view);

/* Complete original kind0x85 vt+30 356900: releases a stale/dead target,
 * then 0D returns3, 1 returns1, 04/0x64 wait on a negative f2C timer
 * (restating 04/0x64 with a target, else 0D) or run children: 1/2 -> 0x64
 * (from 04) or 06 (from 0x64), 5 clears the target -> 0D, 3/4 set
 * f2C=-0.5. Every other path returns0, or -1 diagnosed. */
int ps2_func_356900(ps2_action_state_t *self, const ps2_action_k87_view_t *view);

/* Complete original kind0x86 virtuals. 365BA0 (vt+30): a stale target is
 * cleared (state3 unless in state2, returning0); a stale secondary is
 * cleared; 0D -> state2 returns3; 1 returns1; 2 returns0; 04/0B child
 * results move to 06/03/0B (4/5 or 4 clear the target first); 06 with a
 * target whose vt+E0 is nonzero sets owner+118=5, owner vt+E4(target, 0),
 * state1 and owner vt+68(player master[f64]), returning1. 365ED0 (vt+34)
 * sets state2 and returns1. */
int ps2_func_365BA0(ps2_action_state_t *self, const ps2_action_k87_view_t *view);
int ps2_func_365ED0(ps2_action_state_t *self, const ps2_action_queue_view_t *view);

/* Complete original kind0x95 virtuals. 361BF0 (vt+30) clears stale/dead
 * target and secondary and a target attached to another owner, then runs
 * the f0C machine: 0D notifies 0x1F9/0x278 and returns3 (state1 when the
 * owner player's +00 word is 1, else 2); 03 counts a negative f2C up and
 * re-notifies 0x202/0x278/command+0A with f2C=-10; 0B/0F, 04 (which drops
 * a moved foreign target whose tile 1378C0 does not report visible), 06
 * (owner vt+2E4 approach, vt+150 empty check), 0xCA (362EE0, own target ->
 * 7), 07 (adjacent own target: transfers min(work, target amount) scaled
 * by the player resource command+16 and limited by master+54 capacity
 * through vt+94/+80) and 08 (timed drop-off at the secondary: command+48
 * sound, rounded carried amount to player vt+7C/vt+60, owner vt+90, back
 * to the target (4), 0B or 1/2). Returns the original 0/1/3, -1 diagnosed.
 * 362A00 (vt+34) sets state2 and returns1; vt+38 is ps2_func_362A30.
 * 362BE0 (vt+3C) always returns1: no target stores x/y/z and enters 0F;
 * an own 0x6D target or one matching the carried resource's drop site
 * (0->0x44, 1->0x232, 2/3/0x38->0x248) becomes the secondary in state8;
 * otherwise the target is tracked in state4 after 347C30(self, 0). */
int ps2_func_361BF0(ps2_action_state_t *self, const ps2_action_k87_view_t *view);
int ps2_func_362A00(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
int ps2_func_362BE0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_k87_view_t *view);

#endif
