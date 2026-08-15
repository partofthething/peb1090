// Peb1090 - a live ADS-B radar on your wrist, fed by your own readsb or
// tar1090 receiver over your LAN (or over a VPN back into it).
#include <pebble.h>

#include "comm.h"
#include "model.h"
#include "radar_window.h"

int main(void) {
  model_init();
  comm_init();
  comm_send_hello();
  radar_window_push();
  app_event_loop();
  comm_deinit();
  model_deinit();
  return 0;
}
