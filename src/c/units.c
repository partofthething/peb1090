#include "units.h"

int32_t units_metres_per_unit(DistanceUnits units) {
  switch (units) {
    case UnitsStatute:
      return 1609;
    case UnitsMetric:
      return 1000;
    case UnitsNautical:
    default:
      return 1852;
  }
}

const char *units_suffix(DistanceUnits units) {
  switch (units) {
    case UnitsStatute:
      return "mi";
    case UnitsMetric:
      return "km";
    case UnitsNautical:
    default:
      return "nm";
  }
}

// Keep the decimal only where it earns its place: below ten units it is what
// tells you how close something actually is, and a trailing ".0" is just noise.
static void prv_format_tenths(char *buf, size_t size, int32_t tenths) {
  if (tenths < 100 && tenths % 10 != 0) {
    snprintf(buf, size, "%d.%d", (int)(tenths / 10), (int)(tenths % 10));
  } else {
    snprintf(buf, size, "%d", (int)((tenths + 5) / 10));
  }
}

void units_format_distance(char *buf, size_t size, uint16_t dist_dam, DistanceUnits units) {
  int32_t tenths = ((int32_t)dist_dam * 100) / units_metres_per_unit(units);
  char number[12];
  prv_format_tenths(number, sizeof(number), tenths);
  snprintf(buf, size, "%s%s", number, units_suffix(units));
}

void units_format_range(char *buf, size_t size, int32_t metres, DistanceUnits units) {
  int32_t tenths = (metres * 10) / units_metres_per_unit(units);
  prv_format_tenths(buf, size, tenths);
}

// Thousands separators, because "35000ft" is genuinely hard to read at a glance.
static void prv_format_grouped(char *buf, size_t size, int32_t value) {
  const char *sign = value < 0 ? "-" : "";
  int32_t magnitude = value < 0 ? -value : value;
  if (magnitude >= 1000) {
    snprintf(buf, size, "%s%d,%03d", sign, (int)(magnitude / 1000), (int)(magnitude % 1000));
  } else {
    snprintf(buf, size, "%s%d", sign, (int)magnitude);
  }
}

void units_format_altitude(char *buf, size_t size, int16_t alt_10ft, uint8_t flags) {
  if (flags & AcFlagOnGround) {
    snprintf(buf, size, "GND");
    return;
  }
  if (!(flags & AcFlagAltValid)) {
    snprintf(buf, size, "--");
    return;
  }
  char feet[16];
  prv_format_grouped(feet, sizeof(feet), (int32_t)alt_10ft * 10);
  snprintf(buf, size, "%sft", feet);
}

void units_format_altitude_short(char *buf, size_t size, int16_t alt_10ft, uint8_t flags) {
  if (flags & AcFlagOnGround) {
    snprintf(buf, size, "GND");
    return;
  }
  if (!(flags & AcFlagAltValid)) {
    snprintf(buf, size, "--");
    return;
  }
  int32_t feet = (int32_t)alt_10ft * 10;
  if (feet >= 18000) {
    snprintf(buf, size, "FL%03d", (int)(feet / 100));
  } else {
    snprintf(buf, size, "%d", (int)feet);
  }
}

void units_copy_padded(char *buf, size_t size, const char *padded, size_t padded_len) {
  size_t end = padded_len;
  while (end > 0 && (padded[end - 1] == ' ' || padded[end - 1] == '\0')) {
    end--;
  }
  if (end > size - 1) {
    end = size - 1;
  }
  memcpy(buf, padded, end);
  buf[end] = '\0';
}

void units_format_ident(char *buf, size_t size, const Aircraft *ac) {
  units_copy_padded(buf, size, ac->flight, AC_FLIGHT_LEN);
  if (buf[0] != '\0') {
    return;
  }
  units_copy_padded(buf, size, ac->reg, AC_REG_LEN);
  if (buf[0] != '\0') {
    return;
  }
  snprintf(buf, size, "%06lX", (unsigned long)ac->icao);
}
