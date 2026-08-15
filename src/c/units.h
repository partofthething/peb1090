// Distance unit conversion and the small string formatters the UI shares.
#pragma once

#include "model.h"

// Metres in one of whatever unit the user picked.
int32_t units_metres_per_unit(DistanceUnits units);

// "nm", "mi" or "km".
const char *units_suffix(DistanceUnits units);

// Format a distance given in decametres, e.g. "0.4mi", "12mi".
void units_format_distance(char *buf, size_t size, uint16_t dist_dam, DistanceUnits units);

// Format a range-ring label with no unit suffix, e.g. "5" or "0.5".
void units_format_range(char *buf, size_t size, int32_t metres, DistanceUnits units);

// "35,000ft", "2,400ft" or "GND". Altitude arrives in tens of feet.
void units_format_altitude(char *buf, size_t size, int16_t alt_10ft, uint8_t flags);

// Compact altitude for map labels: "FL350" above the transition altitude,
// "2400" below it, "GND" on the ground.
void units_format_altitude_short(char *buf, size_t size, int16_t alt_10ft, uint8_t flags);

// Trim the trailing spaces readsb pads callsigns and registrations with.
// Writes at most `size` bytes including the NUL. Yields "" for an empty field.
void units_copy_padded(char *buf, size_t size, const char *padded, size_t padded_len);

// The best short name we have for an aircraft: callsign, else registration,
// else the ICAO hex address.
void units_format_ident(char *buf, size_t size, const Aircraft *ac);
