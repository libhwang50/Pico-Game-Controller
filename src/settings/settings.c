/**
 * Runtime lighting settings: defaults, sanity limits and the USB protocol
 * @see settings.h for what is tunable and what stays compile time
 **/

#define SETTINGS_MAX_FADE_MS 60000u
#define SETTINGS_MAX_SMOOTH_MS 2000u
#define SETTINGS_MIN_FULL_RPS_X100 10u
#define SETTINGS_MAX_FULL_RPS_X100 2000u
#define SETTINGS_MAX_RPS_X100 1000u
#define SETTINGS_MAX_TAIL (WS2812B_LED_SIZE)
#define SETTINGS_MAX_REVERSE_DEG 90u

settings_t settings; // the values the lighting code uses

#define SETTINGS_TX_RETRIES 60000u // the main loop runs far faster than the 1 kHz report rate
static uint8_t pending_reply[SETTINGS_REPORT_SIZE];
static bool pending_reply_ready = false;
static uint16_t pending_attempts = 0;

/** The values from controller_config.h **/
void settings_defaults(void) {
  settings.colour_solid = WS2812B_SPIN_COLOR;
  settings.colour_head = WS2812B_SPIN_COLOR_HEAD;
  settings.colour_tail = WS2812B_SPIN_COLOR_TAIL;

  settings.led_fade_in_ms = LED_FADE_IN_US / 1000u;
  settings.led_fade_out_ms = LED_FADE_OUT_US / 1000u;
  settings.spin_fade_in_ms = WS2812B_SPIN_FADE_IN_US / 1000u;
  settings.spin_fade_out_ms = WS2812B_SPIN_FADE_OUT_US / 1000u;
  settings.spin_pixel_fade_in_ms = WS2812B_SPIN_PIXEL_FADE_IN_US / 1000u;
  settings.spin_pixel_fade_out_ms = WS2812B_SPIN_PIXEL_FADE_OUT_US / 1000u;
  settings.spin_speed_smooth_ms = WS2812B_SPIN_SPEED_SMOOTH_US / 1000u;
  settings.spin_dir_switch_ms = WS2812B_SPIN_DIR_SWITCH_US / 1000u;

  settings.spin_min_rps_x100 =
      (uint16_t)(WS2812B_SPIN_MIN_RPS * 100.0f + 0.5f);
  settings.spin_full_rps_x100 =
      (uint16_t)(WS2812B_SPIN_FULL_RPS * 100.0f + 0.5f);

  settings.led_brightness = LED_BRIGHTNESS;
  settings.strip_brightness = WS2812B_BRIGHTNESS;
  settings.spin_render_mode = WS2812B_SPIN_RENDER_MODE;
  settings.spin_colour_mode = WS2812B_SPIN_COLOR_MODE;
  settings.rgb_mode = WS2812B_DEFAULT_MODE;
  settings.spin_head_size_x10 =
      (uint8_t)(WS2812B_SPIN_HEAD_SIZE * 10.0f + 0.5f);
  settings.spin_tail_min = WS2812B_SPIN_TAIL_MIN;
  settings.spin_tail_max = WS2812B_SPIN_TAIL_MAX;
  settings.spin_reverse_deg = (uint8_t)WS2812B_SPIN_REVERSE_DEG;

  settings.palette_size =
      WS2812B_SPIN_PALETTE_SIZE <= SETTINGS_PALETTE_MAX
          ? WS2812B_SPIN_PALETTE_SIZE
          : SETTINGS_PALETTE_MAX;
  for (int i = 0; i < SETTINGS_PALETTE_MAX; i++) {
    for (int c = 0; c < 3; c++) {
      settings.palette[i][c] = i < settings.palette_size
                                   ? WS2812B_SPIN_PALETTE[i][c]
                                   : (uint8_t)(0xff / (c + 1));
    }
  }

  settings_sanitize();
}

/** Keep every value inside a range the effects can cope with **/
void settings_sanitize(void) {
#define SETTINGS_CAP(name, max)            \
  if ((name) > (max)) {                    \
    name = (uint16_t)(max);                \
  }
  SETTINGS_CAP(settings.led_fade_in_ms, SETTINGS_MAX_FADE_MS)
  SETTINGS_CAP(settings.led_fade_out_ms, SETTINGS_MAX_FADE_MS)
  SETTINGS_CAP(settings.spin_fade_in_ms, SETTINGS_MAX_FADE_MS)
  SETTINGS_CAP(settings.spin_fade_out_ms, SETTINGS_MAX_FADE_MS)
  SETTINGS_CAP(settings.spin_pixel_fade_in_ms, SETTINGS_MAX_FADE_MS)
  SETTINGS_CAP(settings.spin_pixel_fade_out_ms, SETTINGS_MAX_FADE_MS)
  SETTINGS_CAP(settings.spin_speed_smooth_ms, SETTINGS_MAX_SMOOTH_MS)
  SETTINGS_CAP(settings.spin_dir_switch_ms, SETTINGS_MAX_FADE_MS)
  SETTINGS_CAP(settings.spin_min_rps_x100, SETTINGS_MAX_RPS_X100)
  SETTINGS_CAP(settings.spin_full_rps_x100, SETTINGS_MAX_FULL_RPS_X100)
#undef SETTINGS_CAP

  if (settings.spin_full_rps_x100 < SETTINGS_MIN_FULL_RPS_X100) {
    settings.spin_full_rps_x100 = SETTINGS_MIN_FULL_RPS_X100;
  }
  if (settings.spin_min_rps_x100 + 10u > settings.spin_full_rps_x100) {
    // the deadzone has to stay below full brightness, or the effect can never
    // reach it
    settings.spin_min_rps_x100 =
        settings.spin_full_rps_x100 > SETTINGS_MIN_FULL_RPS_X100 + 10u
            ? settings.spin_full_rps_x100 - 10u
            : 0u;
  }

  if (settings.spin_render_mode > 1) {
    settings.spin_render_mode = 0;
  }
  if (settings.rgb_mode > RGB_MODE_LAST) {
    settings.rgb_mode = RGB_MODE_CYCLE;
  }
  if (settings.spin_colour_mode > 3) {
    settings.spin_colour_mode = 0;
  }
  if (settings.spin_head_size_x10 < 3u) {
    settings.spin_head_size_x10 = 3u;
  } else if (settings.spin_head_size_x10 > 100u) {
    settings.spin_head_size_x10 = 100u;
  }

  if (settings.spin_tail_min < 1u) {
    settings.spin_tail_min = 1u;
  }
  if (settings.spin_tail_max > SETTINGS_MAX_TAIL) {
    settings.spin_tail_max = SETTINGS_MAX_TAIL;
  }
  if (settings.spin_tail_max < settings.spin_tail_min) {
    settings.spin_tail_max = settings.spin_tail_min;
  }
  if (settings.spin_reverse_deg > SETTINGS_MAX_REVERSE_DEG) {
    settings.spin_reverse_deg = SETTINGS_MAX_REVERSE_DEG;
  }

  if (settings.palette_size > SETTINGS_PALETTE_MAX) {
    settings.palette_size = SETTINGS_PALETTE_MAX;
  }
  if (settings.palette_size < 2u) {
    settings.palette_size = 2u; // a one entry palette cannot blend
  }
}

/** Send the settings currently in use back to the host **/
static void settings_reply(uint8_t cmd, uint8_t status) {
  _Static_assert(sizeof(settings_t) + 6u == SETTINGS_REPORT_SIZE,
                 "settings report size is out of date");
  uint8_t reply[SETTINGS_REPORT_SIZE];
  const uint16_t size = (uint16_t)sizeof(settings_t);

  reply[0] = SETTINGS_REPLY;
  reply[1] = cmd;
  reply[2] = status;
  reply[3] = (uint8_t)size;
  reply[4] = SETTINGS_LAYOUT_VERSION & 0xff;
  reply[5] = SETTINGS_LAYOUT_VERSION >> 8;
  memcpy(&reply[6], &settings, size);

  // The IN endpoint is usually busy with the report stream, so keep the answer
  // and let the main loop send it; settings_tx_poll() retries it.
  memcpy(pending_reply, reply, sizeof(reply));
  pending_attempts = 0;
  pending_reply_ready = true;
  if (tud_hid_n_report(0x00, REPORT_ID_CONFIG, reply, sizeof(reply))) {
    pending_reply_ready = false;
  }
}

/** Retry the answer that did not fit into the endpoint from the USB callback.
 * Call from the loop that already sends HID reports. */
void settings_tx_poll(void) {
  if (!pending_reply_ready) {
    return;
  }
  if (tud_hid_n_report(0x00, REPORT_ID_CONFIG, pending_reply,
                       SETTINGS_REPORT_SIZE)) {
    pending_reply_ready = false;
    return;
  }
  if (++pending_attempts > SETTINGS_TX_RETRIES) {
    pending_reply_ready = false; // the host has given up on this one
  }
}

void settings_handle_report(const uint8_t *data, uint16_t len) {
  if (len < 4 || data[1] != SETTINGS_SYNC) {
    settings_reply(len > 0 ? data[0] : 0, SETTINGS_STATUS_SHORT);
    return;
  }

  const uint8_t cmd = data[0];
  const uint16_t version = (uint16_t)(data[2] | (data[3] << 8));
  if (version != SETTINGS_LAYOUT_VERSION) {
    settings_reply(cmd, SETTINGS_STATUS_VERSION);
    return;
  }

  switch (cmd) {
    case SETTINGS_CMD_SET: {
      if (len < 4u + sizeof(settings_t)) {
        settings_reply(cmd, SETTINGS_STATUS_BADLEN);
        break;
      }
      // Applied as soon as the report is in; the flash copy only happens on
      // SETTINGS_CMD_SAVE, so experimenting over USB cannot wear the flash.
      memcpy(&settings, &data[4], sizeof(settings_t));
      settings_sanitize();
      settings_reply(cmd, SETTINGS_STATUS_OK);
      break;
    }
    case SETTINGS_CMD_SAVE:
      settings_request_save();
      settings_reply(cmd, SETTINGS_STATUS_OK);
      break;
    case SETTINGS_CMD_DEFAULTS:
      settings_defaults();
      settings_reply(cmd, SETTINGS_STATUS_OK);
      break;
    case SETTINGS_CMD_GET:
    case SETTINGS_CMD_INFO:
    default:
      settings_reply(cmd, SETTINGS_STATUS_OK);
      break;
  }
}
