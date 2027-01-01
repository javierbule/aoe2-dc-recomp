/* The saved game of a match for two does not stay for the next game. */
#include "../src/dc_kcet_hal.c"

#include <assert.h>

int main(void) {
  /* One chosen for a game of one waits for it. */
  hal_load_data = malloc(100);
  hal_net_release();
  assert(hal_load_data != NULL);
  /* One of a match goes with it. */
  assert((hal_net = calloc(1, sizeof *hal_net)) != NULL);
  hal_net_release();
  assert(hal_net == NULL && hal_load_data == NULL);
  puts("dc_net_hal_test passed");
  return 0;
}
