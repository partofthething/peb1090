// AppMessage plumbing: hand incoming snapshots to the model, and ask the phone
// for a refresh when the user wants one.
#pragma once

#include "model.h"

void comm_init(void);
void comm_deinit(void);

// Tell the phone we are ready and how many records we can take at once.
void comm_send_hello(void);

// Ask the phone to poll the server immediately.
void comm_request_refresh(void);

// Ask the phone for the wordy fields on one aircraft: model, operator, and the
// rest of what is too big to send for everything on the map.
void comm_request_detail(uint32_t icao);
