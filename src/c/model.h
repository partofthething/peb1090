// Shared data model: the aircraft record as it arrives from the phone, the
// app's persisted settings, and the single global snapshot every window reads.
#pragma once

#include <pebble.h>

// ---------------------------------------------------------------------------
// Wire protocol
//
// The phone does the heavy lifting: it fetches aircraft.json from readsb /
// tar1090, projects every aircraft into a local east/north frame centred on us,
// sorts by distance and packs the nearest few into one fixed-stride byte array.
// The watch only ever draws what it is given.
//
// Every field below is little-endian and naturally aligned, so the struct maps
// onto the payload with a plain cast. Keep this layout in sync with
// `packAircraft()` in src/pkjs/index.js.
// ---------------------------------------------------------------------------

#define AC_RECORD_SIZE 48
#define AC_FLIGHT_LEN 8
#define AC_REG_LEN 8
#define AC_TYPE_LEN 5

// How many aircraft we are willing to hold in RAM. Aplite has a 24K app heap,
// so it gets a much smaller table than everything else.
#if defined(PBL_PLATFORM_APLITE)
#define AC_MAX_AIRCRAFT 20
#else
#define AC_MAX_AIRCRAFT 60
#endif

typedef enum {
  AcFlagOnGround = 1 << 0,
  AcFlagAltValid = 1 << 1,
  AcFlagSpeedValid = 1 << 2,
  AcFlagTrackValid = 1 << 3,
  AcFlagVertRateValid = 1 << 4,
  AcFlagSquawkValid = 1 << 5,
  AcFlagEmergency = 1 << 6,
  AcFlagRotorcraft = 1 << 7,
} AircraftFlags;

typedef struct {
  uint32_t icao;         // 24-bit ICAO address, 0 if unknown
  int16_t east_dam;      // position relative to us, decametres (10 m), +east
  int16_t north_dam;     // position relative to us, decametres (10 m), +north
  int16_t alt_10ft;      // barometric altitude in tens of feet
  int16_t gs_kt;         // ground speed, knots
  uint16_t track_deg;    // true track, degrees clockwise from north
  int16_t vert_rate_fpm; // vertical rate, feet per minute
  uint16_t squawk;       // mode A code as a decimal number, e.g. 7700
  uint16_t dist_dam;     // slant-free ground distance from us, decametres
  uint16_t bearing_deg;  // bearing from us, degrees clockwise from north
  uint16_t age_ds;       // seconds since last position, tenths
  char flight[AC_FLIGHT_LEN]; // callsign, space padded, not NUL terminated
  char reg[AC_REG_LEN];       // registration, space padded, not NUL terminated
  char type[AC_TYPE_LEN];     // ICAO type code, space padded
  uint8_t flags;              // AircraftFlags
  uint16_t reserved;
} Aircraft;

_Static_assert(sizeof(Aircraft) == AC_RECORD_SIZE, "Aircraft must match the wire layout");

// MsgType values, phone -> watch.
typedef enum {
  MsgTypeAircraft = 1,
  MsgTypeConfig = 2,
  MsgTypeStatus = 3,
  MsgTypeDetail = 4,
} MsgType;

// ReqType values, watch -> phone.
typedef enum {
  ReqTypeHello = 1,   // "I am awake, and I can hold this many records"
  ReqTypeRefresh = 2, // "poll the server now"
  ReqTypeDetail = 3,  // "tell me everything about this one aircraft"
} ReqType;

// ---------------------------------------------------------------------------
// The wordy fields - model, operator, and so on - are far too big to carry for
// every aircraft on the map, and they never change while an aircraft is in the
// air. So they are asked for one at a time, when a detail view actually opens.
// ---------------------------------------------------------------------------

#define AC_DESC_LEN 30
#define AC_OPERATOR_LEN 30

// Where a position came from, out of readsb's `type` field.
typedef enum {
  SourceUnknown = 0,
  SourceAdsb = 1,
  SourceMlat = 2,  // multilaterated from arrival times, not broadcast
  SourceTisb = 3,  // rebroadcast ground radar
  SourceOther = 4,
} AircraftSource;

typedef struct {
  uint32_t icao;                     // which aircraft this is about, 0 for none
  char desc[AC_DESC_LEN];            // "AIRBUS A-330-300"
  char operator_name[AC_OPERATOR_LEN]; // "DELTA AIR LINES INC"
  uint16_t year;                     // year built, 0 if unknown
  int16_t selected_alt_10ft;         // altitude dialled into the autopilot
  bool has_selected_alt;
  int8_t rssi_dbm;                   // how well we are hearing it, 0 if unknown
  uint8_t source;                    // AircraftSource
} AircraftDetail;

// Status values, phone -> watch. Anything other than StatusOk is shown to the
// user instead of a stale radar screen.
typedef enum {
  StatusOk = 0,
  StatusNoServer = 1,   // no server URL configured yet
  StatusLocating = 2,   // waiting on a GPS fix
  StatusNoLocation = 3, // GPS denied or timed out
  StatusNetError = 4,   // server unreachable or refused
  StatusBadData = 5,    // reachable, but the response was not aircraft.json
  StatusFetching = 6,   // request in flight, nothing to show yet
} FeedStatus;

// What the map is centred on. The phone falls back to the receiver's own
// position while the GPS is still settling, so the watch has to be able to say
// that the middle of the screen is not necessarily you.
typedef enum {
  OriginGps = 0,      // a live fix from the phone
  OriginFixed = 1,    // the position typed into the settings page
  OriginReceiver = 2, // the receiver's own position, from receiver.json
} OriginKind;

// ---------------------------------------------------------------------------
// Settings that live on the watch. Everything else (server URL, poll interval,
// filters) only matters to the phone and is kept in the phone's localStorage.
// ---------------------------------------------------------------------------

typedef enum {
  UnitsNautical = 0,
  UnitsStatute = 1,
  UnitsMetric = 2,
} DistanceUnits;

typedef enum {
  LabelNone = 0,
  LabelFlight = 1,
  LabelAltitude = 2,
  LabelSpeed = 3,
  LabelDistance = 4,
  LabelType = 5,
  LabelRegistration = 6,
  LabelFlightAndAltitude = 7,
} LabelMode;

// Which way up the map is drawn. Select cycles through these in order.
typedef enum {
  // North at the top, always. The old persisted `false` lands here.
  OrientationNorthUp = 0,
  // Turns with you, so the map matches what you are looking at. The old
  // persisted `true` lands here, which is why these two values cannot move.
  OrientationHeadingUp = 1,
  // Frozen at the heading you were facing when you pressed. Useful once you
  // have lined the map up and want to stop it swinging about as you move.
  OrientationLocked = 2,
} MapOrientation;

// Which way round the screen is drawn. Dark is the default, and is what an
// OLED-ish watch wants at night; light trades that for legibility in the sun,
// which is where a black map with dim range rings gets hard to read.
typedef enum {
  ThemeDark = 0,
  ThemeLight = 1,
} Theme;

typedef struct {
  uint8_t units;       // DistanceUnits
  uint8_t label_mode;  // LabelMode
  uint8_t zoom;        // index into the zoom table, see radar_window.c
  uint8_t orientation; // MapOrientation
  int32_t locked_angle; // trig angle the map is frozen at, when locked
  // New fields go on the end: a blob written by an older version is shorter
  // than the struct is now, and model_init leaves the tail at its defaults.
  uint8_t theme;       // Theme
} Settings;

// ---------------------------------------------------------------------------
// The one snapshot of the world that every window draws from.
// ---------------------------------------------------------------------------

typedef struct {
  Aircraft aircraft[AC_MAX_AIRCRAFT];
  uint8_t count;      // records actually present in `aircraft`
  uint16_t total_seen; // aircraft the server knows about, may exceed `count`
  uint16_t data_age_s; // age of the server snapshot when the phone sent it
  OriginKind origin_kind; // what the centre of the map represents

  // Where the receiver is relative to the centre, so it can be marked on the
  // map when the centre is you rather than it. Zero when they are the same
  // place, which is exactly when there is nothing extra to draw.
  int16_t receiver_east_dam;
  int16_t receiver_north_dam;
  bool has_receiver;
  FeedStatus status;
  char status_text[48];
  time_t received_at; // watch clock when this snapshot landed, 0 if never
} FeedSnapshot;

void model_init(void);
void model_deinit(void);

FeedSnapshot *model_feed(void);
Settings *model_settings(void);
void model_save_settings(void);

// Save, and then tell every open window to redraw. Use this when a setting
// arrives from the phone: unlike the watch's own controls, there is no click
// handler in the middle of the change that would repaint on its own.
void model_settings_changed(void);

// Replace the aircraft table from a freshly received payload.
void model_set_aircraft(const uint8_t *payload, size_t length, uint16_t total_seen,
                        uint16_t data_age_s, OriginKind origin_kind);
void model_set_status(FeedStatus status, const char *text);

// Set before model_set_aircraft, which is what tells the windows to redraw.
void model_set_receiver_offset(int16_t east_dam, int16_t north_dam, bool present);

// Look an aircraft up by ICAO address so a detail view can follow it across
// refreshes. Returns NULL once the aircraft drops out of the feed.
const Aircraft *model_find(uint32_t icao);

// The wordy fields for whichever aircraft was last asked about. Check `icao`
// before using it: it is empty until the phone answers.
const AircraftDetail *model_detail(void);
void model_set_detail(const AircraftDetail *detail);
void model_await_detail(uint32_t icao);

// How many records this watch is willing to receive in one message.
uint8_t model_max_records(void);
void model_set_max_records(uint8_t max_records);

// Callbacks fired when a new snapshot lands, so open windows can redraw.
typedef void (*ModelUpdateHandler)(void);
void model_subscribe(ModelUpdateHandler handler);
void model_unsubscribe(ModelUpdateHandler handler);
