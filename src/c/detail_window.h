// Everything we know about one aircraft. Follows it by ICAO address, so the
// numbers keep updating while the window is open.
#pragma once

#include "model.h"

void detail_window_push(uint32_t icao);
