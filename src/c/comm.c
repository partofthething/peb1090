#include "comm.h"

// Room for the aircraft table plus the handful of scalar keys that ride along
// with it, and the dictionary overhead for each.
#define INBOX_SLACK 256
#define OUTBOX_SIZE 128

static void prv_apply_config(DictionaryIterator *iter) {
  Settings *settings = model_settings();
  bool changed = false;

  Tuple *units = dict_find(iter, MESSAGE_KEY_Units);
  if (units && units->value->uint8 <= UnitsMetric) {
    settings->units = units->value->uint8;
    changed = true;
  }

  Tuple *label = dict_find(iter, MESSAGE_KEY_LabelMode);
  if (label && label->value->uint8 <= LabelFlightAndAltitude) {
    settings->label_mode = label->value->uint8;
    changed = true;
  }

  Tuple *theme = dict_find(iter, MESSAGE_KEY_Theme);
  if (theme && theme->value->uint8 <= ThemeLight) {
    settings->theme = theme->value->uint8;
    changed = true;
  }

  if (changed) {
    model_settings_changed();
  }
}

static void prv_apply_aircraft(DictionaryIterator *iter) {
  Tuple *payload = dict_find(iter, MESSAGE_KEY_Payload);
  if (!payload) {
    return;
  }

  Tuple *rx_east = dict_find(iter, MESSAGE_KEY_RxEast);
  Tuple *rx_north = dict_find(iter, MESSAGE_KEY_RxNorth);
  model_set_receiver_offset(rx_east ? rx_east->value->int16 : 0,
                            rx_north ? rx_north->value->int16 : 0,
                            rx_east != NULL && rx_north != NULL);

  Tuple *total = dict_find(iter, MESSAGE_KEY_TotalSeen);
  Tuple *age = dict_find(iter, MESSAGE_KEY_DataAgeS);
  Tuple *origin = dict_find(iter, MESSAGE_KEY_OriginKind);
  model_set_aircraft(payload->value->data, payload->length,
                     total ? total->value->uint16 : 0,
                     age ? age->value->uint16 : 0,
                     origin ? (OriginKind)origin->value->uint8 : OriginGps);
}

static void prv_copy_string(char *out, size_t size, Tuple *tuple) {
  out[0] = '\0';
  if (tuple) {
    strncpy(out, tuple->value->cstring, size - 1);
    out[size - 1] = '\0';
  }
}

static void prv_apply_detail(DictionaryIterator *iter) {
  Tuple *icao = dict_find(iter, MESSAGE_KEY_Icao);
  if (!icao) {
    return;
  }

  AircraftDetail detail = {.icao = icao->value->uint32};
  prv_copy_string(detail.desc, sizeof(detail.desc), dict_find(iter, MESSAGE_KEY_Desc));
  prv_copy_string(detail.operator_name, sizeof(detail.operator_name),
                  dict_find(iter, MESSAGE_KEY_Operator));

  Tuple *year = dict_find(iter, MESSAGE_KEY_Year);
  detail.year = year ? year->value->uint16 : 0;

  Tuple *selected = dict_find(iter, MESSAGE_KEY_SelAltitude);
  if (selected) {
    detail.selected_alt_10ft = selected->value->int16;
    detail.has_selected_alt = true;
  }

  Tuple *rssi = dict_find(iter, MESSAGE_KEY_Rssi);
  detail.rssi_dbm = rssi ? (int8_t)rssi->value->int8 : 0;

  Tuple *source = dict_find(iter, MESSAGE_KEY_Source);
  detail.source = source ? source->value->uint8 : SourceUnknown;

  model_set_detail(&detail);
}

static void prv_apply_status(DictionaryIterator *iter) {
  Tuple *status = dict_find(iter, MESSAGE_KEY_Status);
  if (!status) {
    return;
  }
  Tuple *text = dict_find(iter, MESSAGE_KEY_StatusText);
  model_set_status(status->value->uint8, text ? text->value->cstring : NULL);
}

static void prv_inbox_received(DictionaryIterator *iter, void *context) {
  Tuple *type = dict_find(iter, MESSAGE_KEY_MsgType);
  if (!type) {
    return;
  }
  switch (type->value->uint8) {
    case MsgTypeAircraft:
      prv_apply_aircraft(iter);
      break;
    case MsgTypeStatus:
      prv_apply_status(iter);
      break;
    case MsgTypeDetail:
      prv_apply_detail(iter);
      break;
    case MsgTypeConfig:
      // Only ever applied from an explicit config message: the phone holds the
      // defaults, but the watch can override them locally and must keep them.
      prv_apply_config(iter);
      break;
    default:
      APP_LOG(APP_LOG_LEVEL_WARNING, "unknown message type %d", (int)type->value->uint8);
      break;
  }
}

static void prv_inbox_dropped(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "inbox dropped: %d", (int)reason);
}

static void prv_outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "outbox failed: %d", (int)reason);
}

static void prv_send_request(uint8_t req_type) {
  DictionaryIterator *iter;
  AppMessageResult result = app_message_outbox_begin(&iter);
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "outbox busy: %d", (int)result);
    return;
  }
  dict_write_uint8(iter, MESSAGE_KEY_ReqType, req_type);
  dict_write_uint8(iter, MESSAGE_KEY_MaxRecords, model_max_records());
  app_message_outbox_send();
}

void comm_init(void) {
  uint32_t wanted = AC_MAX_AIRCRAFT * AC_RECORD_SIZE + INBOX_SLACK;
  uint32_t available = app_message_inbox_size_maximum();
  uint32_t inbox = wanted < available ? wanted : available;

  app_message_register_inbox_received(prv_inbox_received);
  app_message_register_inbox_dropped(prv_inbox_dropped);
  app_message_register_outbox_failed(prv_outbox_failed);

  AppMessageResult result = app_message_open(inbox, OUTBOX_SIZE);
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "app_message_open failed: %d", (int)result);
    model_set_status(StatusNetError, "Bluetooth error");
    return;
  }

  // Never promise the phone more than the inbox we actually got. A watch that
  // asked for nothing would be told nothing, so the floor is one aircraft: on a
  // tiny inbox that is still better than a message that gets dropped whole.
  uint32_t usable = inbox > INBOX_SLACK ? inbox - INBOX_SLACK : 0;
  uint32_t records = usable / AC_RECORD_SIZE;
  model_set_max_records(records < 1 ? 1 : records);

  APP_LOG(APP_LOG_LEVEL_INFO, "inbox %d of %d bytes, room for %d aircraft", (int)inbox,
          (int)available, (int)model_max_records());
}

void comm_deinit(void) {
  app_message_deregister_callbacks();
}

void comm_send_hello(void) {
  prv_send_request(ReqTypeHello);
}

void comm_request_refresh(void) {
  prv_send_request(ReqTypeRefresh);
}

void comm_request_detail(uint32_t icao) {
  model_await_detail(icao);

  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) {
    return;
  }
  dict_write_uint8(iter, MESSAGE_KEY_ReqType, ReqTypeDetail);
  dict_write_uint32(iter, MESSAGE_KEY_Icao, icao);
  app_message_outbox_send();
}
