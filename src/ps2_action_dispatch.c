#include <stdio.h>
#include "ps2_action_dispatch.h"
#include "ps2_action_build.h"
#include "ps2_action_core_a.h"
#include "ps2_action_core_b.h"
#include "ps2_action_gather.h"
#include "ps2_action_k3.h"
#include "ps2_action_k67.h"
#include "ps2_action_k6A.h"
#include "ps2_action_k6E.h"
#include "ps2_action_k7A.h"
#include "ps2_action_k7C.h"
#include "ps2_action_k87.h"

/* Per-kind bodies borrowed through the view (original addresses):
 * 3454A0 vt+1C: [0x1]=34FC10 [0x3]=34A640 [0x4]=13BB70 [0x5]=34BF00
 *   [0x8]=34F980 [0x9]=3481A0 [0xC]=13BB70 [0xD]=13BB70
 *   [0x15]=34E3C0 [0x65]=3523B0 [0x66]=35D9A0 [0x67]=363540
 *   [0x68]=354C60 [0x69]=13BB70 [0x6A]=360280 [0x6B]=351260
 *   [0x6C]=356E20 [0x6E]=35A370 [0x6F]=363B80 [0x78]=366290
 *   [0x79]=13BB70 [0x7A]=3576D0 [0x7B]=35CB20 [0x7C]=35FCF0
 *   [0x7D]=364F90 [0x83]=35EF10 [0x84]=35E670 [0x85]=3566F0
 *   [0x86]=365850 [0x87]=3536E0 [0x88]=35D080 [0x95]=3614D0
 * 345880 vt+24: [0x3]=34A680 [0x4]=34B7D0 [0x5]=34BFA0 [0x8]=34E7F0
 *   [0x9]=348300 [0xC]=350650 [0xD]=34E230 [0x15]=34E400
 *   [0x65]=3523F0 [0x66]=35DA00 [0x67]=363590 [0x68]=354D20
 *   [0x69]=359760 [0x6A]=3602D0 [0x6B]=351270 [0x6C]=356E70
 *   [0x6E]=35A400 [0x6F]=363C00 [0x78]=3662D0 [0x79]=3572A0
 *   [0x7A]=357710 [0x7B]=35CB60 [0x7C]=35FD50 [0x7D]=365000
 *   [0x83]=35EF60 [0x84]=35E680 [0x85]=356700 [0x86]=365890
 *   [0x87]=3536F0 [0x88]=35D090 [0x95]=3614E0
 * 345C60 vt+34: [0x67]=363810 [0x6A]=360E20 [0x6B]=352000 [0x6E]=35C3A0
 *   [0x6F]=364B30 [0x7A]=3590B0 [0x7B]=35CDE0 [0x7C]=35FF60
 *   [0x7D]=365650 [0x83]=35F700 [0x84]=35ECE0 [0x86]=365ED0
 *   [0x87]=3544E0 [0x88]=35D5A0 [0x95]=362A00
 * 346440 vt+3C: [0x4]=34BBA0 [0x68]=3562B0 [0x69]=35A080 [0x6A]=360EB0
 *   [0x6B]=352110 [0x6E]=35C580 [0x6F]=364C40 [0x7A]=3592E0
 *   [0x83]=35F8B0 [0x84]=35EDA0 [0x87]=3546A0 [0x88]=35D660
 *   [0x95]=362BE0
 * 346FF0 vt+4C: [0x1]=3504D0 (direct) [0x9]=34A3B0 (direct)
 * 346C10 vt+64: [0x3]=34A780 [0x4]=34B830 [0x5]=34C180 [0x8]=34EB20
 *   [0x9]=3484E0 [0xC]=3506E0 [0x15]=34E470 [0x65]=352460
 *   [0x66]=35DB90 [0x67]=363670 [0x68]=355540 [0x69]=3597F0
 *   [0x6A]=360320 [0x6B]=351310 [0x6C]=356EA0 [0x6E]=35A580
 *   [0x6F]=363C90 [0x78]=366300 [0x79]=357300 [0x7A]=357910
 *   [0x7B]=35CBE0 [0x7C]=35FD80 [0x7D]=365030 [0x83]=35F000
 *   [0x84]=35E6A0 [0x85]=356750 [0x86]=365900 [0x87]=353860
 *   [0x88]=35D0B0 [0x95]=361690
 * 3450C0 vt+68: [0x3]=34A630 [0x8]=34E7B0 [0x9]=348190 [0x65]=352360
 *   [0x66]=35D8A0 [0x67]=363460 [0x68]=354C30 [0x6A]=360190
 *   [0x6F]=363B60 [0x78]=366090 [0x7A]=357640 [0x7B]=35CAC0
 *   [0x7C]=35FB70 [0x7D]=364EF0 [0x84]=35E600 [0x86]=3657E0
 *   [0x87]=3536D0 [0x88]=35D010 [0x95]=361450
 */

static int dispatch_error(const char *message) {
    fprintf(stderr, "ps2 action dispatch: %s\n", message);
    return -1;
}

static int dispatch_missing(const char *slot, int16_t kind) {
    fprintf(stderr, "ps2 action dispatch: missing %s body for kind 0x%X\n", slot,
            (unsigned)(uint16_t)kind);
    return -1;
}

int ps2_func_13BD30(ps2_action_state_t *self) {
    (void)self;
    return 0;
}

int ps2_func_13C250(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const void *a2, const void *a3) {
    (void)self; (void)master; (void)a2; (void)a3;
    return 1;
}

int ps2_func_3454A0(ps2_action_state_t *self, void *stream,
                    const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return dispatch_error("invalid func_3454A0 action/view");
    switch(self->kind) {
    case 0x1: case 0x3: case 0x4: case 0x5: case 0x8: case 0x9: case 0xC:
    case 0xD: case 0x15: case 0x65: case 0x66: case 0x67: case 0x68: case 0x69:
    case 0x6A: case 0x6B: case 0x6C: case 0x6E: case 0x6F: case 0x78: case 0x79:
    case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x83: case 0x84: case 0x85:
    case 0x86: case 0x87: case 0x88: case 0x95:
        if(view->save_1C[self->kind] == NULL)
            return dispatch_missing("vt+1C", self->kind);
        return view->save_1C[self->kind](self, stream, view);
    default:
        return 1;
    }
}

int ps2_func_345880(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return dispatch_error("invalid func_345880 action/view");
    switch(self->kind) {
    case 0x1:
        return ps2_func_34FC50(self, mode, view->queue);
    case 0x3:
        return ps2_func_34A680(self, mode, view);
    case 0x4:
        return ps2_func_34B7D0(self, mode, view);
    case 0x5:
        return ps2_func_34BFA0(self, mode, view);
    case 0x8:
        return ps2_func_34E7F0(self, mode, view);
    case 0x9:
        return ps2_func_348300(self, mode, view);
    case 0xC:
        return ps2_func_350650(self, mode, view);
    case 0xD:
        return ps2_func_34E230(self, mode, view);
    case 0x15:
        return ps2_func_34E400(self, mode, view);
    case 0x65:
        return ps2_func_3523F0(self, mode, view);
    case 0x66:
        return ps2_func_35DA00(self, mode, view);
    case 0x67: case 0x68: case 0x69: case 0x6A:
    case 0x6B: case 0x6C: case 0x6E: case 0x6F: case 0x78: case 0x79: case 0x7A:
    case 0x7B: case 0x7C: case 0x7D: case 0x83: case 0x84: case 0x85: case 0x86:
    case 0x87: case 0x88: case 0x95:
        if(view->begin_24[self->kind] == NULL)
            return dispatch_missing("vt+24", self->kind);
        return view->begin_24[self->kind](self, mode, view);
    default:
        return 1;
    }
}

int ps2_func_345C60(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return dispatch_error("invalid func_345C60 action/view");
    switch(self->kind) {
    case 0x1: case 0x3: case 0x4: case 0x8: case 0xD: case 0x15: case 0x68:
    case 0x69: case 0x6C: case 0x78: case 0x79: case 0x85:
        return ps2_func_13BD30(self);
    case 0x5:
        return ps2_func_34DDD0(self, view->queue);
    case 0x9:
        return ps2_func_3484B0(self, view->attack);
    case 0xC:
        return ps2_func_350C60(self, view->queue);
    case 0x65:
        return ps2_func_353440(self, view->queue);
    case 0x66:
        return ps2_func_35E310(self, view->make);
    case 0x67:
        return ps2_func_363810(self, view->k67);
    case 0x6A:
        return ps2_func_360E20(self, view->queue);
    case 0x6B:
        return ps2_func_352000(self, view->queue);
    case 0x6E:
        return ps2_func_35C3A0(self, view->queue);
    case 0x6F:
        return ps2_func_364B30(self, view->queue);
    case 0x7A:
        return ps2_func_3590B0(self, view->queue);
    case 0x7B:
        return ps2_func_35CDE0(self, view->queue);
    case 0x7C:
        return ps2_func_35FF60(self, view->queue);
    case 0x7D:
        return ps2_func_365650(self, view->queue);
    case 0x83:
        return ps2_func_35F700(self, view->queue);
    case 0x84:
        return ps2_func_35ECE0(self, view->queue);
    case 0x86:
        return ps2_func_365ED0(self, view->queue);
    case 0x87:
        return ps2_func_3544E0(self, view->queue);
    case 0x88:
        return ps2_func_35D5A0(self, view->queue);
    case 0x95:
        return ps2_func_362A00(self, view->queue);
    default:
        return 0;
    }
}

int ps2_func_346440(ps2_action_state_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return dispatch_error("invalid func_346440 action/view");
    switch(self->kind) {
    case 0x1: case 0x3: case 0x8: case 0xD: case 0x15: case 0x66: case 0x67:
    case 0x6C: case 0x78: case 0x79: case 0x7B: case 0x7C: case 0x7D: case 0x85:
    case 0x86:
        return ps2_func_13BD50(self, target, x, y, z);
    case 0x4:
        return ps2_func_34BBA0(self, target, x, y, z, view->queue);
    case 0x5:
        return ps2_func_34DF70(self, target, x, y, z, view->queue);
    case 0x9:
        return ps2_func_349800(self, target, x, y, z, view->attack);
    case 0xC:
        return ps2_func_350CD0(self, target, x, y, z, view->make);
    case 0x65:
        return ps2_func_353480(self, target, x, y, z, view->queue);
    case 0x68:
        return ps2_func_3562B0(self, target, x, y, z, view->queue);
    case 0x69:
        return ps2_func_35A080(self, target, x, y, z, view->queue);
    case 0x6A:
        return ps2_func_360EB0(self, target, x, y, z, view->k6A);
    case 0x6B:
        return ps2_func_352110(self, target, x, y, z, view->queue);
    case 0x6E:
        return ps2_func_35C580(self, target, x, y, z, view->queue);
    case 0x6F:
        return ps2_func_364C40(self, target, x, y, z, view->queue);
    case 0x7A:
        return ps2_func_3592E0(self, target, x, y, z, view->k7A);
    case 0x83:
        return ps2_func_35F8B0(self, target, x, y, z, view->queue);
    case 0x84:
        return ps2_func_35EDA0(self, target, x, y, z, view->queue);
    case 0x87:
        return ps2_func_3546A0(self, target, x, y, z, view->queue);
    case 0x88:
        return ps2_func_35D660(self, target, x, y, z, view->queue);
    case 0x95:
        return ps2_func_362BE0(self, target, x, y, z, view->k87);
    default:
        return 0;
    }
}

int ps2_func_3504D0(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const ps2_object_task_t *old_task,
                    const ps2_object_task_t *new_task) {
    const struct ps2_graphic *g;
    const ps2_object_master_t *om;
    if(self == NULL)
        return dispatch_error("invalid func_3504D0 action");
    g = self->graphic;
    if(g == NULL)
        return 1;
    if(self->owner == NULL || self->owner->master == NULL || master == NULL)
        return dispatch_error("missing func_3504D0 owner/new master");
    om = self->owner->master;
    if(g == om->standing_graphic) {
        self->graphic = master->standing_graphic;
        return 1;
    }
    if(g == om->walking_graphic) {
        self->graphic = master->walking_graphic;
        return 1;
    }
    if(g == om->attack_graphic) {
        self->graphic = master->attack_graphic;
        return 1;
    }
    if(old_task != NULL && new_task != NULL) {
        if(g == old_task->graphics[0]) {
            self->graphic = new_task->graphics[0];
            return 1;
        }
        if(g == old_task->graphics[1]) {
            self->graphic = new_task->graphics[1];
            return 1;
        }
        if(g == old_task->graphics[2]) {
            self->graphic = new_task->graphics[2];
            return 1;
        }
    }
    return 1;
}

int ps2_func_34A3B0(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const ps2_object_task_t *old_task,
                    const ps2_object_task_t *new_task) {
    const struct ps2_graphic *g;
    if(self == NULL)
        return dispatch_error("invalid func_34A3B0 action");
    g = self->attack_g64;
    if(g != NULL) {
        if(old_task != NULL && new_task != NULL && g == old_task->graphics[0]) {
            self->attack_g64 = new_task->graphics[0];
        } else {
            if(self->owner == NULL || self->owner->master == NULL || master == NULL)
                return dispatch_error("missing func_34A3B0 owner/new master");
            if(g == self->owner->master->walking_graphic)
                self->attack_g64 = master->walking_graphic;
        }
    }
    g = self->attack_g68;
    if(g != NULL) {
        if(old_task != NULL && new_task != NULL && g == old_task->graphics[1]) {
            self->attack_g68 = new_task->graphics[1];
        } else if(old_task != NULL && new_task != NULL && g == old_task->graphics[2]) {
            self->attack_g68 = new_task->graphics[2];
        } else {
            if(self->owner == NULL || self->owner->master == NULL || master == NULL)
                return dispatch_error("missing func_34A3B0 owner/new master");
            if(g == self->owner->master->attack_graphic)
                self->attack_g68 = master->attack_graphic;
        }
    }
    g = self->attack_g6C;
    if(g != NULL) {
        if(old_task != NULL && new_task != NULL && g == old_task->graphics[1]) {
            self->attack_g6C = new_task->graphics[1];
        } else if(old_task != NULL && new_task != NULL && g == old_task->graphics[2]) {
            self->attack_g6C = new_task->graphics[2];
        } else {
            if(self->owner == NULL || self->owner->master == NULL || master == NULL)
                return dispatch_error("missing func_34A3B0 owner/new master");
            if(g == self->owner->master->standing_graphic)
                self->attack_g6C = master->standing_graphic;
        }
    }
    return 1;
}

int ps2_func_346FF0(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const void *a2, const void *a3,
                    const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return dispatch_error("invalid func_346FF0 action/view");
    switch(self->kind) {
    case 0x1:
        return ps2_func_3504D0(self, master, (const ps2_object_task_t *)a2,
                               (const ps2_object_task_t *)a3);
    case 0x3: case 0x4: case 0x5: case 0x8: case 0xC: case 0xD: case 0x15:
    case 0x65: case 0x66: case 0x67: case 0x68: case 0x69: case 0x6A: case 0x6B:
    case 0x6C: case 0x6E: case 0x6F: case 0x78: case 0x79: case 0x7A: case 0x7B:
    case 0x7C: case 0x7D: case 0x83: case 0x84: case 0x85: case 0x86: case 0x87:
    case 0x88: case 0x95:
        return ps2_func_13C250(self, master, a2, a3);
    case 0x9:
        return ps2_func_34A3B0(self, master, (const ps2_object_task_t *)a2,
                               (const ps2_object_task_t *)a3);
    default:
        return 1;
    }
}

int ps2_func_346C10(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return dispatch_error("invalid func_346C10 action/view");
    switch(self->kind) {
    case 0x1:
        return ps2_func_34FD10(self, state, view->queue);
    case 0x3:
        return ps2_func_34A780(self, state, view);
    case 0x4:
        return ps2_func_34B830(self, state, view);
    case 0x5:
        return ps2_func_34C180(self, state, view);
    case 0x8:
        return ps2_func_34EB20(self, state, view);
    case 0x9:
        return ps2_func_3484E0(self, state, view);
    case 0xC:
        return ps2_func_3506E0(self, state, view);
    case 0xD:
        return ps2_func_13BD80(self, state, view->queue);
    case 0x15:
        return ps2_func_34E470(self, state, view);
    case 0x65:
        return ps2_func_352460(self, state, view);
    case 0x66:
        return ps2_func_35DB90(self, state, view);
    case 0x67: case 0x68: case 0x69: case 0x6A: case 0x6B:
    case 0x6C: case 0x6E: case 0x6F: case 0x78: case 0x79: case 0x7A: case 0x7B:
    case 0x7C: case 0x7D: case 0x83: case 0x84: case 0x85: case 0x86: case 0x87:
    case 0x88: case 0x95:
        if(view->state_64[self->kind] == NULL)
            return dispatch_missing("vt+64", self->kind);
        return view->state_64[self->kind](self, state, view);
    default:
        return 1;
    }
}

int ps2_func_3450C0(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return dispatch_error("invalid func_3450C0 action/view");
    switch(self->kind) {
    case 0x1:
        return ps2_func_34FBD0(self, view->queue);
    case 0x3:
        return ps2_func_34A630(self, view);
    case 0x4: case 0x5: case 0xC: case 0xD: case 0x15: case 0x69: case 0x6B:
    case 0x6C: case 0x6E: case 0x79: case 0x83: case 0x85:
        return ps2_func_13B820(self, view->queue);
    case 0x8:
        return ps2_func_34E7B0(self, view);
    case 0x9:
        return ps2_func_348190(self, view);
    case 0x65:
        return ps2_func_352360(self, view);
    case 0x66:
        return ps2_func_35D8A0(self, view);
    case 0x67: case 0x68:
    case 0x6A: case 0x6F: case 0x78: case 0x7A: case 0x7B: case 0x7C: case 0x7D:
    case 0x84: case 0x86: case 0x87: case 0x88: case 0x95:
        if(view->cleanup_68[self->kind] == NULL)
            return dispatch_missing("vt+68", self->kind);
        return view->cleanup_68[self->kind](self, view);
    default:
        return 1;
    }
}
