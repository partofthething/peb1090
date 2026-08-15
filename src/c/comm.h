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
