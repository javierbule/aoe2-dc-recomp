#ifndef AOE2DC_AICA_FW_H
#define AOE2DC_AICA_FW_H

#include <stdbool.h>

int aica_fw_init(void);
void aica_fw_shutdown(void);
void aica_fw_set_stereo(bool stereo);

#endif
