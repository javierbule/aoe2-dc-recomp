#include <dc/sound/sound.h>
#include <dc/spu.h>
#include <kos/thread.h>

#include "aica_fw.h"
#include "aica_fw_data.h"

static int loaded;
static bool output_stereo = true;

void aica_fw_set_stereo(bool stereo) {
    output_stereo = stereo;
    if(loaded)
        spu_master_mixer(15, output_stereo);
}

int aica_fw_init(void) {
    if(loaded)
        return 0;
    if(snd_init() < 0)
        return -1;
    /* Replace the default driver before allocating any AICA channels or buffers. */
    spu_disable();
    spu_memload_sq(0, aica_stream_fw, (aica_stream_fw_len + 3) & ~3u);
    spu_enable();
    thd_sleep(10);
    loaded = 1;
    aica_fw_set_stereo(output_stereo);
    return 0;
}

void aica_fw_shutdown(void) {
    if(!loaded)
        return;
    snd_shutdown();
    loaded = 0;
}
