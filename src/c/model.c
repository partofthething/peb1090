#include "model.h"

#define PERSIST_KEY_SETTINGS 1
#define MAX_SUBSCRIBERS 4

static FeedSnapshot s_feed;
static Settings s_settings;
static uint8_t s_max_records = AC_MAX_AIRCRAFT;
static ModelUpdateHandler s_subscribers[MAX_SUBSCRIBERS];

static void prv_notify(void) {
  for (int i = 0; i < MAX_SUBSCRIBERS; i++) {
    if (s_subscribers[i]) {
      s_subscribers[i]();
    }
  }
}

void model_init(void) {
  s_feed = (FeedSnapshot){
      .status = StatusFetching,
  };
  strncpy(s_feed.status_text, "Starting up", sizeof(s_feed.status_text) - 1);

  s_settings = (Settings){
      .units = UnitsStatute,
      .label_mode = LabelFlight,
      .zoom = 3,
      .orientation = OrientationNorthUp,
      .locked_angle = 0,
      .theme = ThemeDark,
  };
  if (persist_exists(PERSIST_KEY_SETTINGS)) {
    // A blob saved by an older version is shorter than the struct is now; the
    // fields it did not know about keep the defaults set just above.
    persist_read_data(PERSIST_KEY_SETTINGS, &s_settings, sizeof(s_settings));

    // Nothing stops a stored value being nonsense, and every one of these
    // indexes into something.
    if (s_settings.units > UnitsMetric) {
      s_settings.units = UnitsStatute;
    }
    if (s_settings.label_mode > LabelFlightAndAltitude) {
      s_settings.label_mode = LabelFlight;
    }
    if (s_settings.orientation > OrientationLocked) {
      s_settings.orientation = OrientationNorthUp;
    }
    if (s_settings.theme > ThemeLight) {
      s_settings.theme = ThemeDark;
    }
  }
}

void model_deinit(void) {
  model_save_settings();
}

FeedSnapshot *model_feed(void) {
  return &s_feed;
}

Settings *model_settings(void) {
  return &s_settings;
}

void model_save_settings(void) {
  persist_write_data(PERSIST_KEY_SETTINGS, &s_settings, sizeof(s_settings));
}

void model_settings_changed(void) {
  model_save_settings();
  prv_notify();
}

void model_set_aircraft(const uint8_t *payload, size_t length, uint16_t total_seen,
                        uint16_t data_age_s, OriginKind origin_kind) {
  size_t records = length / AC_RECORD_SIZE;
  if (records > AC_MAX_AIRCRAFT) {
    records = AC_MAX_AIRCRAFT;
  }
  memcpy(s_feed.aircraft, payload, records * AC_RECORD_SIZE);
  s_feed.count = records;
  s_feed.total_seen = total_seen;
  s_feed.data_age_s = data_age_s;
  s_feed.origin_kind = origin_kind;
  s_feed.status = StatusOk;
  s_feed.status_text[0] = '\0';
  s_feed.received_at = time(NULL);
  prv_notify();
}

void model_set_receiver_offset(int16_t east_dam, int16_t north_dam, bool present) {
  s_feed.receiver_east_dam = east_dam;
  s_feed.receiver_north_dam = north_dam;
  s_feed.has_receiver = present;
}

void model_set_status(FeedStatus status, const char *text) {
  s_feed.status = status;
  s_feed.status_text[0] = '\0';
  if (text) {
    strncpy(s_feed.status_text, text, sizeof(s_feed.status_text) - 1);
    s_feed.status_text[sizeof(s_feed.status_text) - 1] = '\0';
  }
  prv_notify();
}

static AircraftDetail s_detail;

const AircraftDetail *model_detail(void) {
  return &s_detail;
}

void model_set_detail(const AircraftDetail *detail) {
  s_detail = *detail;
  prv_notify();
}

// Forget whatever the last aircraft's details were, so a newly opened view
// never briefly shows the previous aircraft's model and operator.
void model_await_detail(uint32_t icao) {
  s_detail = (AircraftDetail){0};
  (void)icao;
}

const Aircraft *model_find(uint32_t icao) {
  for (int i = 0; i < s_feed.count; i++) {
    if (s_feed.aircraft[i].icao == icao) {
      return &s_feed.aircraft[i];
    }
  }
  return NULL;
}

uint8_t model_max_records(void) {
  return s_max_records;
}

void model_set_max_records(uint8_t max_records) {
  s_max_records = max_records < AC_MAX_AIRCRAFT ? max_records : AC_MAX_AIRCRAFT;
}

void model_subscribe(ModelUpdateHandler handler) {
  for (int i = 0; i < MAX_SUBSCRIBERS; i++) {
    if (!s_subscribers[i]) {
      s_subscribers[i] = handler;
      return;
    }
  }
}

void model_unsubscribe(ModelUpdateHandler handler) {
  for (int i = 0; i < MAX_SUBSCRIBERS; i++) {
    if (s_subscribers[i] == handler) {
      s_subscribers[i] = NULL;
      return;
    }
  }
}
